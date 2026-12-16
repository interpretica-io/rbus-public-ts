/* Copyright (C) 2026 Interpretica Unipessoal Lda
 * SPDX-License-Identifier: Apache-2.0 */
/** @file
 * @brief rbus-ts agent RPC library
 *
 * The RPCs of tarpc_rbus.x.m4. They run in the RPC server of a Test Agent:
 *
 * - rbus_rt_connect/send/recv/drain talk the rtMessage wire protocol to
 *   rtrouted over its Unix socket, as any local process can. The engine
 *   builds the frames (lib/rbus_ts_wire.c); the agent only moves whole
 *   frames, so a test sees typed header fields, not bytes to parse.
 * - rbus_client_get loads the real librbus of a build with dlopen() in a
 *   child process and calls rbus_open(), rbus_get() and rbus_close(): the
 *   health probe of the bus is the product's own client library.
 * - rbus_proc_owners reads the UIDs of every process from /proc, for the
 *   host-baseline group.
 */
#define TE_LGR_USER "RPC RBUS"

#include "te_config.h"

#include <ctype.h>
#include <dirent.h>
#include <dlfcn.h>
#include <ftw.h>
#include <errno.h>
#include <limits.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/stat.h>
#include <sys/wait.h>

#include "te_defs.h"
#include "te_errno.h"
#include "rpc_server.h"
#include "agentlib.h"

/* rtMessage header: marker, version, header length, then the fields. */
#define RT_MARKER       0xAAAA
#define RT_FIXED_LEN    26      /* up to and including the topic length */
#define RT_MAX_HEADER   65535
/* rtrouted has no limit; this one only keeps a bad peer from exhausting
 * the agent. Frames of the suite are far smaller. */
#define RT_MAX_PAYLOAD  (64 * 1024 * 1024)

static long
ms_left(const struct timespec *deadline)
{
    struct timespec now;

    clock_gettime(CLOCK_MONOTONIC, &now);
    return (deadline->tv_sec - now.tv_sec) * 1000L +
           (deadline->tv_nsec - now.tv_nsec) / 1000000L;
}

static void
deadline_in(struct timespec *deadline, int ms)
{
    clock_gettime(CLOCK_MONOTONIC, deadline);
    deadline->tv_sec += ms / 1000;
    deadline->tv_nsec += (long)(ms % 1000) * 1000000L;
    if (deadline->tv_nsec >= 1000000000L)
    {
        deadline->tv_sec++;
        deadline->tv_nsec -= 1000000000L;
    }
}

/*
 * Read exactly len bytes before the deadline.
 * Return 0 on success, 1 on timeout, 2 when the peer closed, -1 on error.
 */
static int
read_full(int fd, uint8_t *buf, size_t len, const struct timespec *deadline)
{
    size_t got = 0;

    while (got < len)
    {
        struct pollfd pfd = { fd, POLLIN, 0 };
        long          left = ms_left(deadline);
        ssize_t       n;
        int           prc;

        if (left <= 0)
            return 1;
        prc = poll(&pfd, 1, (int)left);
        if (prc < 0 && errno == EINTR)
            continue;
        if (prc < 0)
            return -1;
        if (prc == 0)
            return 1;
        n = recv(fd, buf + got, len - got, MSG_DONTWAIT);
        if (n == 0)
            return 2;
        if (n < 0)
        {
            if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK)
                continue;
            if (errno == ECONNRESET)
                return 2;
            return -1;
        }
        got += (size_t)n;
    }
    return 0;
}

static uint32_t
be32(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8) | p[3];
}

static uint16_t
be16(const uint8_t *p)
{
    return (uint16_t)(((uint16_t)p[0] << 8) | p[1]);
}

/* One frame as read from the socket. */
typedef struct rt_frame {
    uint32_t seq;
    uint32_t flags;
    uint32_t control;
    char    *topic;
    char    *reply;
    uint8_t *payload;
    uint32_t payload_len;
    bool     has_times;     /* the MSG_ROUNDTRIP_TIME block T1..T5 */
    uint64_t times[5];
} rt_frame;

static void
rt_frame_free(rt_frame *f)
{
    free(f->topic);
    free(f->reply);
    free(f->payload);
    memset(f, 0, sizeof(*f));
}

static char *
dup_bytes(const uint8_t *p, size_t len)
{
    char *s = malloc(len + 1);

    if (s == NULL)
        return NULL;
    memcpy(s, p, len);
    s[len] = '\0';
    return s;
}

/*
 * Read one frame.
 * Return 0 with a frame, 1 on timeout, 2 when closed, 3 on a bad frame,
 * -1 on error.
 */
static int
rt_read_frame(int fd, const struct timespec *deadline, rt_frame *f)
{
    uint8_t  pre[6];
    uint8_t *hdr = NULL;
    uint16_t hlen;
    uint32_t tlen;
    uint32_t rlen;
    size_t   off;
    int      rc;

    memset(f, 0, sizeof(*f));
    rc = read_full(fd, pre, sizeof(pre), deadline);
    if (rc != 0)
        return rc;
    hlen = be16(pre + 4);
    if (be16(pre) != RT_MARKER || hlen < RT_FIXED_LEN + 4 + 2)
        return 3;

    hdr = malloc(hlen);
    if (hdr == NULL)
        return -1;
    memcpy(hdr, pre, sizeof(pre));
    rc = read_full(fd, hdr + sizeof(pre), hlen - sizeof(pre), deadline);
    if (rc != 0)
        goto out;

    f->seq = be32(hdr + 6);
    f->flags = be32(hdr + 10);
    f->control = be32(hdr + 14);
    f->payload_len = be32(hdr + 18);
    tlen = be32(hdr + 22);
    off = RT_FIXED_LEN;
    rc = 3;
    if (tlen > (size_t)hlen - off - 4 - 2)
        goto out;
    f->topic = dup_bytes(hdr + off, tlen);
    off += tlen;
    rlen = be32(hdr + off);
    off += 4;
    if (rlen > (size_t)hlen - off - 2)
        goto out;
    f->reply = dup_bytes(hdr + off, rlen);
    if (f->topic == NULL || f->reply == NULL)
    {
        rc = -1;
        goto out;
    }
    off += rlen;
    /* builds with MSG_ROUNDTRIP_TIME put five big-endian uint64 here */
    if ((size_t)hlen - off - 2 >= 5 * 8)
    {
        int i;

        f->has_times = true;
        for (i = 0; i < 5; i++)
            f->times[i] = ((uint64_t)be32(hdr + off + 8 * i) << 32) |
                          be32(hdr + off + 8 * i + 4);
    }
    if (f->payload_len > RT_MAX_PAYLOAD)
        goto out;

    f->payload = malloc(f->payload_len > 0 ? f->payload_len : 1);
    if (f->payload == NULL)
    {
        rc = -1;
        goto out;
    }
    rc = read_full(fd, f->payload, f->payload_len, deadline);

out:
    free(hdr);
    if (rc != 0)
        rt_frame_free(f);
    return rc;
}

static te_errno
rbus_rt_connect(const char *path, tarpc_rbus_rt_connect_out *out)
{
    struct sockaddr_un sa;
    int                fd;

    out->fd = -1;
    if (strlen(path) >= sizeof(sa.sun_path))
        return TE_RC(TE_RPC, TE_ENAMETOOLONG);

    fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0)
        return TE_OS_RC(TE_RPC, errno);
    memset(&sa, 0, sizeof(sa));
    sa.sun_family = AF_UNIX;
    strcpy(sa.sun_path, path);
    if (connect(fd, (struct sockaddr *)&sa, sizeof(sa)) != 0)
    {
        out->err = errno;
        close(fd);
        return 0;
    }
    out->fd = fd;
    return 0;
}

TARPC_FUNC_STATIC(rbus_rt_connect, {},
{
    MAKE_CALL(out->retval = func(in->path, out));
    out->common.errno_changed = false;
})

static te_errno
rbus_rt_send(int fd, const uint8_t *data, size_t len, int timeout_ms,
             tarpc_rbus_rt_send_out *out)
{
    struct timespec deadline;
    size_t          sent = 0;

    deadline_in(&deadline, timeout_ms);
    while (sent < len)
    {
        ssize_t n = send(fd, data + sent, len - sent,
                         MSG_DONTWAIT | MSG_NOSIGNAL);

        if (n > 0)
        {
            sent += (size_t)n;
            continue;
        }
        if (n < 0 && errno == EINTR)
            continue;
        if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK))
        {
            struct pollfd pfd = { fd, POLLOUT, 0 };
            long          left = ms_left(&deadline);

            if (left <= 0)
            {
                out->timed_out = true;
                break;
            }
            (void)poll(&pfd, 1, (int)left);
            continue;
        }
        out->err = errno;
        break;
    }
    out->sent = (tarpc_uint)sent;
    return 0;
}

TARPC_FUNC_STATIC(rbus_rt_send, {},
{
    MAKE_CALL(out->retval = func(in->fd, in->data.data_val,
                                 in->data.data_len, in->timeout_ms, out));
    out->common.errno_changed = false;
})

static te_errno
rbus_rt_recv(int fd, int timeout_ms, const char *want_topic,
             tarpc_rbus_rt_recv_out *out)
{
    struct timespec deadline;
    rt_frame        f;
    int             rc;

    /* XDR cannot encode a NULL string: every return carries both */
    out->topic = strdup("");
    out->reply = strdup("");
    if (out->topic == NULL || out->reply == NULL)
        return TE_RC(TE_RPC, TE_ENOMEM);

    deadline_in(&deadline, timeout_ms);
    for (;;)
    {
        rc = rt_read_frame(fd, &deadline, &f);
        if (rc == 1)
            return 0;
        if (rc == 2)
        {
            out->closed = true;
            return 0;
        }
        if (rc == 3)
        {
            out->bad_frame = true;
            return 0;
        }
        if (rc < 0)
            return TE_OS_RC(TE_RPC, errno);
        if (want_topic[0] != '\0' && strcmp(f.topic, want_topic) != 0)
        {
            out->skipped++;
            rt_frame_free(&f);
            continue;
        }
        break;
    }

    free(out->topic);
    free(out->reply);
    out->got = true;
    out->seq = f.seq;
    out->flags = f.flags;
    out->control = f.control;
    out->has_times = f.has_times;
    out->t3 = f.times[2];
    out->topic = f.topic;
    out->reply = f.reply;
    out->payload.payload_val = f.payload;
    out->payload.payload_len = f.payload_len;
    return 0;
}

TARPC_FUNC_STATIC(rbus_rt_recv, {},
{
    MAKE_CALL(out->retval = func(in->fd, in->timeout_ms, in->want_topic,
                                 out));
    out->common.errno_changed = false;
})

static te_errno
rbus_rt_drain(int fd, int duration_ms, tarpc_rbus_rt_drain_out *out)
{
    struct timespec deadline;
    rt_frame        f;
    int             rc;

    deadline_in(&deadline, duration_ms);
    for (;;)
    {
        rc = rt_read_frame(fd, &deadline, &f);
        if (rc == 1)
            return 0;
        if (rc == 2)
        {
            out->closed = true;
            return 0;
        }
        if (rc != 0)
            return TE_RC(TE_RPC, TE_EPROTO);
        out->frames++;
        out->bytes += f.payload_len;
        rt_frame_free(&f);
    }
}

TARPC_FUNC_STATIC(rbus_rt_drain, {},
{
    MAKE_CALL(out->retval = func(in->fd, in->duration_ms, out));
    out->common.errno_changed = false;
})

/* What the child of rbus_client_get() reports through a pipe. */
typedef struct client_report {
    int  stage;         /* 1: loaded, 2: opened, 3: got */
    int  open_rc;
    int  get_rc;
    char value[256];
} client_report;

typedef int (*rbus_open_fn)(void **handle, const char *component);
typedef int (*rbus_close_fn)(void *handle);
typedef int (*rbus_get_fn)(void *handle, const char *name, void **value);
typedef char *(*rbus_value_to_string_fn)(void *value, char *buf, size_t len);
typedef void (*rbus_value_release_fn)(void *value);

static void
client_child(const char *libdir, const char *name, int report_fd)
{
    static const char *libs[] = {
        "librtMessage.so.0", "librbuscore.so.0", "librbus.so.0"
    };
    client_report rep;
    char          path[512];
    void         *lib = NULL;
    void         *handle = NULL;
    void         *value = NULL;
    size_t        i;

    memset(&rep, 0, sizeof(rep));
    rep.open_rc = -1;
    rep.get_rc = -1;

    /* The build is not installed in a system path: load the libraries
     * librbus needs first, so the loader finds them by soname. */
    for (i = 0; i < TE_ARRAY_LEN(libs); i++)
    {
        snprintf(path, sizeof(path), "%s/%s", libdir, libs[i]);
        lib = dlopen(path, RTLD_NOW | RTLD_GLOBAL);
        if (lib == NULL)
            _exit(10);
    }
    rep.stage = 1;

    {
        rbus_open_fn            p_open = (rbus_open_fn)dlsym(lib, "rbus_open");
        rbus_close_fn           p_close = (rbus_close_fn)dlsym(lib, "rbus_close");
        rbus_get_fn             p_get = (rbus_get_fn)dlsym(lib, "rbus_get");
        rbus_value_to_string_fn p_str =
            (rbus_value_to_string_fn)dlsym(lib, "rbusValue_ToString");
        rbus_value_release_fn   p_rel =
            (rbus_value_release_fn)dlsym(lib, "rbusValue_Release");
        char                    comp[64];

        if (p_open == NULL || p_close == NULL || p_get == NULL ||
            p_str == NULL || p_rel == NULL)
            _exit(11);

        snprintf(comp, sizeof(comp), "rbus-ts-probe-%d", (int)getpid());
        rep.open_rc = p_open(&handle, comp);
        if (rep.open_rc == 0)
        {
            rep.stage = 2;
            rep.get_rc = p_get(handle, name, &value);
            if (rep.get_rc == 0 && value != NULL)
            {
                rep.stage = 3;
                p_str(value, rep.value, sizeof(rep.value));
                p_rel(value);
            }
            p_close(handle);
        }
    }

    if (write(report_fd, &rep, sizeof(rep)) != (ssize_t)sizeof(rep))
        _exit(12);
    _exit(0);
}

static te_errno
rbus_client_get(const char *libdir, const char *name, int timeout_ms,
                tarpc_rbus_client_get_out *out)
{
    client_report   rep;
    struct timespec deadline;
    ssize_t         got = 0;
    int             p[2];
    int             st = 0;
    pid_t           pid;

    memset(&rep, 0, sizeof(rep));
    out->open_rc = -1;
    out->get_rc = -1;

    if (pipe(p) != 0)
        return TE_OS_RC(TE_RPC, errno);
    pid = fork();
    if (pid < 0)
    {
        close(p[0]);
        close(p[1]);
        return TE_OS_RC(TE_RPC, errno);
    }
    if (pid == 0)
    {
        close(p[0]);
        client_child(libdir, name, p[1]);
        _exit(13);
    }
    close(p[1]);

    deadline_in(&deadline, timeout_ms);
    for (;;)
    {
        struct pollfd pfd = { p[0], POLLIN, 0 };
        long          left = ms_left(&deadline);
        int           prc;

        if (left <= 0)
        {
            out->timed_out = true;
            kill(pid, SIGKILL);
            break;
        }
        prc = poll(&pfd, 1, (int)left);
        if (prc < 0 && errno == EINTR)
            continue;
        if (prc <= 0)
            continue;
        got = read(p[0], &rep, sizeof(rep));
        break;
    }
    close(p[0]);
    /* the RPC server reaps its children itself: ask it for the status */
    if (ta_waitpid(pid, &st, 0) < 0)
        st = 0;

    if (!out->timed_out && got != (ssize_t)sizeof(rep))
    {
        if (WIFSIGNALED(st))
        {
            out->crashed = true;
            out->signo = WTERMSIG(st);
        }
        else if (WIFEXITED(st) && WEXITSTATUS(st) >= 10)
        {
            ERROR("rbus_client_get: cannot load librbus from %s (child "
                  "exit %d)", libdir, WEXITSTATUS(st));
            return TE_RC(TE_RPC, TE_ENOENT);
        }
    }
    if (got == (ssize_t)sizeof(rep))
    {
        out->open_rc = rep.open_rc;
        out->get_rc = rep.get_rc;
        rep.value[sizeof(rep.value) - 1] = '\0';
    }
    out->value = strdup(rep.value);
    if (out->value == NULL)
        return TE_RC(TE_RPC, TE_ENOMEM);
    return 0;
}

TARPC_FUNC_STATIC(rbus_client_get, {},
{
    MAKE_CALL(out->retval = func(in->libdir, in->name, in->timeout_ms, out));
    out->common.errno_changed = false;
})

/* Read the Name: and Uid: lines of /proc/<pid>/status. */
static bool
read_status(const char *pid_dir, tarpc_rbus_proc_entry *e)
{
    char  path[288];
    char  line[256];
    FILE *f;
    bool  have_uid = false;

    snprintf(path, sizeof(path), "/proc/%s/status", pid_dir);
    f = fopen(path, "r");
    if (f == NULL)
        return false;
    while (fgets(line, sizeof(line), f) != NULL)
    {
        if (strncmp(line, "Name:", 5) == 0)
        {
            char *s = line + 5;
            char *end;

            while (*s == ' ' || *s == '\t')
                s++;
            end = s + strcspn(s, "\n");
            *end = '\0';
            free(e->name);
            e->name = strdup(s);
        }
        else if (strncmp(line, "Uid:", 4) == 0)
        {
            unsigned int r, eu, s, fs;

            if (sscanf(line + 4, "%u %u %u %u", &r, &eu, &s, &fs) == 4)
            {
                e->ruid = r;
                e->euid = eu;
                e->suid = s;
                e->fsuid = fs;
                have_uid = true;
            }
        }
    }
    fclose(f);
    return have_uid && e->name != NULL;
}

static te_errno
rbus_proc_owners(tarpc_rbus_proc_owners_out *out)
{
    tarpc_rbus_proc_entry *procs = NULL;
    size_t                 n = 0;
    size_t                 cap = 0;
    struct dirent         *de;
    DIR                   *d;

    d = opendir("/proc");
    if (d == NULL)
    {
        out->no_proc = true;
        return 0;
    }
    while ((de = readdir(d)) != NULL)
    {
        tarpc_rbus_proc_entry e;
        const char           *c;

        for (c = de->d_name; *c != '\0' && isdigit((unsigned char)*c); c++)
            ;
        if (*c != '\0' || de->d_name[0] == '\0')
            continue;

        memset(&e, 0, sizeof(e));
        e.pid = atoi(de->d_name);
        /* a process that exits during the walk is not an error */
        if (!read_status(de->d_name, &e))
        {
            free(e.name);
            continue;
        }
        if (n == cap)
        {
            size_t                 ncap = cap == 0 ? 256 : cap * 2;
            tarpc_rbus_proc_entry *np = realloc(procs, ncap * sizeof(*np));

            if (np == NULL)
            {
                free(e.name);
                closedir(d);
                out->procs.procs_val = procs;
                out->procs.procs_len = n;
                return TE_RC(TE_RPC, TE_ENOMEM);
            }
            procs = np;
            cap = ncap;
        }
        procs[n++] = e;
    }
    closedir(d);
    out->procs.procs_val = procs;
    out->procs.procs_len = n;
    return 0;
}

TARPC_FUNC_STATIC(rbus_proc_owners, {},
{
    UNUSED(in);
    MAKE_CALL(out->retval = func(out));
    out->common.errno_changed = false;
})

static te_errno
rbus_path_stat(const char *path, tarpc_rbus_path_stat_out *out)
{
    struct stat st;

    if (lstat(path, &st) != 0)
    {
        if (errno == ENOENT)
            return 0;
        return TE_OS_RC(TE_RPC, errno);
    }
    out->exists = true;
    out->is_sock = S_ISSOCK(st.st_mode);
    out->mode = st.st_mode;
    out->uid = st.st_uid;
    out->gid = st.st_gid;
    out->size = st.st_size;
    return 0;
}

TARPC_FUNC_STATIC(rbus_path_stat, {},
{
    MAKE_CALL(out->retval = func(in->path, out));
    out->common.errno_changed = false;
})

static te_errno
rbus_plant(const char *dir, const char *target, int count, bool fifo,
           tarpc_rbus_plant_out *out)
{
    struct stat st;
    char        name[PATH_MAX];
    FILE       *f;
    int         last = 0;
    int         i;

    if (mkdir(dir, 0755) != 0 && errno != EEXIST)
        return TE_OS_RC(TE_RPC, errno);
    if (lstat(dir, &st) != 0)
        return TE_OS_RC(TE_RPC, errno);
    out->dir_uid = st.st_uid;

    f = fopen("/proc/sys/kernel/ns_last_pid", "r");
    if (f == NULL)
        return TE_OS_RC(TE_RPC, errno);
    if (fscanf(f, "%d", &last) != 1)
    {
        fclose(f);
        return TE_RC(TE_RPC, TE_EPROTO);
    }
    fclose(f);

    out->first_pid = last + 1;
    for (i = 1; i <= count; i++)
    {
        int rc;

        snprintf(name, sizeof(name), "%s/%d_1", dir, last + i);
        rc = fifo ? mkfifo(name, 0666) : symlink(target, name);
        if (rc == 0)
            out->planted++;
        else if (errno != EEXIST)
            break;
    }
    return 0;
}

TARPC_FUNC_STATIC(rbus_plant, {},
{
    MAKE_CALL(out->retval = func(in->dir, in->target, in->count, in->fifo,
                                 out));
    out->common.errno_changed = false;
})

static int
rm_entry(const char *path, const struct stat *st, int flag, struct FTW *ftw)
{
    UNUSED(st);
    UNUSED(ftw);
    return (flag == FTW_DP ? rmdir(path) : unlink(path)) == 0 ? 0 : -1;
}

static te_errno
rbus_rm_tree(const char *path)
{
    struct stat st;

    if (lstat(path, &st) != 0)
        return errno == ENOENT ? 0 : TE_OS_RC(TE_RPC, errno);
    if (nftw(path, rm_entry, 16, FTW_DEPTH | FTW_PHYS) != 0)
        return TE_OS_RC(TE_RPC, errno);
    return 0;
}

TARPC_FUNC_STATIC(rbus_rm_tree, {},
{
    MAKE_CALL(out->retval = func(in->path));
    out->common.errno_changed = false;
})

static te_errno
rbus_dir_scan(const char *path, unsigned int uid, tarpc_rbus_dir_scan_out *out)
{
    struct dirent *de;
    DIR           *d;
    int            dfd;

    dfd = open(path, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    /* missing, a link or not a directory: exists stays false */
    if (dfd < 0)
        return errno == ENOENT || errno == ELOOP || errno == ENOTDIR ?
               0 : TE_OS_RC(TE_RPC, errno);
    d = fdopendir(dfd);
    if (d == NULL)
    {
        close(dfd);
        return TE_OS_RC(TE_RPC, errno);
    }
    out->exists = true;
    while ((de = readdir(d)) != NULL)
    {
        struct stat st;

        if (strcmp(de->d_name, ".") == 0 || strcmp(de->d_name, "..") == 0)
            continue;
        if (fstatat(dfd, de->d_name, &st, AT_SYMLINK_NOFOLLOW) != 0)
            continue;   /* removed during the walk */
        if (S_ISREG(st.st_mode))
            out->regular++;
        else if (S_ISLNK(st.st_mode))
            out->links++;
        else if (S_ISFIFO(st.st_mode))
            out->fifos++;
        else
            out->other++;
        if (st.st_uid == uid)
            out->of_uid++;
    }
    closedir(d);
    return 0;
}

TARPC_FUNC_STATIC(rbus_dir_scan, {},
{
    MAKE_CALL(out->retval = func(in->path, in->uid, out));
    out->common.errno_changed = false;
})

static te_errno
rbus_rm_prefix(const char *dir, const char *prefix,
               tarpc_rbus_rm_prefix_out *out)
{
    struct dirent *de;
    DIR           *d;
    size_t         len = strlen(prefix);
    te_errno       rc = 0;

    if (len == 0)
        return TE_RC(TE_RPC, TE_EINVAL);
    d = opendir(dir);
    if (d == NULL)
        return TE_OS_RC(TE_RPC, errno);
    while ((de = readdir(d)) != NULL)
    {
        char path[PATH_MAX];

        if (strncmp(de->d_name, prefix, len) != 0)
            continue;
        snprintf(path, sizeof(path), "%s/%s", dir, de->d_name);
        rc = rbus_rm_tree(path);
        if (rc != 0)
            break;
        out->removed++;
    }
    closedir(d);
    return rc;
}

TARPC_FUNC_STATIC(rbus_rm_prefix, {},
{
    MAKE_CALL(out->retval = func(in->dir, in->prefix, out));
    out->common.errno_changed = false;
})

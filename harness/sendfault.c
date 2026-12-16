/* Copyright (C) 2026 Interpretica Unipessoal Lda
 * SPDX-License-Identifier: Apache-2.0 */
/*
 * Fault injection for broker/partial_send, loaded into rtrouted with
 * LD_PRELOAD. It is test equipment: harness/build-live.sh builds it next
 * to the rbus trees, and nothing of the product links it.
 *
 * The first sendmsg() whose message is at least RBUS_TS_SENDFAULT_MIN bytes
 * long sends only its first RBUS_TS_SENDFAULT_PART bytes (default 1000).
 * With RBUS_TS_SENDFAULT_ERR unset or "ENOBUFS", the next sendmsg() on the
 * same descriptor fails once with ENOBUFS, as a socket that has no buffer
 * space left does. With "EINTR", every later sendmsg() on that descriptor
 * fails with EINTR, as a send that a signal keeps interrupting. Every other
 * call goes to the real sendmsg(). close() of that descriptor ends the
 * fault, so that a later client that gets the same number is not hit.
 * Each fault is reported on stderr, unbuffered, with the prefix
 * "rbus-ts-sendfault: ".
 *
 * Without RBUS_TS_SENDFAULT_MIN in the environment nothing is changed.
 */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/uio.h>

#define MAX_IOV 16

typedef ssize_t (*sendmsg_f)(int, const struct msghdr *, int);
typedef int (*close_f)(int);

static sendmsg_f real_sendmsg;
static close_f   real_close;
static size_t    min_len;
static size_t    part_len = 1000;
static int       ready;
static int       armed_fd = -1;     /* -1: not yet, -2: done */
static int       err_code = ENOBUFS;
static int       err_once = 1;

static void
setup(void)
{
    const char *v;

    real_sendmsg = (sendmsg_f)dlsym(RTLD_NEXT, "sendmsg");
    real_close = (close_f)dlsym(RTLD_NEXT, "close");
    v = getenv("RBUS_TS_SENDFAULT_MIN");
    if (v != NULL)
        min_len = strtoul(v, NULL, 0);
    v = getenv("RBUS_TS_SENDFAULT_ERR");
    if (v != NULL && strcmp(v, "EINTR") == 0)
    {
        err_code = EINTR;
        err_once = 0;
    }
    v = getenv("RBUS_TS_SENDFAULT_PART");
    if (v != NULL && strtoul(v, NULL, 0) > 0)
        part_len = strtoul(v, NULL, 0);
    ready = 1;
}

ssize_t
sendmsg(int fd, const struct msghdr *msg, int flags)
{
    struct iovec  iov[MAX_IOV];
    struct msghdr part;
    size_t        total = 0;
    size_t        left;
    size_t        i;
    size_t        n = 0;
    ssize_t       rc;

    if (!ready)
        setup();
    if (real_sendmsg == NULL)
    {
        errno = ENOSYS;
        return -1;
    }
    if (min_len == 0 || armed_fd == -2 || msg == NULL)
        return real_sendmsg(fd, msg, flags);

    if (armed_fd == fd)
    {
        static int told;

        if (err_once)
            armed_fd = -2;
        if (!told)
            fprintf(stderr, "rbus-ts-sendfault: fd %d: %s after a part\n",
                    fd, err_code == EINTR ? "EINTR" : "ENOBUFS");
        told = 1;
        errno = err_code;
        return -1;
    }
    if (armed_fd != -1)
        return real_sendmsg(fd, msg, flags);

    for (i = 0; i < msg->msg_iovlen; i++)
        total += msg->msg_iov[i].iov_len;
    if (total < min_len || msg->msg_iovlen > MAX_IOV)
        return real_sendmsg(fd, msg, flags);

    left = part_len;
    for (i = 0; i < msg->msg_iovlen && left > 0; i++)
    {
        iov[n].iov_base = msg->msg_iov[i].iov_base;
        iov[n].iov_len = msg->msg_iov[i].iov_len < left ?
                         msg->msg_iov[i].iov_len : left;
        left -= iov[n].iov_len;
        n++;
    }
    part = *msg;
    part.msg_iov = iov;
    part.msg_iovlen = n;
    rc = real_sendmsg(fd, &part, flags);
    if (rc > 0)
    {
        armed_fd = fd;
        fprintf(stderr, "rbus-ts-sendfault: fd %d: sent %zd of %zu bytes\n",
                fd, rc, total);
    }
    return rc;
}

int
close(int fd)
{
    if (!ready)
        setup();
    if (fd >= 0 && fd == armed_fd)
    {
        armed_fd = -2;
        fprintf(stderr, "rbus-ts-sendfault: fd %d: closed\n", fd);
    }
    if (real_close == NULL)
    {
        errno = ENOSYS;
        return -1;
    }
    return real_close(fd);
}

/** @file
 * @brief rbus-ts: client side of the suite's agent RPC
 *
 * Copyright (C) 2026 Interpretica Unipessoal Lda
 */
#define TE_LGR_USER "RBUS TS RPC"

#include "te_config.h"
#include <stdlib.h>
#include <string.h>
#include "te_defs.h"
#include "te_errno.h"
#include "te_str.h"
#include "logger_api.h"
#include "tapi_rpc_internal.h"
#include "tapi_rpc_unistd.h"
#include "tarpc.h"
#include "rbus_ts.h"

/* Margin over the agent-side deadline, for the RPC itself. */
#define RPC_MARGIN_MS 10000

te_errno
rpc_rbus_rt_connect(rcf_rpc_server *rpcs, const char *path, int *fd, int *err)
{
    tarpc_rbus_rt_connect_in  in;
    tarpc_rbus_rt_connect_out out;

    memset(&in, 0, sizeof(in));
    memset(&out, 0, sizeof(out));
    in.path = (char *)path;

    rcf_rpc_call(rpcs, "rbus_rt_connect", &in, &out);
    CHECK_RETVAL_VAR_ERR_COND(rbus_rt_connect, out.retval, false,
                              TE_RC(TE_TAPI, TE_ECORRUPTED), false);
    TAPI_RPC_LOG(rpcs, rbus_rt_connect, "%s", "%r fd=%d err=%d", path,
                 out.retval, out.fd, out.err);
    *fd = out.fd;
    *err = out.err;
    RETVAL_TE_ERRNO(rbus_rt_connect, out.retval);
}

te_errno
rpc_rbus_rt_send(rcf_rpc_server *rpcs, int fd, const void *data, size_t len,
                 int timeout_ms, size_t *sent, bool *timed_out)
{
    tarpc_rbus_rt_send_in  in;
    tarpc_rbus_rt_send_out out;

    memset(&in, 0, sizeof(in));
    memset(&out, 0, sizeof(out));
    in.fd = fd;
    in.data.data_val = (uint8_t *)data;
    in.data.data_len = len;
    in.timeout_ms = timeout_ms;

    rpcs->timeout = timeout_ms + RPC_MARGIN_MS;
    rcf_rpc_call(rpcs, "rbus_rt_send", &in, &out);
    CHECK_RETVAL_VAR_ERR_COND(rbus_rt_send, out.retval, false,
                              TE_RC(TE_TAPI, TE_ECORRUPTED), false);
    TAPI_RPC_LOG(rpcs, rbus_rt_send, "%d, %zu bytes, %d ms",
                 "%r sent=%u timed_out=%d err=%d", fd, len, timeout_ms,
                 out.retval, out.sent, out.timed_out, out.err);
    if (sent != NULL)
        *sent = out.sent;
    if (timed_out != NULL)
        *timed_out = out.timed_out;
    if (out.retval == 0 && out.err != 0)
        out.retval = TE_OS_RC(TE_TAPI, out.err);
    RETVAL_TE_ERRNO(rbus_rt_send, out.retval);
}

te_errno
rpc_rbus_rt_recv(rcf_rpc_server *rpcs, int fd, int timeout_ms,
                 const char *want_topic, rbus_ts_msg *msg)
{
    tarpc_rbus_rt_recv_in  in;
    tarpc_rbus_rt_recv_out out;

    memset(&in, 0, sizeof(in));
    memset(&out, 0, sizeof(out));
    te_dbuf_reset(&msg->payload);
    msg->got = msg->closed = msg->bad_frame = msg->has_times = false;
    msg->t3 = 0;
    in.fd = fd;
    in.timeout_ms = timeout_ms;
    in.want_topic = (char *)(want_topic != NULL ? want_topic : "");

    rpcs->timeout = timeout_ms + RPC_MARGIN_MS;
    rcf_rpc_call(rpcs, "rbus_rt_recv", &in, &out);
    CHECK_RETVAL_VAR_ERR_COND(rbus_rt_recv, out.retval, false,
                              TE_RC(TE_TAPI, TE_ECORRUPTED), false);
    TAPI_RPC_LOG(rpcs, rbus_rt_recv, "%d, %d ms, '%s'",
                 "%r got=%d closed=%d bad=%d topic=%s flags=%#x len=%u "
                 "skipped=%u", fd, timeout_ms, in.want_topic, out.retval,
                 out.got, out.closed, out.bad_frame,
                 out.topic != NULL ? out.topic : "", out.flags,
                 out.payload.payload_len, out.skipped);

    msg->got = out.got;
    msg->closed = out.closed;
    msg->bad_frame = out.bad_frame;
    msg->seq = out.seq;
    msg->flags = out.flags;
    msg->control = out.control;
    msg->has_times = out.has_times;
    msg->t3 = out.t3;
    te_strlcpy(msg->topic, out.topic != NULL ? out.topic : "",
               sizeof(msg->topic));
    te_strlcpy(msg->reply, out.reply != NULL ? out.reply : "",
               sizeof(msg->reply));
    if (out.payload.payload_len > 0)
        te_dbuf_append(&msg->payload, out.payload.payload_val,
                       out.payload.payload_len);
    RETVAL_TE_ERRNO(rbus_rt_recv, out.retval);
}

te_errno
rpc_rbus_rt_drain(rcf_rpc_server *rpcs, int fd, int duration_ms,
                  unsigned int *frames, uint64_t *bytes, bool *closed)
{
    tarpc_rbus_rt_drain_in  in;
    tarpc_rbus_rt_drain_out out;

    memset(&in, 0, sizeof(in));
    memset(&out, 0, sizeof(out));
    in.fd = fd;
    in.duration_ms = duration_ms;

    rpcs->timeout = duration_ms + RPC_MARGIN_MS;
    rcf_rpc_call(rpcs, "rbus_rt_drain", &in, &out);
    CHECK_RETVAL_VAR_ERR_COND(rbus_rt_drain, out.retval, false,
                              TE_RC(TE_TAPI, TE_ECORRUPTED), false);
    TAPI_RPC_LOG(rpcs, rbus_rt_drain, "%d, %d ms",
                 "%r frames=%u bytes=%llu closed=%d", fd, duration_ms,
                 out.retval, out.frames, (unsigned long long)out.bytes,
                 out.closed);
    *frames = out.frames;
    *bytes = out.bytes;
    *closed = out.closed;
    RETVAL_TE_ERRNO(rbus_rt_drain, out.retval);
}

void
rpc_rbus_rt_close(rcf_rpc_server *rpcs, int fd)
{
    if (fd < 0)
        return;
    RPC_AWAIT_ERROR(rpcs);
    rpc_close(rpcs, fd);
}

te_errno
rpc_rbus_client_get(rcf_rpc_server *rpcs, const char *libdir,
                    const char *name, int timeout_ms, rbus_ts_get_res *res)
{
    tarpc_rbus_client_get_in  in;
    tarpc_rbus_client_get_out out;

    memset(&in, 0, sizeof(in));
    memset(&out, 0, sizeof(out));
    memset(res, 0, sizeof(*res));
    in.libdir = (char *)libdir;
    in.name = (char *)name;
    in.timeout_ms = timeout_ms;

    rpcs->timeout = timeout_ms + RPC_MARGIN_MS;
    rcf_rpc_call(rpcs, "rbus_client_get", &in, &out);
    CHECK_RETVAL_VAR_ERR_COND(rbus_client_get, out.retval, false,
                              TE_RC(TE_TAPI, TE_ECORRUPTED), false);
    TAPI_RPC_LOG(rpcs, rbus_client_get, "%s, %s, %d ms",
                 "%r open=%d get=%d timed_out=%d crashed=%d signo=%d "
                 "value='%s'", libdir, name, timeout_ms, out.retval,
                 out.open_rc, out.get_rc, out.timed_out, out.crashed,
                 out.signo, out.value != NULL ? out.value : "");
    res->open_rc = out.open_rc;
    res->get_rc = out.get_rc;
    res->timed_out = out.timed_out;
    res->crashed = out.crashed;
    res->signo = out.signo;
    te_strlcpy(res->value, out.value != NULL ? out.value : "",
               sizeof(res->value));
    RETVAL_TE_ERRNO(rbus_client_get, out.retval);
}

te_errno
rpc_rbus_proc_owners(rcf_rpc_server *rpcs, bool *no_proc,
                     rbus_ts_proc_owner **procs, size_t *n)
{
    tarpc_rbus_proc_owners_in  in;
    tarpc_rbus_proc_owners_out out;
    rbus_ts_proc_owner        *res = NULL;
    size_t                     i;

    memset(&in, 0, sizeof(in));
    memset(&out, 0, sizeof(out));

    rcf_rpc_call(rpcs, "rbus_proc_owners", &in, &out);
    CHECK_RETVAL_VAR_ERR_COND(rbus_proc_owners, out.retval, false,
                              TE_RC(TE_TAPI, TE_ECORRUPTED), false);
    TAPI_RPC_LOG(rpcs, rbus_proc_owners, "", "%r no_proc=%d n=%u",
                 out.retval, out.no_proc, out.procs.procs_len);

    *no_proc = out.no_proc;
    *n = 0;
    if (out.procs.procs_len > 0)
    {
        res = calloc(out.procs.procs_len, sizeof(*res));
        if (res == NULL)
            return TE_RC(TE_TAPI, TE_ENOMEM);
        for (i = 0; i < out.procs.procs_len; i++)
        {
            const tarpc_rbus_proc_entry *e = &out.procs.procs_val[i];

            res[i].pid = e->pid;
            res[i].ruid = e->ruid;
            res[i].euid = e->euid;
            res[i].suid = e->suid;
            res[i].fsuid = e->fsuid;
            te_strlcpy(res[i].name, e->name != NULL ? e->name : "",
                       sizeof(res[i].name));
        }
        *n = out.procs.procs_len;
    }
    *procs = res;
    RETVAL_TE_ERRNO(rbus_proc_owners, out.retval);
}

te_errno
rpc_rbus_path_stat(rcf_rpc_server *rpcs, const char *path, rbus_ts_stat *st)
{
    tarpc_rbus_path_stat_in  in;
    tarpc_rbus_path_stat_out out;

    memset(&in, 0, sizeof(in));
    memset(&out, 0, sizeof(out));
    memset(st, 0, sizeof(*st));
    in.path = (char *)path;

    rcf_rpc_call(rpcs, "rbus_path_stat", &in, &out);
    CHECK_RETVAL_VAR_ERR_COND(rbus_path_stat, out.retval, false,
                              TE_RC(TE_TAPI, TE_ECORRUPTED), false);
    TAPI_RPC_LOG(rpcs, rbus_path_stat, "%s",
                 "%r exists=%d sock=%d mode=%o uid=%u gid=%u size=%llu", path,
                 out.retval, out.exists, out.is_sock, out.mode, out.uid,
                 out.gid, (unsigned long long)out.size);
    st->exists = out.exists;
    st->is_sock = out.is_sock;
    st->mode = out.mode;
    st->uid = out.uid;
    st->gid = out.gid;
    st->size = out.size;
    RETVAL_TE_ERRNO(rbus_path_stat, out.retval);
}

te_errno
rpc_rbus_plant(rcf_rpc_server *rpcs, const char *dir, const char *target,
               int count, bool fifo, rbus_ts_plant *res)
{
    tarpc_rbus_plant_in  in;
    tarpc_rbus_plant_out out;

    memset(&in, 0, sizeof(in));
    memset(&out, 0, sizeof(out));
    memset(res, 0, sizeof(*res));
    in.dir = (char *)dir;
    in.target = (char *)target;
    in.count = count;
    in.fifo = fifo;

    rcf_rpc_call(rpcs, "rbus_plant", &in, &out);
    CHECK_RETVAL_VAR_ERR_COND(rbus_plant, out.retval, false,
                              TE_RC(TE_TAPI, TE_ECORRUPTED), false);
    TAPI_RPC_LOG(rpcs, rbus_plant, "%s, %s, %d, %s",
                 "%r first_pid=%d planted=%d dir_uid=%u", dir, target, count,
                 fifo ? "fifo" : "link", out.retval, out.first_pid,
                 out.planted, out.dir_uid);
    res->first_pid = out.first_pid;
    res->planted = out.planted;
    res->dir_uid = out.dir_uid;
    RETVAL_TE_ERRNO(rbus_plant, out.retval);
}

te_errno
rpc_rbus_rm_tree(rcf_rpc_server *rpcs, const char *path)
{
    tarpc_rbus_rm_tree_in  in;
    tarpc_rbus_rm_tree_out out;

    memset(&in, 0, sizeof(in));
    memset(&out, 0, sizeof(out));
    in.path = (char *)path;

    rcf_rpc_call(rpcs, "rbus_rm_tree", &in, &out);
    CHECK_RETVAL_VAR_ERR_COND(rbus_rm_tree, out.retval, false,
                              TE_RC(TE_TAPI, TE_ECORRUPTED), false);
    TAPI_RPC_LOG(rpcs, rbus_rm_tree, "%s", "%r", path, out.retval);
    RETVAL_TE_ERRNO(rbus_rm_tree, out.retval);
}

te_errno
rpc_rbus_dir_scan(rcf_rpc_server *rpcs, const char *path, uint32_t uid,
                  rbus_ts_dir *res)
{
    tarpc_rbus_dir_scan_in  in;
    tarpc_rbus_dir_scan_out out;

    memset(&in, 0, sizeof(in));
    memset(&out, 0, sizeof(out));
    memset(res, 0, sizeof(*res));
    in.path = (char *)path;
    in.uid = uid;

    rcf_rpc_call(rpcs, "rbus_dir_scan", &in, &out);
    CHECK_RETVAL_VAR_ERR_COND(rbus_dir_scan, out.retval, false,
                              TE_RC(TE_TAPI, TE_ECORRUPTED), false);
    TAPI_RPC_LOG(rpcs, rbus_dir_scan, "%s, uid %u",
                 "%r exists=%d regular=%d links=%d fifos=%d other=%d "
                 "of_uid=%d", path, uid, out.retval, out.exists, out.regular,
                 out.links, out.fifos, out.other, out.of_uid);
    res->exists = out.exists;
    res->regular = out.regular;
    res->links = out.links;
    res->fifos = out.fifos;
    res->other = out.other;
    res->of_uid = out.of_uid;
    RETVAL_TE_ERRNO(rbus_dir_scan, out.retval);
}

te_errno
rpc_rbus_rm_prefix(rcf_rpc_server *rpcs, const char *dir, const char *prefix,
                   int *removed)
{
    tarpc_rbus_rm_prefix_in  in;
    tarpc_rbus_rm_prefix_out out;

    memset(&in, 0, sizeof(in));
    memset(&out, 0, sizeof(out));
    in.dir = (char *)dir;
    in.prefix = (char *)prefix;

    rcf_rpc_call(rpcs, "rbus_rm_prefix", &in, &out);
    CHECK_RETVAL_VAR_ERR_COND(rbus_rm_prefix, out.retval, false,
                              TE_RC(TE_TAPI, TE_ECORRUPTED), false);
    TAPI_RPC_LOG(rpcs, rbus_rm_prefix, "%s, %s", "%r removed=%d", dir, prefix,
                 out.retval, out.removed);
    if (removed != NULL)
        *removed = out.removed;
    RETVAL_TE_ERRNO(rbus_rm_prefix, out.retval);
}

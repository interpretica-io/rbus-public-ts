/** @file
 * @brief rbus-ts: context, processes of the bus and a raw bus client
 *
 * Copyright (C) 2026 Interpretica Unipessoal Lda
 */
#define TE_LGR_USER "RBUS TS"

#include "te_config.h"
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "te_defs.h"
#include "te_str.h"
#include "te_string.h"
#include "te_sleep.h"
#include "logger_api.h"
#include "rcf_api.h"
#include "tapi_job_factory_rpc.h"
#include "tapi_rpc_unistd.h"
#include "rbus_ts.h"

/* How long rtrouted and a provider get to come up. */
#define START_TIMEOUT_MS    8000
#define POLL_MS             200
/* A reply from the broker or a provider normally takes milliseconds. */
#define REPLY_TIMEOUT_MS    3000
/* rbus_open() + rbus_get() of the readiness probe. */
#define PROBE_TIMEOUT_MS    5000

/* Sanitizer settings of the bus processes: report and exit, no leak
 * report at exit (the tests stop the processes with a signal). */
static const char *san_env =
    "ASAN_OPTIONS=detect_leaks=0:abort_on_error=0:print_cmdline=1:"
    "handle_segv=1:detect_stack_use_after_return=0:"
    /* harness/sendfault.c comes before the ASan runtime in LD_PRELOAD */
    "verify_asan_link_order=0";

static te_errno
role_agent(const char *role, char *ta, size_t size)
{
    char        var[64];
    char        list[1024] = "";
    size_t      len = sizeof(list);
    const char *name;
    const char *p;
    te_errno    rc;

    TE_SPRINTF(var, "TE_RBUS_TA_%s", role);
    name = getenv(var);
    if (name == NULL || *name == '\0')
    {
        ERROR("Role %s has no agent: %s is not set (conf/env.*)", role, var);
        return TE_RC(TE_TAPI, TE_ENOENT);
    }
    rc = rcf_get_ta_list(list, &len);
    if (rc != 0)
        return rc;
    for (p = list; p < list + len && *p != '\0'; p += strlen(p) + 1)
    {
        if (strcmp(p, name) == 0)
        {
            te_strlcpy(ta, name, size);
            return 0;
        }
    }
    ERROR("Role %s: agent %s is not running", role, name);
    return TE_RC(TE_TAPI, TE_ENOENT);
}

static const char *
build_root(void)
{
    static char dflt[256];
    const char *b = getenv("RBUS_TS_BUILD");

    if (b != NULL && *b != '\0')
        return b;
    TE_SPRINTF(dflt, "%s/aob", getenv("HOME") ?: "/root");
    return dflt;
}

te_errno
rbus_ts_ctx_init(rbus_ts_ctx *ctx, const char *build)
{
    const char *root = build_root();
    te_errno    rc;

    memset(ctx, 0, sizeof(*ctx));
    if (strcmp(build, "vuln") != 0 && strcmp(build, "fixed") != 0)
    {
        ERROR("unknown build '%s'", build);
        return TE_RC(TE_TAPI, TE_EINVAL);
    }
    te_strlcpy(ctx->build, build, sizeof(ctx->build));

    rc = role_agent("IUT", ctx->iut_ta, sizeof(ctx->iut_ta));
    if (rc == 0)
        rc = role_agent("USER", ctx->user_ta, sizeof(ctx->user_ta));
    if (rc != 0)
        return rc;

    rc = rcf_rpc_server_get(ctx->iut_ta, "pco_iut", NULL,
                            RCF_RPC_SERVER_GET_REUSE, &ctx->iut);
    if (rc == 0)
        rc = rcf_rpc_server_get(ctx->user_ta, "pco_user", NULL,
                                RCF_RPC_SERVER_GET_REUSE, &ctx->user);
    if (rc == 0)
        rc = tapi_job_factory_rpc_create(ctx->iut, &ctx->factory);
    if (rc != 0)
    {
        ERROR("cannot set up the agents: %r", rc);
        return rc;
    }

    if (strcmp(build, "vuln") == 0)
    {
        te_snprintf(ctx->prefix, sizeof(ctx->prefix), "%s/rbus-asan", root);
        te_snprintf(ctx->client_lib, sizeof(ctx->client_lib),
                    "%s/rbus-plain/lib", root);
        te_snprintf(ctx->src, sizeof(ctx->src), "%s/rbus", root);
    }
    else
    {
        te_snprintf(ctx->prefix, sizeof(ctx->prefix), "%s/rbus-fixed-asan",
                    root);
        te_snprintf(ctx->client_lib, sizeof(ctx->client_lib),
                    "%s/rbus-fixed/lib", root);
        te_snprintf(ctx->src, sizeof(ctx->src), "%s/rbus-fixed-src", root);
    }
    RING("rbus-ts: build=%s prefix=%s iut=%s user=%s", build, ctx->prefix,
         ctx->iut_ta, ctx->user_ta);
    return 0;
}

void
rbus_ts_proc_stop(rbus_ts_proc *proc)
{
    if (proc->job == NULL)
        return;
    (void)tapi_job_stop(proc->job, SIGTERM, 1000);
    tapi_job_destroy(proc->job, 1000);
    memset(proc, 0, sizeof(*proc));
}

void
rbus_ts_ctx_fini(rbus_ts_ctx *ctx)
{
    rbus_ts_proc_stop(&ctx->provider);
    rbus_ts_proc_stop(&ctx->broker);
    if (ctx->factory != NULL)
    {
        tapi_job_factory_destroy(ctx->factory);
        ctx->factory = NULL;
    }
}

void
rbus_ts_path(const rbus_ts_ctx *ctx, const char *rel, char *buf, size_t size)
{
    te_snprintf(buf, size, "%s/%s", ctx->prefix, rel);
}

static te_errno
proc_start(rbus_ts_ctx *ctx, rbus_ts_proc *proc, const char *prog,
           const char **args, const char *const *extra_env)
{
    static char  ld[300];
    const char  *env[6];
    const char  *argv[8];
    char         path[300];
    size_t       n = 0;
    te_errno     rc;

    rbus_ts_path(ctx, "bin/", path, sizeof(path));
    te_strlcat(path, prog, sizeof(path));
    te_snprintf(ld, sizeof(ld), "LD_LIBRARY_PATH=%s/lib", ctx->prefix);
    env[0] = ld;
    env[1] = san_env;
    for (n = 0; extra_env != NULL && n < TE_ARRAY_LEN(env) - 3 &&
                extra_env[n] != NULL; n++)
        env[2 + n] = extra_env[n];
    env[2 + n] = NULL;
    n = 0;

    argv[n++] = path;
    for (; args != NULL && *args != NULL && n < TE_ARRAY_LEN(argv) - 1; args++)
        argv[n++] = *args;
    argv[n] = NULL;

    te_strlcpy(proc->name, prog, sizeof(proc->name));
    rc = tapi_job_simple_create(ctx->factory, &(tapi_job_simple_desc_t){
            .program    = path,
            .argv       = argv,
            .env        = env,
            .job_loc    = &proc->job,
            .stdout_loc = &proc->out,
            .stderr_loc = &proc->err,
            .filters = TAPI_JOB_SIMPLE_FILTERS(
                {.use_stdout = true, .use_stderr = true,
                 .filter_name = "log", .readable = false,
                 .log_level = TE_LL_RING, .re = ".+", .extract = 0,
                 .filter_var = &proc->log},
                {.use_stderr = true, .filter_name = "san", .readable = true,
                 .log_level = TE_LL_ERROR,
                 .re = "ERROR: AddressSanitizer: ([a-z-]+)", .extract = 1,
                 .filter_var = &proc->san},
                {.use_stderr = true, .filter_name = "frame", .readable = true,
                 .log_level = 0,
                 .re = "#[0-9]+ 0x[0-9a-f]+ in ([A-Za-z_][A-Za-z_0-9]*)",
                 .extract = 1, .filter_var = &proc->frame},
                /* glibc: "prog: file:line: func: Assertion `x' failed." */
                {.use_stderr = true, .filter_name = "assert", .readable = true,
                 .log_level = TE_LL_ERROR,
                 .re = ": ([A-Za-z_][A-Za-z_0-9]*): Assertion `",
                 .extract = 1, .filter_var = &proc->assertion},
                {.use_stderr = true, .filter_name = "fault", .readable = true,
                 .log_level = TE_LL_RING, .re = "rbus-ts-sendfault: (.*)",
                 .extract = 1, .filter_var = &proc->fault}),
        });
    if (rc != 0)
    {
        ERROR("cannot create the job of %s: %r", prog, rc);
        return rc;
    }
    rc = tapi_job_start(proc->job);
    if (rc != 0)
        ERROR("cannot start %s: %r", prog, rc);
    return rc;
}

void
rbus_ts_proc_faults(rbus_ts_proc *proc, int timeout_ms, te_string *out)
{
    tapi_job_buffer_t buf = TAPI_JOB_BUFFER_INIT;

    if (proc->job == NULL)
        return;
    while (tapi_job_receive(TAPI_JOB_CHANNEL_SET(proc->fault), timeout_ms,
                            &buf) == 0)
    {
        if (buf.data.len > 0)
            te_string_append(out, "%s\n", buf.data.ptr);
        te_string_reset(&buf.data);
        timeout_ms = 200;
    }
    te_string_free(&buf.data);
}

te_errno
rbus_ts_broker_start(rbus_ts_ctx *ctx)
{
    static const char *args[] = { "-f", "-l", "WARN", NULL };
    int                waited;
    te_errno           rc;

    /* a socket or a lock left by an earlier broker */
    RPC_AWAIT_ERROR(ctx->iut);
    rpc_unlink(ctx->iut, RBUS_TS_SOCK);
    RPC_AWAIT_ERROR(ctx->iut);
    rpc_unlink(ctx->iut, RBUS_TS_SOCK ".pid");

    rc = proc_start(ctx, &ctx->broker, "rtrouted", args, ctx->broker_env);
    if (rc != 0)
        return rc;

    for (waited = 0; waited < START_TIMEOUT_MS; waited += POLL_MS)
    {
        int fd = -1;
        int err = 0;

        te_motivated_msleep(POLL_MS, "wait for the rtrouted socket");
        rc = rpc_rbus_rt_connect(ctx->user, RBUS_TS_SOCK, &fd, &err);
        if (rc != 0)
            return rc;
        if (fd >= 0)
        {
            rpc_rbus_rt_close(ctx->user, fd);
            return 0;
        }
        if (!tapi_job_is_running(ctx->broker.job))
            break;
    }
    ERROR("rtrouted does not accept connections on %s", RBUS_TS_SOCK);
    return TE_RC(TE_TAPI, TE_ETIMEDOUT);
}

te_errno
rbus_ts_provider_start(rbus_ts_ctx *ctx, const char *prog,
                       const char *ready_param)
{
    rbus_ts_get_res res;
    int             waited;
    te_errno        rc;

    rc = proc_start(ctx, &ctx->provider, prog, NULL, NULL);
    if (rc != 0)
        return rc;

    for (waited = 0; waited < START_TIMEOUT_MS; waited += POLL_MS)
    {
        te_motivated_msleep(POLL_MS, "wait for the provider to register");
        rc = rpc_rbus_client_get(ctx->iut, ctx->client_lib, ready_param,
                                 PROBE_TIMEOUT_MS, &res);
        if (rc != 0)
            return rc;
        if (res.open_rc == 0 && res.get_rc == 0)
            return 0;
        if (!tapi_job_is_running(ctx->provider.job))
            break;
    }
    ERROR("%s does not answer a get of %s", prog, ready_param);
    return TE_RC(TE_TAPI, TE_ETIMEDOUT);
}

void
rbus_ts_body_method(te_dbuf *b, const char *method, const char *param,
                    const te_dbuf *value)
{
    rbus_ts_mp_i32(b, 0);               /* session id */
    rbus_ts_mp_str(b, method);
    if (value == NULL)
    {
        rbus_ts_mp_i32(b, 0);           /* no in-params */
    }
    else
    {
        rbus_ts_mp_i32(b, 1);           /* in-params: an object */
        rbus_ts_mp_str(b, "");          /* object name */
        rbus_ts_mp_i32(b, 0);           /* object type */
        rbus_ts_mp_i32(b, 1);           /* one property */
        rbus_ts_mp_str(b, param);
        te_dbuf_append(b, value->ptr, value->len);
        rbus_ts_mp_i32(b, 0);           /* no children */
    }
    rbus_ts_mp_finish(b, "METHOD_RPC");
}

te_errno
rbus_ts_value(te_dbuf *b, const char *type, int n)
{
    static const uint8_t truth = 1;

    if (strcmp(type, "int32") == 0)
    {
        rbus_ts_mp_i32(b, RBUS_TS_T_INT32);
        rbus_ts_mp_i32(b, n);
    }
    else if (strcmp(type, "string") == 0)
    {
        /* the value decoder reads strings as bin with the NUL inside */
        rbus_ts_mp_i32(b, RBUS_TS_T_STRING);
        rbus_ts_mp_bin(b, "x", 2);
    }
    else if (strcmp(type, "bytes") == 0)
    {
        uint8_t *data = TE_ALLOC(n > 0 ? n : 1);

        memset(data, 'A', n);
        rbus_ts_mp_i32(b, RBUS_TS_T_BYTES);
        rbus_ts_mp_bin(b, data, n);
        free(data);
    }
    else if (strcmp(type, "boolean") == 0)
    {
        rbus_ts_mp_i32(b, RBUS_TS_T_BOOLEAN);
        rbus_ts_mp_bin(b, &truth, 1);
    }
    else if (strcmp(type, "none") == 0)
    {
        rbus_ts_mp_i32(b, RBUS_TS_T_NONE);
        rbus_ts_mp_bin(b, "", 0);
    }
    else if (strcmp(type, "object") == 0)
    {
        rbus_ts_mp_i32(b, RBUS_TS_T_OBJECT);
        rbus_ts_mp_str(b, "");          /* name */
        rbus_ts_mp_i32(b, 0);           /* type */
        rbus_ts_mp_i32(b, 0);           /* no properties */
        rbus_ts_mp_i32(b, 0);           /* no children */
    }
    else if (strcmp(type, "property") == 0)
    {
        rbus_ts_mp_i32(b, RBUS_TS_T_PROPERTY);
        rbus_ts_mp_i32(b, 1);           /* one property */
        rbus_ts_mp_str(b, "p");
        rbus_ts_mp_i32(b, RBUS_TS_T_INT32);
        rbus_ts_mp_i32(b, n);
    }
    else
    {
        ERROR("unknown value type '%s'", type);
        return TE_RC(TE_TAPI, TE_EINVAL);
    }
    return 0;
}

te_errno
rbus_ts_method_provider_start(rbus_ts_ctx *ctx, const char *prog,
                              const char *method)
{
    rbus_ts_client cl = { .fd = -1 };
    rbus_ts_msg    reply = { .payload = TE_DBUF_INIT(0) };
    te_dbuf        body = TE_DBUF_INIT(0);
    int            waited;
    te_errno       rc;

    rc = proc_start(ctx, &ctx->provider, prog, NULL, NULL);
    if (rc != 0)
        return rc;

    rbus_ts_body_method(&body, method, NULL, NULL);
    rc = rbus_ts_client_open(&cl, ctx->user, "ready");
    for (waited = 0; rc == 0 && waited < START_TIMEOUT_MS; waited += POLL_MS)
    {
        te_motivated_msleep(POLL_MS, "wait for the provider to register");
        rbus_ts_msg_free(&reply);
        rc = rbus_ts_client_request(&cl, method, &body, 1000, &reply);
        /* until the method is registered, rtrouted bounces the request */
        if (rc == 0 && reply.got &&
            (reply.flags & RBUS_TS_F_UNDELIVERABLE) == 0)
            break;
        reply.got = false;
        if (!tapi_job_is_running(ctx->provider.job))
            break;
    }
    if (rc == 0 && !reply.got)
    {
        ERROR("%s does not answer a call of %s", prog, method);
        rc = TE_RC(TE_TAPI, TE_ETIMEDOUT);
    }
    rbus_ts_client_close(&cl);
    rbus_ts_msg_free(&reply);
    te_dbuf_free(&body);
    return rc;
}

bool
rbus_ts_proc_alive(rbus_ts_proc *proc)
{
    return proc->job != NULL && tapi_job_is_running(proc->job);
}

void
rbus_ts_proc_san(rbus_ts_proc *proc, int timeout_ms, rbus_ts_san *san)
{
    tapi_job_buffer_t buf = TAPI_JOB_BUFFER_INIT;
    tapi_job_status_t st;

    memset(san, 0, sizeof(*san));
    san->frames = (te_string)TE_STRING_INIT;
    if (proc->job == NULL)
        return;

    /* the report is complete once the process has ended */
    if (timeout_ms > 0)
        (void)tapi_job_wait(proc->job, timeout_ms, &st);

    while (tapi_job_receive(TAPI_JOB_CHANNEL_SET(proc->san), 500, &buf) == 0)
    {
        if (buf.data.len > 0 && !san->reported)
        {
            san->reported = true;
            te_strlcpy(san->kind, buf.data.ptr, sizeof(san->kind));
        }
        te_string_reset(&buf.data);
    }
    while (tapi_job_receive(TAPI_JOB_CHANNEL_SET(proc->frame), 200,
                            &buf) == 0)
    {
        if (buf.data.len > 0)
            te_string_append(&san->frames, "%s\n", buf.data.ptr);
        te_string_reset(&buf.data);
    }
    while (tapi_job_receive(TAPI_JOB_CHANNEL_SET(proc->assertion), 200,
                            &buf) == 0)
    {
        if (buf.data.len > 0 && san->assert_func[0] == '\0')
            te_strlcpy(san->assert_func, buf.data.ptr,
                       sizeof(san->assert_func));
        te_string_reset(&buf.data);
    }
    te_string_free(&buf.data);
    if (san->assert_func[0] != '\0')
        RING("%s: assertion failed in %s", proc->name, san->assert_func);
    if (san->reported)
        RING("%s: sanitizer report '%s', frames:\n%s", proc->name, san->kind,
             te_string_value(&san->frames));
}

bool
rbus_ts_san_has_frame(const rbus_ts_san *san, const char *func)
{
    const char *p = san->frames.ptr;
    size_t      len = strlen(func);

    while (p != NULL && *p != '\0')
    {
        if (strncmp(p, func, len) == 0 && p[len] == '\n')
            return true;
        p = strchr(p, '\n');
        if (p != NULL)
            p++;
    }
    return false;
}

void
rbus_ts_san_free(rbus_ts_san *san)
{
    te_string_free(&san->frames);
}

void
rbus_ts_msg_free(rbus_ts_msg *msg)
{
    te_dbuf_free(&msg->payload);
}

te_errno
rbus_ts_client_send(rbus_ts_client *cl, const char *topic, const char *reply,
                    uint32_t flags, const void *payload, size_t len)
{
    te_dbuf  frame = TE_DBUF_INIT(0);
    bool     timed_out = false;
    size_t   sent = 0;
    te_errno rc;

    rbus_ts_frame(&frame, topic, reply, flags, ++cl->seq, payload, len);
    rc = rpc_rbus_rt_send(cl->rpcs, cl->fd, frame.ptr, frame.len,
                          REPLY_TIMEOUT_MS, &sent, &timed_out);
    if (rc == 0 && (timed_out || sent != frame.len))
        rc = TE_RC(TE_TAPI, TE_ETIMEDOUT);
    te_dbuf_free(&frame);
    return rc;
}

te_errno
rbus_ts_client_subscribe(rbus_ts_client *cl, int add, const char *topic,
                         int route_id)
{
    te_string json = TE_STRING_INIT;
    te_errno  rc;

    rbus_ts_sub_json(&json, add, topic, route_id);
    /* rtMessage_FromBytes() reads the payload as a C string */
    rc = rbus_ts_client_send(cl, RBUS_TS_SUBSCRIBE, NULL, 0, json.ptr,
                             json.len + 1);
    te_string_free(&json);
    return rc;
}

te_errno
rbus_ts_client_connect(rbus_ts_client *cl, rcf_rpc_server *rpcs,
                       const char *tag)
{
    static unsigned int n;
    int                 err = 0;
    te_errno            rc;

    memset(cl, 0, sizeof(*cl));
    cl->rpcs = rpcs;
    cl->fd = -1;
    te_snprintf(cl->inbox, sizeof(cl->inbox), "rbus-ts.%s.INBOX.%d.%u", tag,
                (int)getpid(), ++n);

    rc = rpc_rbus_rt_connect(rpcs, RBUS_TS_SOCK, &cl->fd, &err);
    if (rc != 0)
        return rc;
    if (cl->fd < 0)
        return TE_OS_RC(TE_TAPI, err);
    return 0;
}

te_errno
rbus_ts_client_open(rbus_ts_client *cl, rcf_rpc_server *rpcs, const char *tag)
{
    te_string           json = TE_STRING_INIT;
    rbus_ts_msg         msg = { .payload = TE_DBUF_INIT(0) };
    te_errno            rc;

    rc = rbus_ts_client_connect(cl, rpcs, tag);
    if (rc != 0)
        return rc;

    /* as rtConnection does: the inbox route, with a reply requested */
    rbus_ts_sub_json(&json, 1, cl->inbox, 1);
    rc = rbus_ts_client_send(cl, RBUS_TS_SUBSCRIBE, cl->inbox,
                             RBUS_TS_F_REQUEST, json.ptr, json.len + 1);
    te_string_free(&json);
    if (rc == 0)
        rc = rpc_rbus_rt_recv(rpcs, cl->fd, REPLY_TIMEOUT_MS, cl->inbox,
                              &msg);
    if (rc == 0 && !msg.got)
        rc = TE_RC(TE_TAPI, TE_ETIMEDOUT);
    rbus_ts_msg_free(&msg);
    return rc;
}

void
rbus_ts_client_close(rbus_ts_client *cl)
{
    if (cl->rpcs != NULL)
        rpc_rbus_rt_close(cl->rpcs, cl->fd);
    cl->fd = -1;
}

te_errno
rbus_ts_client_request(rbus_ts_client *cl, const char *topic,
                       const te_dbuf *body, int timeout_ms, rbus_ts_msg *msg)
{
    te_errno rc;

    rc = rbus_ts_client_send(cl, topic, cl->inbox, RBUS_TS_F_REQUEST,
                             body->ptr, body->len);
    if (rc != 0)
        return rc;
    return rpc_rbus_rt_recv(cl->rpcs, cl->fd, timeout_ms, cl->inbox, msg);
}

bool
rbus_ts_broker_answers(rcf_rpc_server *rpcs, int timeout_ms)
{
    rbus_ts_client cl;
    te_errno       rc;

    UNUSED(timeout_ms);
    rc = rbus_ts_client_open(&cl, rpcs, "probe");
    rbus_ts_client_close(&cl);
    return rc == 0;
}

void
rbus_ts_chart(const char *tool, const char *name, const char *title,
              double value)
{
    te_mi_logger *logger = NULL;

    if (te_mi_logger_meas_create(tool, &logger) != 0 || logger == NULL)
        return;
    te_mi_logger_add_meas(logger, NULL, TE_MI_MEAS_RPS, name,
                          TE_MI_MEAS_AGGR_SINGLE, value,
                          TE_MI_MEAS_MULTIPLIER_PLAIN);
    te_mi_logger_add_meas_view(logger, NULL, TE_MI_MEAS_VIEW_LINE_GRAPH,
                               name, title);
    te_mi_logger_meas_graph_axis_add_name(logger, NULL,
                               TE_MI_MEAS_VIEW_LINE_GRAPH, name,
                               TE_MI_GRAPH_AXIS_X, TE_MI_GRAPH_AUTO_SEQNO);
    te_mi_logger_meas_graph_axis_add(logger, NULL,
                               TE_MI_MEAS_VIEW_LINE_GRAPH, name,
                               TE_MI_GRAPH_AXIS_Y, TE_MI_MEAS_RPS, name);
    te_mi_logger_destroy(logger);
}

/* The value of "key=" in the [Service] section, or NULL. */
static bool
unit_value(const char *text, const char *key, te_string *val)
{
    const char *p = text;
    bool        in_service = false;
    size_t      klen = strlen(key);

    te_string_reset(val);
    while (p != NULL && *p != '\0')
    {
        const char *eol = strchr(p, '\n');
        size_t      len = eol != NULL ? (size_t)(eol - p) : strlen(p);

        while (len > 0 && (*p == ' ' || *p == '\t'))
        {
            p++;
            len--;
        }
        if (len > 0 && *p == '[')
            in_service = (len >= 9 && strncmp(p, "[Service]", 9) == 0);
        else if (in_service && len > klen && strncmp(p, key, klen) == 0 &&
                 p[klen] == '=')
        {
            te_string_append(val, "%.*s", (int)(len - klen - 1),
                             p + klen + 1);
            return true;
        }
        p = eol != NULL ? eol + 1 : NULL;
    }
    return false;
}

te_errno
rbus_ts_unit_audit(const char *text, const char *name,
                   tapi_kernel_issues *issues)
{
    te_string val = TE_STRING_INIT;

    if (text == NULL || strstr(text, "[Service]") == NULL)
    {
        ERROR("%s: not a systemd unit with a [Service] section", name);
        return TE_RC(TE_TAPI, TE_EPROTO);
    }

    if (!unit_value(text, "User", &val) || strcmp(te_string_value(&val), "root") == 0)
        tapi_kernel_issues_add(issues, "unit.root", name,
                               "the service runs as root");
    if (!unit_value(text, "Restart", &val) || strcmp(te_string_value(&val), "no") == 0)
        tapi_kernel_issues_add(issues, "unit.no-restart", name,
                               "Restart=%s", val.len > 0 ? te_string_value(&val) : "(unset)");
    if (!unit_value(text, "NoNewPrivileges", &val) &&
        !unit_value(text, "ProtectSystem", &val) &&
        !unit_value(text, "PrivateTmp", &val))
        tapi_kernel_issues_add(issues, "unit.no-hardening", name,
                               "no NoNewPrivileges, ProtectSystem or "
                               "PrivateTmp");
    if (strstr(text, "/bin/sh -c") != NULL)
        tapi_kernel_issues_add(issues, "unit.shell", name,
                               "a command runs through /bin/sh -c");
    te_string_free(&val);
    return 0;
}

void
rbus_ts_issues_by_dir(const tapi_kernel_issues *src, tapi_kernel_issues *dst)
{
    size_t i;

    tapi_kernel_issues_log(src);
    for (i = 0; i < tapi_kernel_issues_count(src); i++)
    {
        const tapi_kernel_issue *is = te_vec_get(&src->items, i);
        const char              *slash = strrchr(is->subject, '/');
        char                     dir[256];

        if (slash == NULL || slash == is->subject)
            te_strlcpy(dir, is->subject, sizeof(dir));
        else
            te_snprintf(dir, sizeof(dir), "%.*s",
                        (int)(slash - is->subject), is->subject);
        tapi_kernel_issues_add(dst, is->check, dir, "%s", is->subject);
    }
}

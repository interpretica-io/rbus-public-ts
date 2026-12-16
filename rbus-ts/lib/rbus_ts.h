/** @file
 * @brief rbus-ts: helpers shared by the tests
 *
 * Three parts:
 *
 * - the context: the Test Agents by role, the build under test and the
 *   rbus processes the test started on the IUT agent (tapi_job);
 * - the wire: rtMessage frames and rbusMessage (msgpack) bodies, built on
 *   the engine (pure logic, no I/O), see rbus_ts_wire.c;
 * - the RPCs of agent/rpcs_rbus, see rbus_ts_rpc.c.
 *
 * Copyright (C) 2026 Interpretica Unipessoal Lda
 */
#ifndef __RBUS_TS_H__
#define __RBUS_TS_H__

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "te_errno.h"
#include "te_dbuf.h"
#include "te_string.h"
#include "rcf_rpc.h"
#include "tapi_job.h"
#include "te_mi_log.h"
#include "tapi_kernel_issue.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Socket of rtrouted. The path is fixed in rtrouted and librbus. */
#define RBUS_TS_SOCK            "/tmp/rtrouted"
/** Control topic of rtrouted for subscriptions. */
#define RBUS_TS_SUBSCRIBE       "_RTROUTED.INBOX.SUBSCRIBE"

/** rtMessage flags. */
#define RBUS_TS_F_REQUEST       0x01
#define RBUS_TS_F_RESPONSE      0x02
/* rtrouted bounces a request that no route takes with this flag */
#define RBUS_TS_F_UNDELIVERABLE 0x04

/** rbusValue type codes on the wire. */
#define RBUS_TS_T_BOOLEAN       0x500
#define RBUS_TS_T_INT32         0x507
#define RBUS_TS_T_STRING        0x50e
#define RBUS_TS_T_BYTES         0x50f
#define RBUS_TS_T_PROPERTY      0x510
#define RBUS_TS_T_OBJECT        0x511
#define RBUS_TS_T_NONE          0x512

/* rbusError_t codes the tests check. */
#define RBUS_TS_E_SUCCESS       0
#define RBUS_TS_E_INVALID_INPUT 2

/** Parameters of rbusTestProvider used by the tests. */
#define RBUS_TS_PARAM_BOOL      "Device.TestProvider.Value.BOOLEAN"
#define RBUS_TS_PARAM_INT32     "Device.TestProvider.Value.INT32"

/** Parameter of rbusSampleProvider used by the smoke scenario. */
#define RBUS_TS_SAMPLE_INT      "Device.SampleProvider.SampleData.IntData"

/** A process of the bus started by a test. */
typedef struct rbus_ts_proc {
    tapi_job_t         *job;
    tapi_job_channel_t *out;        /**< stdout */
    tapi_job_channel_t *err;        /**< stderr */
    tapi_job_channel_t *log;        /**< every line, readable */
    tapi_job_channel_t *san;        /**< sanitizer report lines */
    tapi_job_channel_t *frame;      /**< function names of stack frames */
    tapi_job_channel_t *assertion;  /**< function of a failed assert() */
    tapi_job_channel_t *fault;      /**< lines of harness/sendfault.c */
    char                name[64];
} rbus_ts_proc;

/** What a sanitizer reported about a process. */
typedef struct rbus_ts_san {
    bool       reported;    /**< there was a report */
    char       kind[64];    /**< e.g. "heap-use-after-free" */
    te_string  frames;      /**< function names, one per line */
    char       assert_func[64]; /**< function whose assert() failed, or "" */
} rbus_ts_san;

/** Test context. */
typedef struct rbus_ts_ctx {
    char                iut_ta[64];     /**< runs the bus, as root */
    char                user_ta[64];    /**< an ordinary local user */
    rcf_rpc_server     *iut;
    rcf_rpc_server     *user;
    tapi_job_factory_t *factory;        /**< jobs on the IUT agent */
    char                build[16];      /**< "vuln" or "fixed" */
    char                prefix[256];    /**< sanitizer build of the bus */
    char                client_lib[256];/**< plain build, for dlopen() */
    char                src[256];       /**< source tree of the bus */
    rbus_ts_proc        broker;
    rbus_ts_proc        provider;
    /** More environment of the broker, e.g. "LD_PRELOAD=...", NULL-ended */
    const char         *broker_env[4];
} rbus_ts_ctx;

/**
 * Resolve the agents by role, create the RPC servers and the job factory,
 * and select a build.
 *
 * Roles come from the environment (conf/env.*): TE_RBUS_TA_IUT and
 * TE_RBUS_TA_USER. The builds are under RBUS_TS_BUILD (harness/build-live.sh).
 *
 * @param ctx   Context to fill.
 * @param build "vuln" (the upstream code) or "fixed" (with the fixes).
 */
extern te_errno rbus_ts_ctx_init(rbus_ts_ctx *ctx, const char *build);

/**
 * Read the lines that harness/sendfault.c wrote in a process.
 *
 * @param proc          The process.
 * @param timeout_ms    How long to wait for the first line.
 * @param out           The lines, one per line.
 */
extern void rbus_ts_proc_faults(rbus_ts_proc *proc, int timeout_ms,
                                te_string *out);

/** Stop the processes the test started and release the context. */
extern void rbus_ts_ctx_fini(rbus_ts_ctx *ctx);

/** Start rtrouted as root on the IUT agent and wait for its socket. */
extern te_errno rbus_ts_broker_start(rbus_ts_ctx *ctx);

/**
 * Start a program of the build (e.g. rbusTestProvider) and wait until
 * @p ready_param answers a get through librbus.
 */
extern te_errno rbus_ts_provider_start(rbus_ts_ctx *ctx, const char *prog,
                                       const char *ready_param);

/**
 * Start a program of the build that registers only methods (e.g.
 * rbus_session_mgr) and wait until a METHOD_RPC of @p method with no
 * in-params gets a reply from it, sent by the user agent.
 */
extern te_errno rbus_ts_method_provider_start(rbus_ts_ctx *ctx,
                                              const char *prog,
                                              const char *method);

/**
 * A METHOD_RPC request body, as librbus sends it, with one in-param.
 *
 * @param value encoded value of the in-param (type and data), or @c NULL
 *              for a request with no in-params.
 */
extern void rbus_ts_body_method(te_dbuf *b, const char *method,
                                const char *param, const te_dbuf *value);

/**
 * An encoded rbus value of the types the tests use: @c int32 (@p n is the
 * value), @c string ("x"), @c bytes (@p n bytes 'A'), @c boolean, @c none,
 * @c object (empty object) and @c property (a list of one int32 property).
 *
 * @return @c TE_EINVAL for an unknown type name.
 */
extern te_errno rbus_ts_value(te_dbuf *b, const char *type, int n);

/** Whether a process is still running. */
extern bool rbus_ts_proc_alive(rbus_ts_proc *proc);

/**
 * Wait up to @p timeout_ms for a process to end, then collect what its
 * sanitizer reported. @p san is initialized here; free it with
 * rbus_ts_san_free().
 */
extern void rbus_ts_proc_san(rbus_ts_proc *proc, int timeout_ms,
                             rbus_ts_san *san);

/** Whether a function name is among the frames of a report. */
extern bool rbus_ts_san_has_frame(const rbus_ts_san *san, const char *func);

/** Release a sanitizer report. */
extern void rbus_ts_san_free(rbus_ts_san *san);

/** Stop a process (SIGTERM, then SIGKILL) and release its job. */
extern void rbus_ts_proc_stop(rbus_ts_proc *proc);

/** Paths of the build. */
extern void rbus_ts_path(const rbus_ts_ctx *ctx, const char *rel,
                         char *buf, size_t size);

/**
 * Wire: an rtMessage frame. The header is built the way rtMessageHeader
 * encodes it.
 */
extern void rbus_ts_frame(te_dbuf *out, const char *topic, const char *reply,
                          uint32_t flags, uint32_t seq,
                          const void *payload, size_t len);

/** Wire: the JSON payload of a subscribe or unsubscribe. */
extern void rbus_ts_sub_json(te_string *out, int add, const char *topic,
                             int route_id);

/** msgpack: an rbus string, which carries its terminating NUL. */
extern void rbus_ts_mp_str(te_dbuf *b, const char *s);
/** msgpack: an int32 as rbusMessage writes it (0xd2 + 4 bytes). */
extern void rbus_ts_mp_i32(te_dbuf *b, int32_t v);
/** msgpack: a bin with @p len bytes. */
extern void rbus_ts_mp_bin(te_dbuf *b, const void *data, size_t len);
/** Append the meta section (method, trace parent and state) and its
 * offset, which ends every rbusMessage. */
extern void rbus_ts_mp_finish(te_dbuf *b, const char *method);

/**
 * Read the first item of an rbusMessage body as an integer: the status of
 * a reply.
 *
 * @return @c TE_EPROTO when the body does not start with an integer.
 */
extern te_errno rbus_ts_mp_first_int(const uint8_t *data, size_t len,
                                     int64_t *value);

/** A frame read on the agent. */
typedef struct rbus_ts_msg {
    bool     got;
    bool     closed;
    bool     bad_frame;
    uint32_t seq;
    uint32_t flags;
    uint32_t control;
    bool     has_times;     /**< header has T1..T5 (MSG_ROUNDTRIP_TIME) */
    uint64_t t3;            /**< T3: when the router dispatched the request */
    char     topic[256];
    char     reply[256];
    te_dbuf  payload;
} rbus_ts_msg;

/** Release the payload of a frame. */
extern void rbus_ts_msg_free(rbus_ts_msg *msg);

/** RPC: connect to the rtrouted socket. *fd is -1 and *err the errno when
 * the connection is refused. */
extern te_errno rpc_rbus_rt_connect(rcf_rpc_server *rpcs, const char *path,
                                    int *fd, int *err);

/** RPC: send bytes, waiting at most @p timeout_ms for the peer. */
extern te_errno rpc_rbus_rt_send(rcf_rpc_server *rpcs, int fd,
                                 const void *data, size_t len,
                                 int timeout_ms, size_t *sent,
                                 bool *timed_out);

/** RPC: read one frame on @p want_topic (any topic when NULL). */
extern te_errno rpc_rbus_rt_recv(rcf_rpc_server *rpcs, int fd,
                                 int timeout_ms, const char *want_topic,
                                 rbus_ts_msg *msg);

/** RPC: read and count frames for @p duration_ms. */
extern te_errno rpc_rbus_rt_drain(rcf_rpc_server *rpcs, int fd,
                                  int duration_ms, unsigned int *frames,
                                  uint64_t *bytes, bool *closed);

/** RPC: close the socket. */
extern void rpc_rbus_rt_close(rcf_rpc_server *rpcs, int fd);

/** What rbus_client_get() reported. */
typedef struct rbus_ts_get_res {
    int  open_rc;
    int  get_rc;
    bool timed_out;
    bool crashed;
    int  signo;
    char value[256];
} rbus_ts_get_res;

/** RPC: rbus_open() + rbus_get() of the real librbus in @p libdir. */
extern te_errno rpc_rbus_client_get(rcf_rpc_server *rpcs, const char *libdir,
                                    const char *name, int timeout_ms,
                                    rbus_ts_get_res *res);

/** What rbus_path_stat() found. */
typedef struct rbus_ts_stat {
    bool     exists;
    bool     is_sock;
    uint32_t mode;
    uint32_t uid;
    uint32_t gid;
    uint64_t size;
} rbus_ts_stat;

/** What rbus_dir_scan() found in a directory. */
typedef struct rbus_ts_dir {
    bool exists;        /**< a directory, not a link to one */
    int  regular;
    int  links;
    int  fifos;
    int  other;
    int  of_uid;        /**< entries of the uid asked for */
} rbus_ts_dir;

/** RPC: count the entries of a directory by type, and those @p uid owns. */
extern te_errno rpc_rbus_dir_scan(rcf_rpc_server *rpcs, const char *path,
                                  uint32_t uid, rbus_ts_dir *res);

/** RPC: remove every entry of @p dir whose name starts with @p prefix. */
extern te_errno rpc_rbus_rm_prefix(rcf_rpc_server *rpcs, const char *dir,
                                   const char *prefix, int *removed);

/** RPC: lstat() of a path on the agent. */
extern te_errno rpc_rbus_path_stat(rcf_rpc_server *rpcs, const char *path,
                                   rbus_ts_stat *st);

/** What rbus_plant() did. */
typedef struct rbus_ts_plant {
    int      first_pid;     /**< first process ID with an entry */
    int      planted;       /**< entries made */
    uint32_t dir_uid;       /**< owner of the directory */
} rbus_ts_plant;

/**
 * RPC: as the agent's user, make @p dir if missing and put an entry at
 * <dir>/<pid>_1 for each of the next @p count process IDs: a link to
 * @p target, or a FIFO when @p fifo is true.
 */
extern te_errno rpc_rbus_plant(rcf_rpc_server *rpcs, const char *dir,
                               const char *target, int count, bool fifo,
                               rbus_ts_plant *res);

/** RPC: remove a directory tree without following links. */
extern te_errno rpc_rbus_rm_tree(rcf_rpc_server *rpcs, const char *path);

/** One process from rbus_proc_owners(). */
typedef struct rbus_ts_proc_owner {
    int      pid;
    uint32_t ruid;
    uint32_t euid;
    uint32_t suid;
    uint32_t fsuid;
    char     name[64];
} rbus_ts_proc_owner;

/** RPC: the UIDs of every process. *procs is allocated; free() it. */
extern te_errno rpc_rbus_proc_owners(rcf_rpc_server *rpcs, bool *no_proc,
                                     rbus_ts_proc_owner **procs, size_t *n);

/**
 * A client of the bus on the user agent: a connection to rtrouted with an
 * inbox registered, as librbus makes one.
 */
typedef struct rbus_ts_client {
    rcf_rpc_server *rpcs;
    int             fd;
    uint32_t        seq;
    char            inbox[128];
} rbus_ts_client;

/**
 * Connect to rtrouted as a raw rtmessage client, without the inbox
 * subscription that rtConnection makes first. The inbox name is still set,
 * so that the caller can subscribe to it later.
 */
extern te_errno rbus_ts_client_connect(rbus_ts_client *cl,
                                       rcf_rpc_server *rpcs, const char *tag);

/** Connect and register the inbox. The broker's reply is awaited. */
extern te_errno rbus_ts_client_open(rbus_ts_client *cl, rcf_rpc_server *rpcs,
                                    const char *tag);

/** Close the connection. */
extern void rbus_ts_client_close(rbus_ts_client *cl);

/** Send a raw frame. */
extern te_errno rbus_ts_client_send(rbus_ts_client *cl, const char *topic,
                                    const char *reply, uint32_t flags,
                                    const void *payload, size_t len);

/** Send a subscribe/unsubscribe to rtrouted, without a reply. */
extern te_errno rbus_ts_client_subscribe(rbus_ts_client *cl, int add,
                                         const char *topic, int route_id);

/**
 * Send an rbusMessage request to @p topic with the client's inbox as the
 * reply topic, and wait for the reply on the inbox.
 *
 * @param msg   Reply (msg->got is false when none came in time).
 */
extern te_errno rbus_ts_client_request(rbus_ts_client *cl, const char *topic,
                                       const te_dbuf *body, int timeout_ms,
                                       rbus_ts_msg *msg);

/**
 * Whether rtrouted serves a new client: connect, register an inbox and get
 * the broker's reply within @p timeout_ms.
 */
extern bool rbus_ts_broker_answers(rcf_rpc_server *rpcs, int timeout_ms);

/** A GET of one name, as librbus sends it. */
extern void rbus_ts_body_get(te_dbuf *b, const char *name);

/**
 * Audit a systemd unit of the bus (conf/rbus.service of the source tree)
 * against the hardening a root service on a shared host needs. Each
 * finding is one issue with the check id and @p name as the subject:
 *
 * - @c unit.root: no User= (the service runs as root);
 * - @c unit.no-restart: Restart=no, a crash of the broker is permanent;
 * - @c unit.no-hardening: none of NoNewPrivileges=, ProtectSystem=,
 *   PrivateTmp=;
 * - @c unit.shell: a command line runs through /bin/sh -c.
 *
 * @return @c TE_EPROTO when @p text has no [Service] section: an unknown
 *         format is an error, never an empty result.
 */
extern te_errno rbus_ts_unit_audit(const char *text, const char *name,
                                   tapi_kernel_issues *issues);

/**
 * Fold the issues of @p src into @p dst by check and directory of the
 * subject: "fs.owner: /usr/bin/a" and "fs.owner: /usr/bin/b" become one
 * "fs.owner: /usr/bin". A host verdict then stays short and the same from
 * run to run; the full list is logged.
 */
extern void rbus_ts_issues_by_dir(const tapi_kernel_issues *src,
                                  tapi_kernel_issues *dst);

/** Log one point of a measurement as an MI line graph. */
extern void rbus_ts_chart(const char *tool, const char *name,
                          const char *title, double value);

#ifdef __cplusplus
}
#endif
#endif /* __RBUS_TS_H__ */

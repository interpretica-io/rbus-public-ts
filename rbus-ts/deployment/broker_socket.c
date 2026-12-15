/* Copyright (C) 2026 Interpretica Unipessoal Lda
 * SPDX-License-Identifier: Apache-2.0 */
/** @file
 * @brief Deployment: who can reach the broker
 *
 * rtrouted runs as root and creates /tmp/rtrouted. The test starts it the
 * way the unit does (as root), then records who owns the process and who
 * may connect to the socket. Every client of the bus is trusted the same
 * way: there is no authentication on the socket. A connection from the
 * USER agent, an ordinary local account, proves the reach.
 *
 * Copyright (C) 2026 Interpretica Unipessoal Lda
 */
#define TE_TEST_NAME "deployment/broker_socket"

#include "te_config.h"
#include <stdlib.h>
#include <string.h>
#include "tapi_test.h"
#include "tapi_rpc_unistd.h"
#include "rbus_ts.h"

int
main(int argc, char **argv)
{
    const char         *build;
    rbus_ts_ctx         ctx = { .factory = NULL };
    tapi_kernel_issues  issues;
    te_string           verdict = TE_STRING_INIT;
    rbus_ts_stat        st;
    rbus_ts_proc_owner *procs = NULL;
    size_t              n = 0;
    size_t              i;
    bool                no_proc = false;
    bool                seen = false;
    int                 fd = -1;
    int                 err = 0;

    TEST_START;
    TEST_GET_STRING_PARAM(build);
    tapi_kernel_issues_init(&issues);
    memset(&st, 0, sizeof(st));
    CHECK_RC(rbus_ts_ctx_init(&ctx, build));

    TEST_STEP("Start rtrouted (%s) as root", build);
    CHECK_RC(rbus_ts_broker_start(&ctx));

    TEST_STEP("Check the socket %s", RBUS_TS_SOCK);
    /* tapi_fs_stat() lists files and directories, not sockets */
    CHECK_RC(rpc_rbus_path_stat(ctx.iut, RBUS_TS_SOCK, &st));
    RING("%s mode %o uid %u", RBUS_TS_SOCK, st.mode, st.uid);
    if (!st.exists || !st.is_sock)
        TEST_FAIL("%s is not a socket", RBUS_TS_SOCK);
    if ((st.mode & 0002) != 0)
        tapi_kernel_issues_add(&issues, "ipc.world-writable", RBUS_TS_SOCK,
                               "mode %o", st.mode);

    TEST_STEP("Connect as the local user of agent %s", ctx.user_ta);
    CHECK_RC(rpc_rbus_rt_connect(ctx.user, RBUS_TS_SOCK, &fd, &err));
    if (fd >= 0)
        tapi_kernel_issues_add(&issues, "ipc.no-auth", RBUS_TS_SOCK,
                               "an unprivileged account connected");

    TEST_STEP("Find the owner of rtrouted");
    CHECK_RC(rpc_rbus_proc_owners(ctx.iut, &no_proc, &procs, &n));
    if (no_proc)
        TEST_SKIP("the agent has no /proc");
    for (i = 0; i < n; i++)
    {
        if (strcmp(procs[i].name, "rtrouted") != 0)
            continue;
        seen = true;
        if (procs[i].euid == 0)
            tapi_kernel_issues_add(&issues, "proc.root", "rtrouted",
                                   "pid %d euid 0", procs[i].pid);
    }
    if (!seen)
        TEST_FAIL("rtrouted is not in /proc of the IUT agent");

    tapi_kernel_issues_log(&issues);
    if (tapi_kernel_issues_verdict(&issues, &verdict))
        TEST_VERDICT("%s", verdict.ptr);
    TEST_SUCCESS;

cleanup:
    rpc_rbus_rt_close(ctx.user, fd);
    free(procs);
    te_string_free(&verdict);
    tapi_kernel_issues_free(&issues);
    rbus_ts_ctx_fini(&ctx);
    TEST_END;
}

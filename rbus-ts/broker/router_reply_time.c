/* Copyright (C) 2026 Interpretica Unipessoal Lda
 * SPDX-License-Identifier: Apache-2.0 */
/** @file
 * @brief rtrouted: the dispatch time in a reply of the router itself
 *
 * Builds with MSG_ROUNDTRIP_TIME (every BUILD_FOR_DESKTOP build) carry the
 * times T1..T5 in each header. rtrouted writes T3, the time it dispatched a
 * request, before it calls a handler, and copies the times of the request
 * into the reply. The fix of the dispatch use after free calls the
 * router's own handler before the walk of the routes, and its first
 * version did not write T3 there.
 *
 * The test sends rtrouted the request that registers an inbox, as
 * rtConnection does, and checks the reply: it must come, and when the
 * header has the times, T3 must be set. A build without the times skips.
 *
 * Copyright (C) 2026 Interpretica Unipessoal Lda
 */
#define TE_TEST_NAME "broker/router_reply_time"

#include "te_config.h"
#include <string.h>
#include "tapi_test.h"
#include "rbus_ts.h"

int
main(int argc, char **argv)
{
    const char     *build;
    rbus_ts_ctx     ctx = { .factory = NULL };
    rbus_ts_client  cl = { .fd = -1 };
    rbus_ts_msg     reply = { .payload = TE_DBUF_INIT(0) };
    te_string       json = TE_STRING_INIT;

    TEST_START;
    TEST_GET_STRING_PARAM(build);

    TEST_STEP("Start rtrouted (%s) as root", build);
    CHECK_RC(rbus_ts_ctx_init(&ctx, build));
    CHECK_RC(rbus_ts_broker_start(&ctx));

    TEST_STEP("As a local user, ask %s to add the inbox route, with a "
              "reply", RBUS_TS_SUBSCRIBE);
    CHECK_RC(rbus_ts_client_connect(&cl, ctx.user, "times"));
    rbus_ts_sub_json(&json, 1, cl.inbox, 1);
    CHECK_RC(rbus_ts_client_send(&cl, RBUS_TS_SUBSCRIBE, cl.inbox,
                                 RBUS_TS_F_REQUEST, json.ptr, json.len + 1));
    CHECK_RC(rpc_rbus_rt_recv(ctx.user, cl.fd, 5000, cl.inbox, &reply));
    TEST_ARTIFACT("reply %s, times %s, T3 %llu",
                  reply.got ? "received" : "missing",
                  reply.has_times ? "present" : "absent",
                  (unsigned long long)reply.t3);
    if (!reply.got)
        TEST_VERDICT("rtrouted did not answer a request to its own topic");
    if (!reply.has_times)
        TEST_SKIP("the bus is built without MSG_ROUNDTRIP_TIME");
    if (reply.t3 == 0)
        TEST_VERDICT("rtrouted answered a request to its own topic with no "
                     "dispatch time");
    TEST_SUCCESS;

cleanup:
    te_string_free(&json);
    rbus_ts_msg_free(&reply);
    rbus_ts_client_close(&cl);
    rbus_ts_ctx_fini(&ctx);
    TEST_END;
}

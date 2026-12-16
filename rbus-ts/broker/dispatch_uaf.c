/* Copyright (C) 2026 Interpretica Unipessoal Lda
 * SPDX-License-Identifier: Apache-2.0 */
/** @file
 * @brief rtrouted: a client unsubscribes from the router's own topic
 *
 * rtRouter_DispatchMessageFromClient() walks the routes of a topic and
 * takes the next route before it calls the handler of the current one.
 * Nothing stops a client from subscribing to _RTROUTED.INBOX.SUBSCRIBE.
 * When that client then unsubscribes with a message to the same topic, the
 * router's handler frees the client's route, which the walk already holds
 * as the next one.
 *
 * With own_inbox the client first subscribes to its own inbox, as
 * rtConnection does. Without it, _RTROUTED.INBOX.SUBSCRIBE is the client's
 * first subscription: a router that accepts only one .INBOX. subscription
 * per client (open PR 542) still takes it as the client's inbox.
 *
 * The client is an ordinary local user (the USER agent). rtrouted runs as
 * root (the IUT agent), as rbus.service starts it.
 *
 * Copyright (C) 2026 Interpretica Unipessoal Lda
 */
#define TE_TEST_NAME "broker/dispatch_uaf"

#include "te_config.h"
#include <string.h>
#include "tapi_test.h"
#include "te_sleep.h"
#include "rbus_ts.h"

int
main(int argc, char **argv)
{
    const char    *build;
    const char    *topic;
    bool           own_inbox;
    rbus_ts_ctx    ctx = { .factory = NULL };
    rbus_ts_client cl = { .fd = -1 };
    rbus_ts_san    san = { .frames = TE_STRING_INIT };
    bool           alive;

    TEST_START;
    TEST_GET_STRING_PARAM(build);
    TEST_GET_STRING_PARAM(topic);
    TEST_GET_BOOL_PARAM(own_inbox);

    TEST_STEP("Start rtrouted (%s) as root", build);
    CHECK_RC(rbus_ts_ctx_init(&ctx, build));
    CHECK_RC(rbus_ts_broker_start(&ctx));

    TEST_STEP("As a local user, %s, subscribe to %s and unsubscribe "
              "with a message to the router's subscribe topic",
              own_inbox ? "with an inbox" : "with no inbox", topic);
    if (own_inbox)
        CHECK_RC(rbus_ts_client_open(&cl, ctx.user, "uaf"));
    else
        CHECK_RC(rbus_ts_client_connect(&cl, ctx.user, "uaf"));
    CHECK_RC(rbus_ts_client_subscribe(&cl, 1, topic, 7));
    te_motivated_msleep(300, "let the router add the route");
    CHECK_RC(rbus_ts_client_subscribe(&cl, 0, topic, 7));
    te_motivated_msleep(1000, "let the router handle the unsubscribe");

    TEST_STEP("Check that rtrouted still serves a new client");
    alive = rbus_ts_proc_alive(&ctx.broker) &&
            rbus_ts_broker_answers(ctx.user, 3000);
    rbus_ts_proc_san(&ctx.broker, alive ? 0 : 3000, &san);

    if (!alive)
    {
        if (san.reported)
            TEST_ARTIFACT("rtrouted: AddressSanitizer %s, frames:\n%s",
                          san.kind, te_string_value(&san.frames));
        if (san.reported &&
            !rbus_ts_san_has_frame(&san, "rtRouter_DispatchMessageFromClient"))
            TEST_VERDICT("trace.target-not-reached: "
                         "rtRouter_DispatchMessageFromClient");
        TEST_VERDICT("rtrouted died after a client unsubscribed from a "
                     "topic of the router (%s)",
                     san.reported ? san.kind : "no sanitizer report");
    }
    if (san.reported)
        TEST_VERDICT("rtrouted reported %s and kept running", san.kind);

    TEST_SUCCESS;

cleanup:
    rbus_ts_client_close(&cl);
    rbus_ts_san_free(&san);
    rbus_ts_ctx_fini(&ctx);
    TEST_END;
}

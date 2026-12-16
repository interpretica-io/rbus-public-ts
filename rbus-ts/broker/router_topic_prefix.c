/* Copyright (C) 2026 Interpretica Unipessoal Lda
 * SPDX-License-Identifier: Apache-2.0 */
/** @file
 * @brief rtrouted: a topic that ends with a dot reaches the routes below it
 *
 * The routing tree returns, for a topic that ends with a dot, the routes
 * below it. The router's own route is in the tree under topics such as
 * _RTROUTED.INBOX.SUBSCRIBE, so a message to "_RTROUTED.INBOX." finds both
 * the router's route and the inbox of a client below that name. The fix of
 * the dispatch use after free (rdkcentral/rbus#550) sends a message to the
 * router alone when its route is found. Its second version did that only
 * for the router's own topics, so that the client still gets the message.
 *
 * A client subscribes to <prefix>CLIENT, and another client sends a message
 * to <prefix>. With prefix=router the prefix is "_RTROUTED.INBOX.". With
 * prefix=plain it is a topic of no router route: the control.
 *
 * Copyright (C) 2026 Interpretica Unipessoal Lda
 */
#define TE_TEST_NAME "broker/router_topic_prefix"

#include "te_config.h"
#include <string.h>
#include "tapi_test.h"
#include "te_sleep.h"
#include "rbus_ts.h"

int
main(int argc, char **argv)
{
    const char     *build;
    const char     *prefix;
    const char     *topic;
    rbus_ts_ctx     ctx = { .factory = NULL };
    rbus_ts_client  reader = { .fd = -1 };
    rbus_ts_client  sender = { .fd = -1 };
    rbus_ts_msg     msg = { .payload = TE_DBUF_INIT(0) };
    rbus_ts_san     san = { .frames = TE_STRING_INIT };
    char            sub[128];
    static const char data[] = "rbus-ts prefix";

    TEST_START;
    TEST_GET_STRING_PARAM(build);
    TEST_GET_STRING_PARAM(prefix);
    topic = strcmp(prefix, "router") == 0 ? "_RTROUTED.INBOX." :
                                            "rbus-ts.Prefix.";
    te_snprintf(sub, sizeof(sub), "%sCLIENT", topic);

    TEST_STEP("Start rtrouted (%s) as root", build);
    CHECK_RC(rbus_ts_ctx_init(&ctx, build));
    CHECK_RC(rbus_ts_broker_start(&ctx));

    TEST_STEP("A local user subscribes to %s", sub);
    CHECK_RC(rbus_ts_client_open(&reader, ctx.user, "prefix"));
    CHECK_RC(rbus_ts_client_subscribe(&reader, 1, sub, 5));
    te_motivated_msleep(300, "let the router add the route");

    TEST_STEP("Another client sends a message to %s", topic);
    CHECK_RC(rbus_ts_client_open(&sender, ctx.user, "sender"));
    CHECK_RC(rbus_ts_client_send(&sender, topic, NULL, 0, data,
                                 sizeof(data)));
    CHECK_RC(rpc_rbus_rt_recv(ctx.user, reader.fd, 3000, topic, &msg));
    TEST_ARTIFACT("message to %s with a subscription to %s: %s", topic, sub,
                  msg.got ? "delivered" : "not delivered");

    rbus_ts_proc_san(&ctx.broker, 0, &san);
    if (san.reported)
        TEST_VERDICT("rtrouted reported %s", san.kind);
    if (!rbus_ts_proc_alive(&ctx.broker) ||
        !rbus_ts_broker_answers(ctx.user, 3000))
        TEST_VERDICT("rtrouted stopped serving after a message to a topic "
                     "prefix");
    if (!msg.got)
        TEST_VERDICT("rtrouted did not deliver a message to a topic prefix "
                     "to the client below it");
    TEST_SUCCESS;

cleanup:
    rbus_ts_msg_free(&msg);
    rbus_ts_san_free(&san);
    rbus_ts_client_close(&reader);
    rbus_ts_client_close(&sender);
    rbus_ts_ctx_fini(&ctx);
    TEST_END;
}

/* Copyright (C) 2026 Interpretica Unipessoal Lda
 * SPDX-License-Identifier: Apache-2.0 */
/** @file
 * @brief Control: rtrouted routes a frame between two clients
 *
 * Two local clients register their inboxes; one sends a frame to the
 * other's inbox. The router must deliver it unchanged, once, and must not
 * deliver it to the sender. A repeated subscribe of the same route must
 * not make the router deliver the frame twice.
 *
 * Copyright (C) 2026 Interpretica Unipessoal Lda
 */
#define TE_TEST_NAME "bus/inbox_route"

#include "te_config.h"
#include <string.h>
#include "tapi_test.h"
#include "te_sleep.h"
#include "rbus_ts.h"

int
main(int argc, char **argv)
{
    const char    *build;
    int            subscribes;
    rbus_ts_ctx    ctx = { .factory = NULL };
    rbus_ts_client a = { .fd = -1 };
    rbus_ts_client b = { .fd = -1 };
    rbus_ts_msg    msg = { .payload = TE_DBUF_INIT(0) };
    static const char data[] = "rbus-ts route check";
    int            i;

    TEST_START;
    TEST_GET_STRING_PARAM(build);
    TEST_GET_INT_PARAM(subscribes);

    TEST_STEP("Start rtrouted (%s) as root", build);
    CHECK_RC(rbus_ts_ctx_init(&ctx, build));
    CHECK_RC(rbus_ts_broker_start(&ctx));

    TEST_STEP("Open two clients as a local user; B subscribes %d more "
              "times to its inbox", subscribes);
    CHECK_RC(rbus_ts_client_open(&a, ctx.user, "a"));
    CHECK_RC(rbus_ts_client_open(&b, ctx.user, "b"));
    for (i = 0; i < subscribes; i++)
        CHECK_RC(rbus_ts_client_subscribe(&b, 1, b.inbox, 1));
    te_motivated_msleep(300, "let the router handle the subscribes");

    TEST_STEP("A sends a frame to B's inbox");
    CHECK_RC(rbus_ts_client_send(&a, b.inbox, a.inbox, 0, data,
                                 sizeof(data)));
    CHECK_RC(rpc_rbus_rt_recv(ctx.user, b.fd, 3000, b.inbox, &msg));
    if (!msg.got)
        TEST_VERDICT("the router did not deliver a frame to an inbox");
    if (msg.payload.len != sizeof(data) ||
        memcmp(msg.payload.ptr, data, sizeof(data)) != 0 ||
        strcmp(msg.reply, a.inbox) != 0)
        TEST_VERDICT("the router changed a frame it delivered");

    TEST_STEP("Check that B got it once and A did not get it");
    CHECK_RC(rpc_rbus_rt_recv(ctx.user, b.fd, 500, NULL, &msg));
    if (msg.got)
        TEST_VERDICT("the router delivered one frame twice");
    CHECK_RC(rpc_rbus_rt_recv(ctx.user, a.fd, 500, NULL, &msg));
    if (msg.got)
        TEST_VERDICT("the router sent a frame back to its sender");
    TEST_SUCCESS;

cleanup:
    rbus_ts_msg_free(&msg);
    rbus_ts_client_close(&a);
    rbus_ts_client_close(&b);
    rbus_ts_ctx_fini(&ctx);
    TEST_END;
}

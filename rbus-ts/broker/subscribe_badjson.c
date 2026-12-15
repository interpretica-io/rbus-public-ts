/* Copyright (C) 2026 Interpretica Unipessoal Lda
 * SPDX-License-Identifier: Apache-2.0 */
/** @file
 * @brief rtrouted: a subscribe message that is not JSON
 *
 * rtRouted_OnMessageSubscribe() releases the parsed message also when
 * rtMessage_FromBytes() failed and left it NULL. Open pull request #542
 * of rdkcentral/rbus fixes it upstream: this test is the regression guard.
 *
 * Copyright (C) 2026 Interpretica Unipessoal Lda
 */
#define TE_TEST_NAME "broker/subscribe_badjson"

#include "te_config.h"
#include <string.h>
#include "tapi_test.h"
#include "te_sleep.h"
#include "rbus_ts.h"

int
main(int argc, char **argv)
{
    const char    *build;
    const char    *payload;
    const char    *body;
    rbus_ts_ctx    ctx = { .factory = NULL };
    rbus_ts_client cl = { .fd = -1 };
    rbus_ts_san    san = { .frames = TE_STRING_INIT };
    bool           alive;

    TEST_START;
    TEST_GET_STRING_PARAM(build);
    TEST_GET_STRING_PARAM(payload);

    if (strcmp(payload, "not_json") == 0)
        body = "x";
    else if (strcmp(payload, "truncated") == 0)
        body = "{\"add\":1,\"topic\":";
    else if (strcmp(payload, "missing_topic") == 0)
        body = "{\"add\":1,\"route_id\":3}";
    else if (strcmp(payload, "valid") == 0)
        body = "{\"add\":1,\"topic\":\"rbus-ts.valid\",\"route_id\":3}";
    else
        TEST_FAIL("unknown payload '%s'", payload);

    TEST_STEP("Start rtrouted (%s) as root", build);
    CHECK_RC(rbus_ts_ctx_init(&ctx, build));
    CHECK_RC(rbus_ts_broker_start(&ctx));

    TEST_STEP("As a local user, send the %s subscribe payload", payload);
    CHECK_RC(rbus_ts_client_open(&cl, ctx.user, "json"));
    CHECK_RC(rbus_ts_client_send(&cl, RBUS_TS_SUBSCRIBE, NULL, 0, body,
                                 strlen(body) + 1));
    te_motivated_msleep(1000, "let the router handle the message");

    TEST_STEP("Check that rtrouted still serves a new client");
    alive = rbus_ts_proc_alive(&ctx.broker) &&
            rbus_ts_broker_answers(ctx.user, 3000);
    rbus_ts_proc_san(&ctx.broker, alive ? 0 : 3000, &san);
    if (!alive)
    {
        if (san.reported)
            TEST_ARTIFACT("rtrouted: AddressSanitizer %s, frames:\n%s",
                          san.kind, te_string_value(&san.frames));
        if (san.reported && !rbus_ts_san_has_frame(&san, "rtMessage_Release"))
            TEST_VERDICT("trace.target-not-reached: rtMessage_Release");
        TEST_VERDICT("rtrouted died on a subscribe payload that is not "
                     "valid JSON");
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

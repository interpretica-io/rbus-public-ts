/* Copyright (C) 2026 Interpretica Unipessoal Lda
 * SPDX-License-Identifier: Apache-2.0 */
/** @file
 * @brief Control: the suite's frames reach the provider and get answers
 *
 * The security tests build rtMessage frames and rbusMessage bodies on the
 * engine. This control sends a well-formed get with those builders and
 * checks the provider answers it with status 0, the same as librbus gets
 * through rbus_get(). If the builders were wrong, the "no reply" verdicts
 * of the provider group would mean nothing.
 *
 * Copyright (C) 2026 Interpretica Unipessoal Lda
 */
#define TE_TEST_NAME "bus/wire_get"

#include "te_config.h"
#include <string.h>
#include "tapi_test.h"
#include "rbus_ts.h"

int
main(int argc, char **argv)
{
    const char     *build;
    const char     *param;
    rbus_ts_ctx     ctx = { .factory = NULL };
    rbus_ts_client  cl = { .fd = -1 };
    rbus_ts_msg     reply = { .payload = TE_DBUF_INIT(0) };
    rbus_ts_get_res get;
    te_dbuf         body = TE_DBUF_INIT(0);
    int64_t         status = -1;

    TEST_START;
    TEST_GET_STRING_PARAM(build);
    TEST_GET_STRING_PARAM(param);

    TEST_STEP("Start rtrouted and rbusTestProvider (%s) as root", build);
    CHECK_RC(rbus_ts_ctx_init(&ctx, build));
    CHECK_RC(rbus_ts_broker_start(&ctx));
    CHECK_RC(rbus_ts_provider_start(&ctx, "rbusTestProvider",
                                    RBUS_TS_PARAM_BOOL));

    TEST_STEP("Get %s through librbus", param);
    CHECK_RC(rpc_rbus_client_get(ctx.iut, ctx.client_lib, param, 5000, &get));
    if (get.open_rc != 0 || get.get_rc != 0)
        TEST_VERDICT("librbus could not get a parameter of the provider");
    RING("librbus: %s = %s", param, get.value);

    TEST_STEP("Get %s with a frame built by the suite, as a local user",
              param);
    rbus_ts_body_get(&body, param);
    CHECK_RC(rbus_ts_client_open(&cl, ctx.user, "wire"));
    CHECK_RC(rbus_ts_client_request(&cl, param, &body, 5000, &reply));
    if (!reply.got)
        TEST_VERDICT("the provider did not answer a get built by the suite");
    if ((reply.flags & RBUS_TS_F_RESPONSE) == 0)
        TEST_VERDICT("the answer to a get is not marked as a response");
    if (rbus_ts_mp_first_int(reply.payload.ptr, reply.payload.len,
                             &status) != 0)
        TEST_VERDICT("the answer to a get is not an rbusMessage");
    if (status != 0)
        TEST_VERDICT("the provider rejected a get built by the suite");
    TEST_SUCCESS;

cleanup:
    te_dbuf_free(&body);
    rbus_ts_msg_free(&reply);
    rbus_ts_client_close(&cl);
    rbus_ts_ctx_fini(&ctx);
    TEST_END;
}

/* Copyright (C) 2026 Interpretica Unipessoal Lda
 * SPDX-License-Identifier: Apache-2.0 */
/** @file
 * @brief rbus provider: partial path get with a literal {i}
 *
 * A partial path get makes the provider convert the registered names of
 * the table's children with _convert_reg_name_to_instance_name(). When the
 * query differs from the registration name at a character that is not part
 * of a {i}, the loop of that function makes no progress.
 *
 * Copyright (C) 2026 Interpretica Unipessoal Lda
 */
#define TE_TEST_NAME "provider/partial_path_loop"

#include "te_config.h"
#include <string.h>
#include "tapi_test.h"
#include "rbus_ts.h"

int
main(int argc, char **argv)
{
    const char     *build;
    const char     *query;
    rbus_ts_ctx     ctx = { .factory = NULL };
    rbus_ts_client  cl = { .fd = -1 };
    rbus_ts_msg     reply = { .payload = TE_DBUF_INIT(0) };
    rbus_ts_get_res get;
    te_dbuf         body = TE_DBUF_INIT(0);
    int64_t         status = -1;

    TEST_START;
    TEST_GET_STRING_PARAM(build);
    TEST_GET_STRING_PARAM(query);

    TEST_STEP("Start rtrouted and rbusTestProvider (%s) as root", build);
    CHECK_RC(rbus_ts_ctx_init(&ctx, build));
    CHECK_RC(rbus_ts_broker_start(&ctx));
    CHECK_RC(rbus_ts_provider_start(&ctx, "rbusTestProvider",
                                    RBUS_TS_PARAM_BOOL));

    TEST_STEP("As a local user, get '%s'", query);
    rbus_ts_body_get(&body, query);
    CHECK_RC(rbus_ts_client_open(&cl, ctx.user, "partial"));
    CHECK_RC(rbus_ts_client_request(&cl, RBUS_TS_PARAM_BOOL, &body, 5000,
                                    &reply));
    if (reply.got)
    {
        if (rbus_ts_mp_first_int(reply.payload.ptr, reply.payload.len,
                                 &status) != 0)
            TEST_VERDICT("the reply to a partial path get is not an "
                         "rbusMessage");
        RING("the provider answered with status %lld", (long long)status);
    }

    TEST_STEP("Check that the provider still answers a get");
    CHECK_RC(rpc_rbus_client_get(ctx.iut, ctx.client_lib, RBUS_TS_PARAM_BOOL,
                                 5000, &get));
    if (!reply.got && get.get_rc != 0)
        TEST_VERDICT("the provider stopped answering after a partial path "
                     "get with a literal {i}");
    if (!reply.got)
        TEST_VERDICT("the provider did not answer a partial path get");
    if (get.get_rc != 0)
        TEST_VERDICT("the provider answered, then stopped answering gets");
    TEST_SUCCESS;

cleanup:
    te_dbuf_free(&body);
    rbus_ts_msg_free(&reply);
    rbus_ts_client_close(&cl);
    rbus_ts_ctx_fini(&ctx);
    TEST_END;
}

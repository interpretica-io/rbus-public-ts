/* Copyright (C) 2026 Interpretica Unipessoal Lda
 * SPDX-License-Identifier: Apache-2.0 */
/** @file
 * @brief rbus provider: subscription filter with a value of any type
 *
 * A subscriber can attach a filter (a relation with a value) to a
 * subscription. The provider keeps the filter and writes it to its
 * subscription cache, and the cache encoder handles values of simple types
 * only. The test subscribes with a filter whose value has the type under
 * test and checks that the provider answers and keeps running: a filter it
 * cannot store must be rejected, not stop the provider.
 *
 * Copyright (C) 2026 Interpretica Unipessoal Lda
 */
#define TE_TEST_NAME "provider/filter_value_type"

#include "te_config.h"
#include <string.h>
#include "tapi_test.h"
#include "tapi_rpc_unistd.h"
#include "rbus_ts.h"

/** Value types the cache encoder of the provider can store. */
static bool
storable(const char *vtype)
{
    return strcmp(vtype, "int32") == 0 || strcmp(vtype, "string") == 0 ||
           strcmp(vtype, "bytes") == 0;
}

int
main(int argc, char **argv)
{
    const char     *build;
    const char     *vtype;
    rbus_ts_ctx     ctx = { .factory = NULL };
    rbus_ts_client  cl = { .fd = -1 };
    rbus_ts_san     san = { .frames = TE_STRING_INIT };
    rbus_ts_msg     reply = { .payload = TE_DBUF_INIT(0) };
    rbus_ts_get_res get;
    te_dbuf         body = TE_DBUF_INIT(0);
    te_dbuf         sub = TE_DBUF_INIT(0);
    int64_t         status = -1;
    bool            alive;

    TEST_START;
    TEST_GET_STRING_PARAM(build);
    TEST_GET_STRING_PARAM(vtype);

    TEST_STEP("Start rtrouted and rbusTestProvider (%s) as root", build);
    CHECK_RC(rbus_ts_ctx_init(&ctx, build));
    /* a cache another user left makes the provider skip writing it */
    RPC_AWAIT_ERROR(ctx.iut);
    rpc_unlink(ctx.iut, "/tmp/rbus_subs_TestProvider");
    CHECK_RC(rbus_ts_broker_start(&ctx));
    CHECK_RC(rbus_ts_provider_start(&ctx, "rbusTestProvider",
                                    RBUS_TS_PARAM_BOOL));

    TEST_STEP("As a local user, subscribe to %s with a filter whose value "
              "is %s", RBUS_TS_PARAM_INT32, vtype);
    rbus_ts_mp_i32(&sub, 1);            /* component id */
    rbus_ts_mp_i32(&sub, 0);            /* interval */
    rbus_ts_mp_i32(&sub, 0);            /* duration */
    rbus_ts_mp_i32(&sub, 1);            /* has filter */
    rbus_ts_mp_i32(&sub, 0);            /* relation */
    rbus_ts_mp_i32(&sub, 4);            /* equal */
    rbus_ts_mp_str(&sub, "filter");
    CHECK_RC(rbus_ts_value(&sub, vtype, 1));
    rbus_ts_mp_str(&body, RBUS_TS_PARAM_INT32);
    CHECK_RC(rbus_ts_client_open(&cl, ctx.user, "filter"));
    rbus_ts_mp_str(&body, cl.inbox);    /* where the events go */
    rbus_ts_mp_i32(&body, 1);           /* has payload */
    rbus_ts_mp_bin(&body, sub.ptr, sub.len);
    rbus_ts_mp_finish(&body, "METHOD_SUBSCRIBE");
    CHECK_RC(rbus_ts_client_request(&cl, RBUS_TS_PARAM_INT32, &body, 5000,
                                    &reply));
    if (reply.got && (reply.flags & RBUS_TS_F_UNDELIVERABLE) == 0 &&
        rbus_ts_mp_first_int(reply.payload.ptr, reply.payload.len,
                             &status) == 0)
        RING("subscribe status %lld", (long long)status);
    te_motivated_msleep(500, "let the provider write its cache");

    TEST_STEP("Check that the provider still answers a get");
    CHECK_RC(rpc_rbus_client_get(ctx.iut, ctx.client_lib, RBUS_TS_PARAM_BOOL,
                                 5000, &get));
    alive = rbus_ts_proc_alive(&ctx.provider) && get.get_rc == 0;
    rbus_ts_proc_san(&ctx.provider, alive ? 0 : 5000, &san);
    TEST_ARTIFACT("value type %s: status %lld, provider %s%s%s", vtype,
                  (long long)status, alive ? "alive" : "dead",
                  san.assert_func[0] != '\0' ? ", assertion failed in " : "",
                  san.assert_func);
    if (!alive)
    {
        if (strcmp(san.assert_func, "rbusValue_Encode") != 0 &&
            !rbus_ts_san_has_frame(&san, "rbusValue_Encode"))
            TEST_VERDICT("trace.target-not-reached: rbusValue_Encode");
        TEST_VERDICT("the provider died storing a subscription filter "
                     "whose value it cannot encode");
    }
    if (san.reported)
        TEST_VERDICT("the provider reported %s", san.kind);
    if (status < 0)
        TEST_VERDICT("the provider did not answer the subscribe request");
    if (storable(vtype) && status != RBUS_TS_E_SUCCESS)
        TEST_VERDICT("the provider rejected a filter with a value of a "
                     "simple type");
    if (!storable(vtype) && status == RBUS_TS_E_SUCCESS)
        TEST_VERDICT("the provider accepted a filter whose value it cannot "
                     "store");
    TEST_SUCCESS;

cleanup:
    te_dbuf_free(&sub);
    te_dbuf_free(&body);
    rbus_ts_msg_free(&reply);
    rbus_ts_client_close(&cl);
    rbus_ts_san_free(&san);
    rbus_ts_ctx_fini(&ctx);
    TEST_END;
}

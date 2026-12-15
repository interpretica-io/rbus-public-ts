/* Copyright (C) 2026 Interpretica Unipessoal Lda
 * SPDX-License-Identifier: Apache-2.0 */
/** @file
 * @brief rbus provider: two byte filters of different lengths
 *
 * A provider finds a duplicate subscription by comparing the filter of a
 * new subscription with the filters it holds. The test subscribes twice to
 * the same event with filters whose values are byte arrays of the given
 * lengths, all bytes 'A'. Equal filters must give "already subscribed",
 * different ones a second subscription, and the comparison must stay
 * inside both values.
 *
 * Copyright (C) 2026 Interpretica Unipessoal Lda
 */
#define TE_TEST_NAME "provider/filter_bytes_compare"

#include "te_config.h"
#include <string.h>
#include "tapi_test.h"
#include "tapi_rpc_unistd.h"
#include "rbus_ts.h"

/** rbusError_t: RBUS_ERROR_SUBSCRIPTION_ALREADY_EXIST */
#define E_ALREADY_EXIST 24

static te_errno
subscribe(rbus_ts_client *cl, int len, int64_t *status)
{
    rbus_ts_msg reply = { .payload = TE_DBUF_INIT(0) };
    te_dbuf     body = TE_DBUF_INIT(0);
    te_dbuf     sub = TE_DBUF_INIT(0);
    te_errno    rc;

    *status = -1;
    rbus_ts_mp_i32(&sub, 1);            /* component id */
    rbus_ts_mp_i32(&sub, 0);            /* interval */
    rbus_ts_mp_i32(&sub, 0);            /* duration */
    rbus_ts_mp_i32(&sub, 1);            /* has filter */
    rbus_ts_mp_i32(&sub, 0);            /* relation */
    rbus_ts_mp_i32(&sub, 4);            /* equal */
    rbus_ts_mp_str(&sub, "filter");
    rc = rbus_ts_value(&sub, "bytes", len);
    if (rc == 0)
    {
        rbus_ts_mp_str(&body, RBUS_TS_PARAM_INT32);
        rbus_ts_mp_str(&body, cl->inbox);   /* where the events go */
        rbus_ts_mp_i32(&body, 1);
        rbus_ts_mp_bin(&body, sub.ptr, sub.len);
        rbus_ts_mp_finish(&body, "METHOD_SUBSCRIBE");
        rc = rbus_ts_client_request(cl, RBUS_TS_PARAM_INT32, &body, 5000,
                                    &reply);
    }
    if (rc == 0 && reply.got && (reply.flags & RBUS_TS_F_UNDELIVERABLE) == 0)
        (void)rbus_ts_mp_first_int(reply.payload.ptr, reply.payload.len,
                                   status);
    RING("subscribe with a %d-byte filter: status %lld", len,
         (long long)*status);
    rbus_ts_msg_free(&reply);
    te_dbuf_free(&body);
    te_dbuf_free(&sub);
    return rc;
}

int
main(int argc, char **argv)
{
    const char     *build;
    int             first_len;
    int             second_len;
    rbus_ts_ctx     ctx = { .factory = NULL };
    rbus_ts_client  cl = { .fd = -1 };
    rbus_ts_san     san = { .frames = TE_STRING_INIT };
    rbus_ts_get_res get;
    int64_t         first = -1;
    int64_t         second = -1;
    bool            alive;

    TEST_START;
    TEST_GET_STRING_PARAM(build);
    TEST_GET_INT_PARAM(first_len);
    TEST_GET_INT_PARAM(second_len);

    TEST_STEP("Start rtrouted and rbusTestProvider (%s) as root", build);
    CHECK_RC(rbus_ts_ctx_init(&ctx, build));
    /* a cache another user left makes the provider skip writing it */
    RPC_AWAIT_ERROR(ctx.iut);
    rpc_unlink(ctx.iut, "/tmp/rbus_subs_TestProvider");
    CHECK_RC(rbus_ts_broker_start(&ctx));
    CHECK_RC(rbus_ts_provider_start(&ctx, "rbusTestProvider",
                                    RBUS_TS_PARAM_BOOL));

    TEST_STEP("As a local user, subscribe to %s with a %d-byte filter, "
              "then with a %d-byte one", RBUS_TS_PARAM_INT32, first_len,
              second_len);
    CHECK_RC(rbus_ts_client_open(&cl, ctx.user, "bytes"));
    CHECK_RC(subscribe(&cl, first_len, &first));
    CHECK_RC(subscribe(&cl, second_len, &second));

    TEST_STEP("Check that the provider still answers a get");
    CHECK_RC(rpc_rbus_client_get(ctx.iut, ctx.client_lib, RBUS_TS_PARAM_BOOL,
                                 5000, &get));
    alive = rbus_ts_proc_alive(&ctx.provider) && get.get_rc == 0;
    rbus_ts_proc_san(&ctx.provider, alive ? 0 : 5000, &san);
    TEST_ARTIFACT("filters of %d and %d bytes: status %lld and %lld, "
                  "provider %s, sanitizer %s", first_len, second_len,
                  (long long)first, (long long)second,
                  alive ? "alive" : "dead",
                  san.reported ? san.kind : "silent");
    if (san.reported)
    {
        TEST_ARTIFACT("rbusTestProvider: AddressSanitizer %s, frames:\n%s",
                      san.kind, te_string_value(&san.frames));
        if (!rbus_ts_san_has_frame(&san, "rbusValue_Compare"))
            TEST_VERDICT("trace.target-not-reached: rbusValue_Compare");
        TEST_VERDICT("the provider read past a byte filter comparing it "
                     "with a longer one (%s)", san.kind);
    }
    if (!alive)
        TEST_VERDICT("the provider died comparing two byte filters");
    if (first != RBUS_TS_E_SUCCESS)
        TEST_VERDICT("the provider rejected a subscription with a byte "
                     "filter");
    if (first_len == second_len && second != E_ALREADY_EXIST)
        TEST_VERDICT("the provider did not see that two byte filters are "
                     "equal");
    if (first_len != second_len && second != RBUS_TS_E_SUCCESS)
        TEST_VERDICT("the provider took two different byte filters for "
                     "the same one");
    TEST_SUCCESS;

cleanup:
    rbus_ts_client_close(&cl);
    rbus_ts_san_free(&san);
    rbus_ts_ctx_fini(&ctx);
    TEST_END;
}

/* Copyright (C) 2026 Interpretica Unipessoal Lda
 * SPDX-License-Identifier: Apache-2.0 */
/** @file
 * @brief rbus provider: release of an object with many sibling children
 *
 * A set request carries its values in the body; a value of type OBJECT is
 * decoded into an rbusObject tree. rbusObject_Destroy() releases the next
 * sibling through rbusObject_SetNext(), which recurses once per sibling.
 * The request names an element the provider does not have, so the provider
 * releases the decoded value right after it answers.
 *
 * Copyright (C) 2026 Interpretica Unipessoal Lda
 */
#define TE_TEST_NAME "provider/sibling_release"

#include "te_config.h"
#include <string.h>
#include "tapi_test.h"
#include "te_sleep.h"
#include "rbus_ts.h"

/* An object value with @p n children that have no name, properties or
 * children: name "", type 0, numProps 0, numChild n, then the children. */
static void
object_value(te_dbuf *b, int n)
{
    static const uint8_t zero2[] = { 0, 0 };
    static const uint8_t zero3[] = { 0, 0, 0 };
    int                  i;

    rbus_ts_mp_str(b, "");
    te_dbuf_append(b, zero2, sizeof(zero2));
    rbus_ts_mp_i32(b, n);
    for (i = 0; i < n; i++)
    {
        rbus_ts_mp_str(b, "");
        te_dbuf_append(b, zero3, sizeof(zero3));
    }
}

int
main(int argc, char **argv)
{
    const char     *build;
    int             children;
    rbus_ts_ctx     ctx = { .factory = NULL };
    rbus_ts_client  cl = { .fd = -1 };
    rbus_ts_san     san = { .frames = TE_STRING_INIT };
    rbus_ts_msg     reply = { .payload = TE_DBUF_INIT(0) };
    rbus_ts_get_res get;
    te_dbuf         body = TE_DBUF_INIT(0);
    bool            alive;

    TEST_START;
    TEST_GET_STRING_PARAM(build);
    TEST_GET_INT_PARAM(children);

    TEST_STEP("Start rtrouted and rbusTestProvider (%s) as root", build);
    CHECK_RC(rbus_ts_ctx_init(&ctx, build));
    CHECK_RC(rbus_ts_broker_start(&ctx));
    CHECK_RC(rbus_ts_provider_start(&ctx, "rbusTestProvider",
                                    RBUS_TS_PARAM_BOOL));

    TEST_STEP("As a local user, set %s with an object of %d children",
              RBUS_TS_PARAM_BOOL "X", children);
    rbus_ts_mp_i32(&body, 0);                   /* session id */
    rbus_ts_mp_str(&body, "rbus-ts");           /* component */
    rbus_ts_mp_i32(&body, 0);                   /* rollback */
    rbus_ts_mp_i32(&body, 1);                   /* number of values */
    rbus_ts_mp_str(&body, RBUS_TS_PARAM_BOOL "X");
    rbus_ts_mp_i32(&body, RBUS_TS_T_OBJECT);
    object_value(&body, children);
    rbus_ts_mp_str(&body, "TRUE");              /* commit */
    rbus_ts_mp_finish(&body, "METHOD_SETPARAMETERVALUES");
    RING("the set request has %zu bytes", body.len);

    CHECK_RC(rbus_ts_client_open(&cl, ctx.user, "sibling"));
    CHECK_RC(rbus_ts_client_request(&cl, RBUS_TS_PARAM_BOOL, &body, 10000,
                                    &reply));
    te_motivated_msleep(1000, "let the provider release the value");

    TEST_STEP("Check that the provider still answers a get");
    CHECK_RC(rpc_rbus_client_get(ctx.iut, ctx.client_lib, RBUS_TS_PARAM_BOOL,
                                 5000, &get));
    alive = rbus_ts_proc_alive(&ctx.provider) && get.get_rc == 0;
    rbus_ts_proc_san(&ctx.provider, alive ? 0 : 5000, &san);
    if (!alive)
    {
        if (san.reported)
            TEST_ARTIFACT("rbusTestProvider: AddressSanitizer %s, "
                          "frames:\n%s", san.kind,
                          te_string_value(&san.frames));
        if (san.reported && !rbus_ts_san_has_frame(&san, "rbusObject_Release"))
            TEST_VERDICT("trace.target-not-reached: rbusObject_Release");
        TEST_VERDICT("the provider died releasing an object value with "
                     "many sibling children (%s)",
                     san.reported ? san.kind : "no sanitizer report");
    }
    if (san.reported)
        TEST_VERDICT("the provider reported %s", san.kind);
    if (!reply.got)
        TEST_VERDICT("the provider did not answer the set request");
    TEST_SUCCESS;

cleanup:
    te_dbuf_free(&body);
    rbus_ts_msg_free(&reply);
    rbus_ts_client_close(&cl);
    rbus_ts_san_free(&san);
    rbus_ts_ctx_fini(&ctx);
    TEST_END;
}

/* Copyright (C) 2026 Interpretica Unipessoal Lda
 * SPDX-License-Identifier: Apache-2.0 */
/** @file
 * @brief Deployment: typical use of the installed bus
 *
 * Start the broker and the sample provider of the install, get a value
 * with librbus, and check that neither process reported a sanitizer error.
 *
 * Copyright (C) 2026 Interpretica Unipessoal Lda
 */
#define TE_TEST_NAME "deployment/smoke"

#include "te_config.h"
#include <stdlib.h>
#include <string.h>
#include "tapi_test.h"
#include "rbus_ts.h"

int
main(int argc, char **argv)
{
    const char     *build;
    rbus_ts_ctx     ctx = { .factory = NULL };
    rbus_ts_get_res get;
    rbus_ts_san     san_b = { .frames = TE_STRING_INIT };
    rbus_ts_san     san_p = { .frames = TE_STRING_INIT };

    TEST_START;
    TEST_GET_STRING_PARAM(build);
    CHECK_RC(rbus_ts_ctx_init(&ctx, build));

    TEST_STEP("Start rtrouted and rbusSampleProvider (%s)", build);
    CHECK_RC(rbus_ts_broker_start(&ctx));
    CHECK_RC(rbus_ts_provider_start(&ctx, "rbusSampleProvider",
                                    RBUS_TS_SAMPLE_INT));

    TEST_STEP("Get %s with librbus", RBUS_TS_SAMPLE_INT);
    CHECK_RC(rpc_rbus_client_get(ctx.iut, ctx.client_lib, RBUS_TS_SAMPLE_INT,
                                 5000, &get));
    if (get.open_rc != 0 || get.get_rc != 0)
        TEST_VERDICT("librbus could not get a value of the sample provider");
    /* the sample provider adds 101 to the value on every get */
    if (atoi(get.value) <= 0 || atoi(get.value) % 101 != 0)
        TEST_VERDICT("the sample provider returned an unexpected value");

    TEST_STEP("Check that no process reported a sanitizer error");
    rbus_ts_proc_san(&ctx.broker, 0, &san_b);
    rbus_ts_proc_san(&ctx.provider, 0, &san_p);
    if (san_b.reported || san_p.reported)
        TEST_VERDICT("a process of the bus reported %s in normal use",
                     san_b.reported ? san_b.kind : san_p.kind);
    TEST_SUCCESS;

cleanup:
    rbus_ts_san_free(&san_b);
    rbus_ts_san_free(&san_p);
    rbus_ts_ctx_fini(&ctx);
    TEST_END;
}

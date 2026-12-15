/* Copyright (C) 2026 Interpretica Unipessoal Lda
 * SPDX-License-Identifier: Apache-2.0 */
/** @file
 * @brief Deployment: the systemd unit that starts the broker
 *
 * rbus ships conf/rbus.service, which starts rtrouted on RDK devices. The
 * test reads it on the IUT agent and audits it with rbus_ts_unit_audit().
 * Two fixtures run through the same audit first: a hardened unit must give
 * no finding and a bare one must give all of them, so a clean result on
 * the real unit is not an audit that sees nothing.
 *
 * Copyright (C) 2026 Interpretica Unipessoal Lda
 */
#define TE_TEST_NAME "deployment/unit_file"

#include "te_config.h"
#include <stdlib.h>
#include <string.h>
#include "tapi_test.h"
#include "tapi_file.h"
#include "rbus_ts.h"

static const char *good_unit =
    "[Unit]\nDescription=fixture\n[Service]\nUser=rbus\nRestart=always\n"
    "NoNewPrivileges=yes\nExecStart=/usr/bin/rtrouted\n";
static const char *bad_unit =
    "[Unit]\nDescription=fixture\n[Service]\nRestart=no\n"
    "ExecStart=/usr/bin/rtrouted\nExecStopPost=/bin/sh -c 'true'\n";

int
main(int argc, char **argv)
{
    const char        *build;
    rbus_ts_ctx        ctx = { .factory = NULL };
    tapi_kernel_issues issues;
    te_string          verdict = TE_STRING_INIT;
    char               path[512];
    char              *text = NULL;

    TEST_START;
    TEST_GET_STRING_PARAM(build);
    tapi_kernel_issues_init(&issues);
    CHECK_RC(rbus_ts_ctx_init(&ctx, build));

    TEST_STEP("Known-good and known-bad fixtures");
    CHECK_RC(rbus_ts_unit_audit(good_unit, "good", &issues));
    if (tapi_kernel_issues_count(&issues) != 0)
        TEST_FAIL("the unit audit flags a hardened unit");
    CHECK_RC(rbus_ts_unit_audit(bad_unit, "bad", &issues));
    if (tapi_kernel_issues_count(&issues) != 4)
        TEST_FAIL("the unit audit misses findings of a bare unit");
    tapi_kernel_issues_free(&issues);
    tapi_kernel_issues_init(&issues);

    TEST_STEP("Audit conf/rbus.service of the %s tree", build);
    TE_SPRINTF(path, "%s/conf/rbus.service", ctx.src);
    CHECK_RC(tapi_file_read_ta(ctx.iut_ta, path, &text));
    CHECK_RC(rbus_ts_unit_audit(text, "rbus.service", &issues));
    tapi_kernel_issues_log(&issues);
    if (tapi_kernel_issues_verdict(&issues, &verdict))
        TEST_VERDICT("%s", verdict.ptr);
    TEST_SUCCESS;

cleanup:
    free(text);
    te_string_free(&verdict);
    tapi_kernel_issues_free(&issues);
    rbus_ts_ctx_fini(&ctx);
    TEST_END;
}

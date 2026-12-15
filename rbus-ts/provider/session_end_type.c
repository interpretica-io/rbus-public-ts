/* Copyright (C) 2026 Interpretica Unipessoal Lda
 * SPDX-License-Identifier: Apache-2.0 */
/** @file
 * @brief rbus_session_mgr: end of session with a session id of any type
 *
 * rbus_session_mgr serves the session methods of the bus to any client.
 * The end_of_s method takes the session id as an in-param, and the caller
 * chooses its type. The test calls end_of_s with a session id of the type
 * under test and checks that the session manager answers and keeps
 * running.
 *
 * Copyright (C) 2026 Interpretica Unipessoal Lda
 */
#define TE_TEST_NAME "provider/session_end_type"

#include "te_config.h"
#include <string.h>
#include "tapi_test.h"
#include "rbus_ts.h"

#define SMGR            "rbus_session_mgr"
#define METHOD_CURRENT  "get_curr_s"
#define METHOD_END      "end_of_s"

int
main(int argc, char **argv)
{
    const char     *build;
    const char     *vtype;
    rbus_ts_ctx     ctx = { .factory = NULL };
    rbus_ts_client  cl = { .fd = -1 };
    rbus_ts_san     san = { .frames = TE_STRING_INIT };
    rbus_ts_msg     reply = { .payload = TE_DBUF_INIT(0) };
    rbus_ts_msg     probe = { .payload = TE_DBUF_INIT(0) };
    te_dbuf         value = TE_DBUF_INIT(0);
    te_dbuf         body = TE_DBUF_INIT(0);
    bool            answered;
    bool            alive;

    TEST_START;
    TEST_GET_STRING_PARAM(build);
    TEST_GET_STRING_PARAM(vtype);

    TEST_STEP("Start rtrouted and %s (%s) as root", SMGR, build);
    CHECK_RC(rbus_ts_ctx_init(&ctx, build));
    CHECK_RC(rbus_ts_broker_start(&ctx));
    CHECK_RC(rbus_ts_method_provider_start(&ctx, SMGR, METHOD_CURRENT));

    TEST_STEP("As a local user, call %s with a session id that is %s",
              METHOD_END, vtype);
    CHECK_RC(rbus_ts_value(&value, vtype, 7));
    rbus_ts_body_method(&body, METHOD_END, "sessionid", &value);
    CHECK_RC(rbus_ts_client_open(&cl, ctx.user, "smgr"));
    CHECK_RC(rbus_ts_client_request(&cl, METHOD_END, &body, 5000, &reply));
    answered = reply.got && (reply.flags & RBUS_TS_F_UNDELIVERABLE) == 0;

    TEST_STEP("Check that %s still answers %s", SMGR, METHOD_CURRENT);
    te_dbuf_reset(&body);
    rbus_ts_body_method(&body, METHOD_CURRENT, NULL, NULL);
    te_motivated_msleep(500, "let the session manager handle the call");
    CHECK_RC(rbus_ts_client_request(&cl, METHOD_CURRENT, &body, 5000,
                                    &probe));
    alive = rbus_ts_proc_alive(&ctx.provider) && probe.got &&
            (probe.flags & RBUS_TS_F_UNDELIVERABLE) == 0;
    rbus_ts_proc_san(&ctx.provider, alive ? 0 : 5000, &san);
    TEST_ARTIFACT("session id %s: answered %s, %s %s%s%s", vtype,
                  answered ? "yes" : "no", SMGR, alive ? "alive" : "dead",
                  san.assert_func[0] != '\0' ? ", assertion failed in " : "",
                  san.assert_func);
    if (!alive)
    {
        if (strcmp(san.assert_func, "rbusValue_GetInt32") != 0 &&
            !rbus_ts_san_has_frame(&san, "sessionManager_methodHandler"))
            TEST_VERDICT("trace.target-not-reached: "
                         "sessionManager_methodHandler");
        TEST_VERDICT("rbus_session_mgr died on an end of session whose "
                     "session id is not an int32");
    }
    if (san.reported)
        TEST_VERDICT("rbus_session_mgr reported %s", san.kind);
    if (!answered)
        TEST_VERDICT("rbus_session_mgr did not answer the end of session");
    TEST_SUCCESS;

cleanup:
    te_dbuf_free(&body);
    te_dbuf_free(&value);
    rbus_ts_msg_free(&probe);
    rbus_ts_msg_free(&reply);
    rbus_ts_client_close(&cl);
    rbus_ts_san_free(&san);
    rbus_ts_ctx_fini(&ctx);
    TEST_END;
}

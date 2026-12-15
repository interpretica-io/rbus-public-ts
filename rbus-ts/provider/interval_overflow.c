/* Copyright (C) 2026 Interpretica Unipessoal Lda
 * SPDX-License-Identifier: Apache-2.0 */
/** @file
 * @brief rbus provider: interval subscription with an interval at the limits
 *
 * The publishing thread of an interval subscription waits interval * 1000
 * milliseconds, computed in int. The interval comes from the subscribe
 * request. The test subscribes with an interval, counts the events that
 * arrive in a fixed window, and compares the count with what the interval
 * allows.
 *
 * Copyright (C) 2026 Interpretica Unipessoal Lda
 */
#define TE_TEST_NAME "provider/interval_overflow"

#include "te_config.h"
#include <string.h>
#include "tapi_test.h"
#include "rbus_ts.h"

#define WINDOW_MS 3000

int
main(int argc, char **argv)
{
    const char     *build;
    int             interval;
    rbus_ts_ctx     ctx = { .factory = NULL };
    rbus_ts_client  cl = { .fd = -1 };
    rbus_ts_msg     reply = { .payload = TE_DBUF_INIT(0) };
    te_dbuf         body = TE_DBUF_INIT(0);
    te_dbuf         sub = TE_DBUF_INIT(0);
    unsigned int    frames = 0;
    unsigned int    allowed;
    uint64_t        bytes = 0;
    bool            closed = false;
    int64_t         status = -1;

    TEST_START;
    TEST_GET_STRING_PARAM(build);
    TEST_GET_INT_PARAM(interval);

    TEST_STEP("Start rtrouted and rbusTestProvider (%s) as root", build);
    CHECK_RC(rbus_ts_ctx_init(&ctx, build));
    CHECK_RC(rbus_ts_broker_start(&ctx));
    CHECK_RC(rbus_ts_provider_start(&ctx, "rbusTestProvider",
                                    RBUS_TS_PARAM_BOOL));

    TEST_STEP("As a local user, subscribe to %s with interval %d",
              RBUS_TS_PARAM_INT32, interval);
    CHECK_RC(rbus_ts_client_open(&cl, ctx.user, "interval"));
    rbus_ts_mp_i32(&sub, 1);            /* component id */
    rbus_ts_mp_i32(&sub, interval);
    rbus_ts_mp_i32(&sub, 0);            /* duration */
    rbus_ts_mp_i32(&sub, 0);            /* no filter */
    rbus_ts_mp_str(&body, RBUS_TS_PARAM_INT32);
    rbus_ts_mp_str(&body, cl.inbox);    /* where the events go */
    rbus_ts_mp_i32(&body, 1);           /* has payload */
    rbus_ts_mp_bin(&body, sub.ptr, sub.len);
    rbus_ts_mp_finish(&body, "METHOD_SUBSCRIBE");
    CHECK_RC(rbus_ts_client_request(&cl, RBUS_TS_PARAM_INT32, &body, 5000,
                                    &reply));
    if (!reply.got)
        TEST_VERDICT("the provider did not answer the subscribe request");
    if (rbus_ts_mp_first_int(reply.payload.ptr, reply.payload.len,
                             &status) != 0)
        TEST_VERDICT("the reply to a subscribe is not an rbusMessage");
    RING("subscribe status %lld", (long long)status);

    TEST_STEP("Count the events in %d ms", WINDOW_MS);
    CHECK_RC(rpc_rbus_rt_drain(ctx.user, cl.fd, WINDOW_MS, &frames, &bytes,
                               &closed));
    rbus_ts_chart("rbus-interval", "events", "Events in 3 s", frames);
    TEST_ARTIFACT("interval=%d status=%lld events=%u bytes=%llu", interval,
                  (long long)status, frames, (unsigned long long)bytes);

    /* An interval of N seconds allows WINDOW/N events, and the first one
     * at once; a rejected subscription allows none. Twice that is slack. */
    if (interval > 0)
        allowed = 2 * (WINDOW_MS / 1000 / interval + 1);
    else
        allowed = 2;
    if (frames > allowed)
        TEST_VERDICT("an interval subscription published far faster than "
                     "its interval allows");
    if (status == 0 && interval < 0)
        TEST_VERDICT("the provider accepted a negative interval");
    if (status == 0 && interval > 0 && (unsigned int)interval > 4294967U)
        TEST_VERDICT("the provider accepted an interval whose wait overflows");
    TEST_SUCCESS;

cleanup:
    te_dbuf_free(&sub);
    te_dbuf_free(&body);
    rbus_ts_msg_free(&reply);
    rbus_ts_client_close(&cl);
    rbus_ts_ctx_fini(&ctx);
    TEST_END;
}

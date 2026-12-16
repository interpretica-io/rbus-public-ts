/* Copyright (C) 2026 Interpretica Unipessoal Lda
 * SPDX-License-Identifier: Apache-2.0 */
/** @file
 * @brief rtrouted: a send that fails in the middle of a message
 *
 * A message on a stream socket has no boundary of its own. When rtrouted
 * sends part of a message to a client and then gives up on the rest, the
 * client reads the next message as the rest of this one, unless the router
 * also drops the connection. The first version of the non-blocking send of
 * rdkcentral/rbus#551 did that on a timeout but not on an error other than
 * EAGAIN, and upstream does not look at partial sends at all.
 *
 * The kernel does not fail a Unix socket send in the middle of a message on
 * request, so the fault comes from harness/sendfault.c, loaded into rtrouted
 * with LD_PRELOAD: the first message of at least 100000 bytes goes out in
 * part. With fault=enobufs the next send on that socket fails once with
 * ENOBUFS. With fault=eintr every later send on it fails with EINTR, until
 * the router closes it: the router must give up when its timeout is over,
 * and not go round its loop for ever. The test checks the lines that the
 * library writes, so a run where the fault did not happen cannot pass. With
 * fault=none the same messages arrive whole: the control.
 *
 * Copyright (C) 2026 Interpretica Unipessoal Lda
 */
#define TE_TEST_NAME "broker/partial_send"

#include "te_config.h"
#include <stdlib.h>
#include <string.h>
#include "tapi_test.h"
#include "te_sleep.h"
#include "rbus_ts.h"

#define SINK        "rbus-ts.Sink.Partial"
#define BIG         150000
#define SMALL       64
#define FAULT_MIN   "RBUS_TS_SENDFAULT_MIN=100000"

int
main(int argc, char **argv)
{
    const char      *build;
    const char      *fault;
    bool             faulty;
    char             fault_err[64];
    rbus_ts_ctx      ctx = { .factory = NULL };
    rbus_ts_client   reader = { .fd = -1 };
    rbus_ts_client   sender = { .fd = -1 };
    rbus_ts_san      san = { .frames = TE_STRING_INIT };
    rbus_ts_stat     shim;
    te_string        faults = TE_STRING_INIT;
    char             path[300];
    char             preload[320];
    uint8_t         *big = NULL;
    uint8_t          small[SMALL] = { 0 };
    unsigned int     frames = 0;
    uint64_t         bytes = 0;
    bool             closed = false;
    bool             answers;

    TEST_START;
    TEST_GET_STRING_PARAM(build);
    TEST_GET_STRING_PARAM(fault);
    faulty = strcmp(fault, "none") != 0;

    CHECK_RC(rbus_ts_ctx_init(&ctx, build));
    if (faulty)
    {
        rbus_ts_path(&ctx, "../rbus-ts-sendfault.so", path, sizeof(path));
        CHECK_RC(rpc_rbus_path_stat(ctx.iut, path, &shim));
        if (!shim.exists)
            TEST_SKIP("%s is not built (harness/build-live.sh)", path);
        te_snprintf(preload, sizeof(preload), "LD_PRELOAD=%s", path);
        ctx.broker_env[0] = preload;
        ctx.broker_env[1] = FAULT_MIN;
        te_snprintf(fault_err, sizeof(fault_err), "RBUS_TS_SENDFAULT_ERR=%s",
                    strcmp(fault, "eintr") == 0 ? "EINTR" : "ENOBUFS");
        ctx.broker_env[2] = fault_err;
    }

    TEST_STEP("Start rtrouted (%s) as root, %s", build,
              faulty ? "with the send fault" : "with no fault");
    CHECK_RC(rbus_ts_broker_start(&ctx));

    TEST_STEP("A local user subscribes to %s", SINK);
    CHECK_RC(rbus_ts_client_open(&reader, ctx.user, "reader"));
    CHECK_RC(rbus_ts_client_subscribe(&reader, 1, SINK, 5));
    te_motivated_msleep(300, "let the router add the route");

    TEST_STEP("Another client sends a message of %d bytes there, then one "
              "of %d bytes", BIG, SMALL);
    CHECK_RC(rbus_ts_client_open(&sender, ctx.user, "sender"));
    big = calloc(1, BIG);
    CHECK_NOT_NULL(big);
    CHECK_RC(rbus_ts_client_send(&sender, SINK, NULL, 0, big, BIG));
    CHECK_RC(rbus_ts_client_send(&sender, SINK, NULL, 0, small, SMALL));

    TEST_STEP("Read what the router sent to the subscriber");
    CHECK_RC(rpc_rbus_rt_drain(ctx.user, reader.fd, 3000, &frames, &bytes,
                               &closed));
    answers = rbus_ts_proc_alive(&ctx.broker) &&
              rbus_ts_broker_answers(ctx.user, 3000);
    rbus_ts_proc_faults(&ctx.broker, 1000, &faults);
    TEST_ARTIFACT("fault=%s: the subscriber read %u whole messages (%llu "
                  "bytes) and the connection was %s. Faults:\n%s",
                  fault, frames, (unsigned long long)bytes,
                  closed ? "closed" : "kept", te_string_value(&faults));

    rbus_ts_proc_san(&ctx.broker, 0, &san);
    if (san.reported)
        TEST_VERDICT("rtrouted reported %s", san.kind);
    if (!answers)
        TEST_VERDICT("rtrouted stopped serving other clients after a send "
                     "failed");

    if (!faulty)
    {
        if (frames != 2 || closed)
            TEST_VERDICT("the subscriber did not get both messages whole "
                         "with no fault");
        TEST_SUCCESS;
    }

    if (strstr(te_string_value(&faults), "sent ") == NULL)
        TEST_VERDICT("trace.target-not-reached: rtrouted sent no message "
                     "in part");
    if (!closed)
        TEST_VERDICT("rtrouted kept a client after it sent only part of a "
                     "message to it");
    TEST_SUCCESS;

cleanup:
    free(big);
    te_string_free(&faults);
    rbus_ts_client_close(&reader);
    rbus_ts_client_close(&sender);
    rbus_ts_san_free(&san);
    rbus_ts_ctx_fini(&ctx);
    TEST_END;
}

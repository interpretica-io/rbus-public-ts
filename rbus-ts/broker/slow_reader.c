/* Copyright (C) 2026 Interpretica Unipessoal Lda
 * SPDX-License-Identifier: Apache-2.0 */
/** @file
 * @brief rtrouted: one client stops reading
 *
 * rtrouted has one thread and writes to its clients with a blocking
 * sendmsg(). A client that subscribes to a topic and never reads fills its
 * socket buffer; the next message for it blocks the router, and no other
 * client is served.
 *
 * Copyright (C) 2026 Interpretica Unipessoal Lda
 */
#define TE_TEST_NAME "broker/slow_reader"

#include "te_config.h"
#include <stdlib.h>
#include <string.h>
#include "tapi_test.h"
#include "te_sleep.h"
#include "rbus_ts.h"

#define SINK    "rbus-ts.Sink.Never.Read"
#define CHUNK   65536

int
main(int argc, char **argv)
{
    const char    *build;
    int            messages;
    rbus_ts_ctx    ctx = { .factory = NULL };
    rbus_ts_client reader = { .fd = -1 };
    rbus_ts_client sender = { .fd = -1 };
    rbus_ts_san    san = { .frames = TE_STRING_INIT };
    uint8_t       *chunk = NULL;
    int            sent = 0;
    unsigned int   frames = 0;
    uint64_t       bytes = 0;
    bool           closed = false;
    bool           answers;

    TEST_START;
    TEST_GET_STRING_PARAM(build);
    TEST_GET_INT_PARAM(messages);

    TEST_STEP("Start rtrouted (%s) as root", build);
    CHECK_RC(rbus_ts_ctx_init(&ctx, build));
    CHECK_RC(rbus_ts_broker_start(&ctx));

    TEST_STEP("A local user subscribes to %s and does not read", SINK);
    CHECK_RC(rbus_ts_client_open(&reader, ctx.user, "reader"));
    CHECK_RC(rbus_ts_client_subscribe(&reader, 1, SINK, 5));
    te_motivated_msleep(300, "let the router add the route");

    TEST_STEP("Another client sends up to %d messages of %d bytes there",
              messages, CHUNK);
    CHECK_RC(rbus_ts_client_open(&sender, ctx.user, "sender"));
    chunk = calloc(1, CHUNK);
    CHECK_NOT_NULL(chunk);
    for (sent = 0; sent < messages; sent++)
    {
        if (rbus_ts_client_send(&sender, SINK, NULL, 0, chunk, CHUNK) != 0)
            break;
    }
    RING("the sender got %d of %d messages through", sent, messages);
    rbus_ts_chart("rbus-broker", "messages_sent", "Messages the sender got "
                  "through", sent);

    TEST_STEP("Check that rtrouted serves a new client");
    answers = rbus_ts_proc_alive(&ctx.broker) &&
              rbus_ts_broker_answers(ctx.user, 3000);

    TEST_STEP("Read what the router left for the reader");
    CHECK_RC(rpc_rbus_rt_drain(ctx.user, reader.fd, 3000, &frames, &bytes,
                               &closed));
    RING("the reader had %u frames, %llu bytes, closed=%d", frames,
         (unsigned long long)bytes, closed);

    rbus_ts_proc_san(&ctx.broker, 0, &san);
    if (san.reported)
        TEST_VERDICT("rtrouted reported %s", san.kind);
    if (!answers)
        TEST_VERDICT("rtrouted stopped serving other clients while one "
                     "client did not read");
    if (sent < messages && !closed)
        TEST_VERDICT("the router neither delivered nor dropped the client "
                     "that does not read");
    TEST_SUCCESS;

cleanup:
    free(chunk);
    rbus_ts_client_close(&reader);
    rbus_ts_client_close(&sender);
    rbus_ts_san_free(&san);
    rbus_ts_ctx_fini(&ctx);
    TEST_END;
}

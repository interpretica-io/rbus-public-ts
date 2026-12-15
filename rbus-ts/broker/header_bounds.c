/* Copyright (C) 2026 Interpretica Unipessoal Lda
 * SPDX-License-Identifier: Apache-2.0 */
/** @file
 * @brief rtrouted: rtMessage headers with bad fields
 *
 * The router reads the header of every frame from any local process. Each
 * iteration sends one frame with a field at or past its limit, then checks
 * that the router is still running, reported nothing, and still serves a
 * new client.
 *
 * Copyright (C) 2026 Interpretica Unipessoal Lda
 */
#define TE_TEST_NAME "broker/header_bounds"

#include "te_config.h"
#include <string.h>
#include "tapi_test.h"
#include "te_sleep.h"
#include "rbus_ts.h"

/* Offsets of the header fields (rtMessageHeader.c). */
#define OFF_MARKER  0
#define OFF_VERSION 2
#define OFF_HLEN    4
#define OFF_PLEN    18
#define OFF_TLEN    22

static void
set16(te_dbuf *b, size_t off, uint16_t v)
{
    b->ptr[off] = (uint8_t)(v >> 8);
    b->ptr[off + 1] = (uint8_t)v;
}

static void
set32(te_dbuf *b, size_t off, uint32_t v)
{
    b->ptr[off] = (uint8_t)(v >> 24);
    b->ptr[off + 1] = (uint8_t)(v >> 16);
    b->ptr[off + 2] = (uint8_t)(v >> 8);
    b->ptr[off + 3] = (uint8_t)v;
}

int
main(int argc, char **argv)
{
    const char    *build;
    const char    *hcase;
    rbus_ts_ctx    ctx = { .factory = NULL };
    rbus_ts_client cl = { .fd = -1 };
    rbus_ts_san    san = { .frames = TE_STRING_INIT };
    te_dbuf        frame = TE_DBUF_INIT(0);
    char           topic[256];
    bool           timed_out = false;
    size_t         sent = 0;
    bool           alive;

    TEST_START;
    TEST_GET_STRING_PARAM(build);
    TEST_GET_STRING_PARAM(hcase);

    /* a valid frame first, then the field under test */
    memset(topic, 'T', sizeof(topic));
    topic[120] = '\0';
    rbus_ts_frame(&frame, "rbus-ts.bounds", "rbus-ts.bounds.reply", 0, 1,
                  "x", 2);
    if (strcmp(hcase, "valid") == 0)
        ;
    else if (strcmp(hcase, "bad_marker") == 0)
        set16(&frame, OFF_MARKER, 0xBBBB);
    else if (strcmp(hcase, "bad_version") == 0)
        set16(&frame, OFF_VERSION, 0xFFFF);
    else if (strcmp(hcase, "hlen_preamble") == 0)
        set16(&frame, OFF_HLEN, 6);
    else if (strcmp(hcase, "hlen_max") == 0)
        set16(&frame, OFF_HLEN, 0xFFFF);
    else if (strcmp(hcase, "topic_past_header") == 0)
        set32(&frame, OFF_TLEN, 120);
    else if (strcmp(hcase, "topic_max") == 0)
        set32(&frame, OFF_TLEN, 0xFFFFFFFF);
    else if (strcmp(hcase, "payload_huge") == 0)
        set32(&frame, OFF_PLEN, 0xFFFFFFF0);
    else if (strcmp(hcase, "long_topic") == 0)
    {
        te_dbuf_reset(&frame);
        rbus_ts_frame(&frame, topic, NULL, 0, 1, "x", 2);
    }
    else
        TEST_FAIL("unknown case '%s'", hcase);

    TEST_STEP("Start rtrouted (%s) as root", build);
    CHECK_RC(rbus_ts_ctx_init(&ctx, build));
    CHECK_RC(rbus_ts_broker_start(&ctx));

    TEST_STEP("As a local user, send one frame: %s", hcase);
    CHECK_RC(rbus_ts_client_open(&cl, ctx.user, "bounds"));
    CHECK_RC(rpc_rbus_rt_send(ctx.user, cl.fd, frame.ptr, frame.len, 3000,
                              &sent, &timed_out));
    te_motivated_msleep(1000, "let the router handle the frame");

    TEST_STEP("Check that rtrouted still serves a new client");
    alive = rbus_ts_proc_alive(&ctx.broker) &&
            rbus_ts_broker_answers(ctx.user, 3000);
    rbus_ts_proc_san(&ctx.broker, alive ? 0 : 3000, &san);
    if (san.reported)
        TEST_ARTIFACT("rtrouted: AddressSanitizer %s, frames:\n%s",
                      san.kind, te_string_value(&san.frames));
    if (!alive)
        TEST_VERDICT("rtrouted stopped serving after a frame with %s",
                     hcase);
    if (san.reported)
        TEST_VERDICT("rtrouted reported %s on a frame with %s", san.kind,
                     hcase);
    TEST_SUCCESS;

cleanup:
    te_dbuf_free(&frame);
    rbus_ts_client_close(&cl);
    rbus_ts_san_free(&san);
    rbus_ts_ctx_fini(&ctx);
    TEST_END;
}

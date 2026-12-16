/* Copyright (C) 2026 Interpretica Unipessoal Lda
 * SPDX-License-Identifier: Apache-2.0 */
/** @file
 * @brief rbus provider: an interval subscription restored from the cache
 *
 * A provider writes its subscriptions to /tmp/rbus_subs_<component> and
 * restores them when it starts again, through the same code that serves a
 * subscribe request but without the checks of the request handler. A
 * subscription that an older version accepted, or that an earlier run
 * wrote, can then start a publishing thread whose wait (interval * 1000
 * milliseconds in an unsigned int) overflows to almost nothing.
 *
 * The test writes a cache that holds one interval subscription of the test
 * client to Device.TestProvider.Value.INT32, with the interval under test,
 * and the marker that tells rbus the listener is alive. Then it starts
 * rbusTestProvider and counts the events that reach the client. An
 * interval of 1 s is the control: every build must restore it and publish
 * about once a second, which also shows that the cache was read.
 *
 * Copyright (C) 2026 Interpretica Unipessoal Lda
 */
#define TE_TEST_NAME "provider/cached_interval"

#include "te_config.h"
#include <string.h>
#include "tapi_test.h"
#include "tapi_file.h"
#include "tapi_rpc_unistd.h"
#include "rbus_ts.h"

#define CACHE       "/tmp/rbus_subs_TestProvider"
#define COMPONENT   1
#define WINDOW_MS   3000

/* rbus_value.h type codes of the cache TLVs */
#define T_INT32     0x507
#define T_STRING    0x50e

/** A type-length-value of the cache: little-endian 16-bit type and length. */
static void
tlv(te_dbuf *b, uint16_t type, const void *value, uint16_t len)
{
    uint8_t hdr[4] = { type & 0xff, type >> 8, len & 0xff, len >> 8 };

    te_dbuf_append(b, hdr, sizeof(hdr));
    te_dbuf_append(b, value, len);
}

static void
tlv_i32(te_dbuf *b, int32_t v)
{
    uint32_t u = (uint32_t)v;
    uint8_t  le[4] = { u & 0xff, (u >> 8) & 0xff, (u >> 16) & 0xff, u >> 24 };

    tlv(b, T_INT32, le, sizeof(le));
}

static void
tlv_str(te_dbuf *b, const char *s)
{
    tlv(b, T_STRING, s, strlen(s) + 1);
}

/** Process ID that rbus reads from the last part of an inbox name. */
static int
listener_pid(const char *inbox)
{
    const char *dot = strrchr(inbox, '.');

    return dot == NULL ? 0 : atoi(dot + 1);
}

int
main(int argc, char **argv)
{
    const char     *build;
    int             interval;
    rbus_ts_ctx     ctx = { .factory = NULL };
    rbus_ts_client  cl = { .fd = -1 };
    te_dbuf         cache = TE_DBUF_INIT(0);
    char            marker[128] = "";
    unsigned int    frames = 0;
    unsigned int    allowed;
    uint64_t        bytes = 0;
    bool            closed = false;
    int             fd;
    te_errno        start_rc;

    TEST_START;
    TEST_GET_STRING_PARAM(build);
    TEST_GET_INT_PARAM(interval);

    TEST_STEP("Start rtrouted (%s) as root and open a client as a local "
              "user", build);
    CHECK_RC(rbus_ts_ctx_init(&ctx, build));
    CHECK_RC(rbus_ts_broker_start(&ctx));
    CHECK_RC(rbus_ts_client_open(&cl, ctx.user, "cached"));

    TEST_STEP("As root, write a cache with an interval subscription of "
              "%d s for the client, and the marker of the client", interval);
    /* rbusSubscriptions_saveCache() */
    tlv_str(&cache, cl.inbox);              /* listener */
    tlv_str(&cache, RBUS_TS_PARAM_INT32);   /* event name */
    tlv_i32(&cache, COMPONENT);             /* component id */
    tlv_i32(&cache, interval);
    tlv_i32(&cache, 0);                     /* duration */
    tlv_i32(&cache, 1);                     /* autoPublish */
    tlv_i32(&cache, 1);                     /* subscription id */
    tlv_i32(&cache, 0);                     /* rawData */
    tlv_i32(&cache, 0);                     /* no filter */
    /* the provider reads only a regular file of root, mode 0600 */
    RPC_AWAIT_ERROR(ctx.iut);
    rpc_unlink(ctx.iut, CACHE);
    fd = rpc_open(ctx.iut, CACHE, RPC_O_WRONLY | RPC_O_CREAT | RPC_O_EXCL,
                  RPC_S_IRUSR | RPC_S_IWUSR);
    if (rpc_write(ctx.iut, fd, cache.ptr, cache.len) != (int)cache.len)
        TEST_FAIL("short write of %s", CACHE);
    rpc_close(ctx.iut, fd);
    te_snprintf(marker, sizeof(marker), "/tmp/.rbus/%d_%d",
                listener_pid(cl.inbox), COMPONENT);
    CHECK_RC(tapi_file_create_ta(ctx.iut_ta, marker, "%s", ""));
    RING("cache of %zu bytes for listener %s, marker %s", cache.len,
         cl.inbox, marker);

    TEST_STEP("Start rbusTestProvider and count the events in %d ms",
              WINDOW_MS);
    /* a provider busy with a publishing loop may not answer the get that
     * tells it is ready: count the events anyway */
    start_rc = rbus_ts_provider_start(&ctx, "rbusTestProvider",
                                      RBUS_TS_PARAM_BOOL);
    CHECK_RC(rpc_rbus_rt_drain(ctx.user, cl.fd, WINDOW_MS, &frames, &bytes,
                               &closed));
    rbus_ts_chart("rbus-cached-interval", "events", "Events in 3 s", frames);
    TEST_ARTIFACT("cached interval=%d events=%u bytes=%llu, provider %s",
                  interval, frames, (unsigned long long)bytes,
                  start_rc == 0 ? "answered" : "did not answer a get");

    /* An interval of N seconds allows WINDOW/N events and the first one at
     * once. Twice that is slack. A refused subscription gives none. The
     * log of the provider is no evidence here: it goes to a pipe through
     * printf(), so it comes out only when the provider exits. */
    allowed = 2 * (WINDOW_MS / 1000 / interval + 1);
    if (frames > allowed)
        TEST_VERDICT("an interval subscription restored from the cache "
                     "published far faster than its interval allows");
    if (start_rc != 0)
        TEST_VERDICT("the provider did not answer after it read its cache");
    if (interval == 1 && frames == 0)
        TEST_VERDICT("trace.target-not-reached: the provider did not "
                     "restore a valid interval subscription from the cache");
    TEST_SUCCESS;

cleanup:
    te_dbuf_free(&cache);
    rbus_ts_client_close(&cl);
    rbus_ts_ctx_fini(&ctx);
    if (ctx.iut != NULL)
    {
        if (marker[0] != '\0')
        {
            RPC_AWAIT_ERROR(ctx.iut);
            rpc_unlink(ctx.iut, marker);
        }
        RPC_AWAIT_ERROR(ctx.iut);
        rpc_unlink(ctx.iut, CACHE);
    }
    TEST_END;
}

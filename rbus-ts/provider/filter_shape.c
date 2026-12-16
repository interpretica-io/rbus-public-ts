/* Copyright (C) 2026 Interpretica Unipessoal Lda
 * SPDX-License-Identifier: Apache-2.0 */
/** @file
 * @brief rbus provider: the shape of a subscription filter
 *
 * A filter is a tree of relations joined by AND, OR and NOT. The provider
 * parses it from the subscribe request, keeps it and writes it to its
 * subscription cache, which it reads again when it starts.
 *
 * The test subscribes with a filter of the given shape:
 *
 * - "and": two relations joined by AND. Every build must accept it and
 *   keep it in the cache over a restart (the control of the restart).
 * - "not": NOT of one relation. The cache encoder writes no right side for
 *   NOT. A decoder that reads two sides finds the cache bad and removes it
 *   at the next start.
 * - "unknown_root": the request says it has a filter, and the type of the
 *   root expression is not known. The parser leaves no filter. The
 *   provider must refuse the request, not subscribe with no filter.
 * - "bytes_max", "string_max": a relation with a value of 65535 bytes, or
 *   of 65534 characters and the terminator. The cache writes lengths in 16
 *   bits, so these are the longest values it keeps. Every build must accept
 *   them and keep the cache (the control of the limit).
 * - "bytes_long", "string_long": one byte more. The cache would cut the
 *   length, and the value would come back changed after a restart. The
 *   provider must refuse the request.
 *
 * For "and" and "not" the test restarts the provider and checks that the
 * cache is still there. The cache keeps a subscription only while the
 * listener is alive: rbus takes the listener's process ID from the last
 * part of the inbox name and wants the marker /tmp/.rbus/<pid>_<id>. The
 * raw client of the suite is not an rbus process, so the test writes that
 * marker as root for the process ID its inbox name gives.
 *
 * Copyright (C) 2026 Interpretica Unipessoal Lda
 */
#define TE_TEST_NAME "provider/filter_shape"

#include "te_config.h"
#include <string.h>
#include "tapi_test.h"
#include "tapi_file.h"
#include "tapi_rpc_unistd.h"
#include "rbus_ts.h"

#define CACHE       "/tmp/rbus_subs_TestProvider"
#define COMPONENT   1

/* rbus_filter.h */
#define FLT_RELATION  0
#define FLT_LOGIC     1
#define FLT_UNKNOWN   7
#define FLT_OP_EQUAL    4
#define FLT_OP_AND      0
#define FLT_OP_NOT      2

/** A relation "filter == <int32>", as rbusFilter_AppendToMessage() writes it. */
static void
relation(te_dbuf *b)
{
    rbus_ts_mp_i32(b, FLT_RELATION);
    rbus_ts_mp_i32(b, FLT_OP_EQUAL);
    rbus_ts_mp_str(b, "filter");
    (void)rbus_ts_value(b, "int32", 1);
}

/** A relation "filter == <n bytes or n characters>". */
static void
relation_long(te_dbuf *b, bool string, size_t n)
{
    uint8_t *data = TE_ALLOC(n + 1);

    memset(data, 'A', n);
    data[n] = '\0';
    rbus_ts_mp_i32(b, FLT_RELATION);
    rbus_ts_mp_i32(b, FLT_OP_EQUAL);
    rbus_ts_mp_str(b, "filter");
    /* the value decoder reads strings as bin with the NUL inside */
    rbus_ts_mp_i32(b, string ? RBUS_TS_T_STRING : RBUS_TS_T_BYTES);
    rbus_ts_mp_bin(b, data, string ? n + 1 : n);
    free(data);
}

/** The filter part of the subscribe payload, after "has filter". */
static void
filter(te_dbuf *b, const char *shape)
{
    if (strcmp(shape, "bytes_max") == 0)
        relation_long(b, false, 65535);
    else if (strcmp(shape, "bytes_long") == 0)
        relation_long(b, false, 65536);
    else if (strcmp(shape, "string_max") == 0)
        relation_long(b, true, 65534);
    else if (strcmp(shape, "string_long") == 0)
        relation_long(b, true, 65535);
    else if (strcmp(shape, "and") == 0)
    {
        rbus_ts_mp_i32(b, FLT_LOGIC);
        rbus_ts_mp_i32(b, FLT_OP_AND);
        relation(b);
        relation(b);
    }
    else if (strcmp(shape, "not") == 0)
    {
        rbus_ts_mp_i32(b, FLT_LOGIC);
        rbus_ts_mp_i32(b, FLT_OP_NOT);
        relation(b);
    }
    else
    {
        rbus_ts_mp_i32(b, FLT_UNKNOWN);
    }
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
    const char     *shape;
    rbus_ts_ctx     ctx = { .factory = NULL };
    rbus_ts_client  cl = { .fd = -1 };
    rbus_ts_msg     reply = { .payload = TE_DBUF_INIT(0) };
    rbus_ts_stat    cache;
    te_dbuf         body = TE_DBUF_INIT(0);
    te_dbuf         sub = TE_DBUF_INIT(0);
    char            marker[128] = "";
    int64_t         status = -1;
    bool            known;
    bool            too_long;

    TEST_START;
    TEST_GET_STRING_PARAM(build);
    TEST_GET_STRING_PARAM(shape);
    too_long = strstr(shape, "_long") != NULL;
    known = strcmp(shape, "unknown_root") != 0 && !too_long;

    TEST_STEP("Start rtrouted and rbusTestProvider (%s) as root", build);
    CHECK_RC(rbus_ts_ctx_init(&ctx, build));
    RPC_AWAIT_ERROR(ctx.iut);
    rpc_unlink(ctx.iut, CACHE);
    CHECK_RC(rbus_ts_broker_start(&ctx));
    CHECK_RC(rbus_ts_provider_start(&ctx, "rbusTestProvider",
                                    RBUS_TS_PARAM_BOOL));

    TEST_STEP("As a local user, subscribe to %s with a filter of shape %s",
              RBUS_TS_PARAM_INT32, shape);
    CHECK_RC(rbus_ts_client_open(&cl, ctx.user, "shape"));
    rbus_ts_mp_i32(&sub, COMPONENT);
    rbus_ts_mp_i32(&sub, 0);            /* interval */
    rbus_ts_mp_i32(&sub, 0);            /* duration */
    rbus_ts_mp_i32(&sub, 1);            /* has filter */
    filter(&sub, shape);
    rbus_ts_mp_str(&body, RBUS_TS_PARAM_INT32);
    rbus_ts_mp_str(&body, cl.inbox);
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

    if (!known)
    {
        TEST_ARTIFACT("shape %s: status %lld", shape, (long long)status);
        if (status == RBUS_TS_E_SUCCESS && too_long)
            TEST_VERDICT("the provider took a filter value too long for its "
                         "subscription cache");
        if (status == RBUS_TS_E_SUCCESS)
            TEST_VERDICT("the provider took a filter it could not parse as "
                         "no filter");
        if (status != RBUS_TS_E_INVALID_INPUT)
            TEST_VERDICT("the provider refused a filter with an error other "
                         "than invalid input");
        TEST_SUCCESS;
    }

    if (status != RBUS_TS_E_SUCCESS)
        TEST_VERDICT("the provider refused a filter of shape %s", shape);

    TEST_STEP("Write the marker of the listener and check the cache");
    te_snprintf(marker, sizeof(marker), "/tmp/.rbus/%d_%d",
                listener_pid(cl.inbox), COMPONENT);
    CHECK_RC(tapi_file_create_ta(ctx.iut_ta, marker, "%s", ""));
    te_motivated_msleep(500, "let the provider write its cache");
    CHECK_RC(rpc_rbus_path_stat(ctx.iut, CACHE, &cache));
    if (!cache.exists || cache.size == 0)
        TEST_VERDICT("trace.target-not-reached: the provider wrote no "
                     "subscription cache");

    TEST_STEP("Restart the provider and check that the cache is kept");
    rbus_ts_proc_stop(&ctx.provider);
    CHECK_RC(rbus_ts_provider_start(&ctx, "rbusTestProvider",
                                    RBUS_TS_PARAM_BOOL));
    te_motivated_msleep(500, "let the provider read its cache");
    CHECK_RC(rpc_rbus_path_stat(ctx.iut, CACHE, &cache));
    TEST_ARTIFACT("shape %s: cache after the restart %s (%llu bytes)", shape,
                  cache.exists ? "kept" : "removed",
                  (unsigned long long)cache.size);
    /* a cache that does not decode is removed ("removing corrupted file") */
    if (!cache.exists)
        TEST_VERDICT("the provider threw its subscription cache away after "
                     "a restart because of a filter of shape %s", shape);
    TEST_SUCCESS;

cleanup:
    te_dbuf_free(&sub);
    te_dbuf_free(&body);
    rbus_ts_msg_free(&reply);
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

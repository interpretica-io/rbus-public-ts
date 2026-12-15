/** @file
 * @brief rbus-ts: rtMessage frames and rbusMessage bodies
 *
 * Pure engine-side encoding, no I/O. The layout follows rtMessageHeader.c
 * (header) and rbus_message.c (msgpack body, then the meta section and its
 * offset). The bus control test (bus/wire_get) checks these builders
 * against the real provider, so a mistake here fails a control, not a
 * security verdict.
 *
 * Copyright (C) 2026 Interpretica Unipessoal Lda
 */
#define TE_LGR_USER "RBUS TS WIRE"

#include "te_config.h"
#include <string.h>
#include "te_defs.h"
#include "logger_api.h"
#include "rbus_ts.h"

#define RT_MARKER   0xAAAA
#define RT_VERSION  2

static void
put8(te_dbuf *b, uint8_t v)
{
    te_dbuf_append(b, &v, 1);
}

static void
put16(te_dbuf *b, uint16_t v)
{
    uint8_t p[2] = { (uint8_t)(v >> 8), (uint8_t)v };

    te_dbuf_append(b, p, sizeof(p));
}

static void
put32(te_dbuf *b, uint32_t v)
{
    uint8_t p[4] = { (uint8_t)(v >> 24), (uint8_t)(v >> 16),
                     (uint8_t)(v >> 8), (uint8_t)v };

    te_dbuf_append(b, p, sizeof(p));
}

void
rbus_ts_frame(te_dbuf *out, const char *topic, const char *reply,
              uint32_t flags, uint32_t seq, const void *payload, size_t len)
{
    size_t tlen = strlen(topic);
    size_t rlen = reply != NULL ? strlen(reply) : 0;
    size_t hlen = 6 + 16 + 4 + tlen + 4 + rlen + 2;

    put16(out, RT_MARKER);
    put16(out, RT_VERSION);
    put16(out, (uint16_t)hlen);
    put32(out, seq);
    put32(out, flags);
    put32(out, 0);                  /* control data */
    put32(out, (uint32_t)len);
    put32(out, (uint32_t)tlen);
    te_dbuf_append(out, topic, tlen);
    put32(out, (uint32_t)rlen);
    if (rlen > 0)
        te_dbuf_append(out, reply, rlen);
    put16(out, RT_MARKER);
    if (len > 0)
        te_dbuf_append(out, payload, len);
}

void
rbus_ts_sub_json(te_string *out, int add, const char *topic, int route_id)
{
    te_string_append(out, "{\"add\":%d,\"topic\":\"%s\",\"route_id\":%d}",
                     add, topic, route_id);
}

void
rbus_ts_mp_str(te_dbuf *b, const char *s)
{
    size_t len = strlen(s) + 1;     /* rbus sends the NUL too */

    if (len < 32)
    {
        put8(b, (uint8_t)(0xa0 | len));
    }
    else if (len < 256)
    {
        put8(b, 0xd9);
        put8(b, (uint8_t)len);
    }
    else if (len < 65536)
    {
        put8(b, 0xda);
        put16(b, (uint16_t)len);
    }
    else
    {
        put8(b, 0xdb);
        put32(b, (uint32_t)len);
    }
    te_dbuf_append(b, s, len);
}

void
rbus_ts_mp_i32(te_dbuf *b, int32_t v)
{
    put8(b, 0xd2);
    put32(b, (uint32_t)v);
}

void
rbus_ts_mp_bin(te_dbuf *b, const void *data, size_t len)
{
    if (len < 256)
    {
        put8(b, 0xc4);
        put8(b, (uint8_t)len);
    }
    else if (len < 65536)
    {
        put8(b, 0xc5);
        put16(b, (uint16_t)len);
    }
    else
    {
        put8(b, 0xc6);
        put32(b, (uint32_t)len);
    }
    te_dbuf_append(b, data, len);
}

void
rbus_ts_mp_finish(te_dbuf *b, const char *method)
{
    uint32_t meta_off = (uint32_t)b->len;

    rbus_ts_mp_str(b, method);
    rbus_ts_mp_str(b, "");          /* trace parent */
    rbus_ts_mp_str(b, "");          /* trace state */
    rbus_ts_mp_i32(b, (int32_t)meta_off);
}

te_errno
rbus_ts_mp_first_int(const uint8_t *p, size_t len, int64_t *value)
{
    size_t need;
    uint64_t u = 0;
    size_t i;

    if (len == 0)
        return TE_RC(TE_TAPI, TE_EPROTO);
    if (p[0] <= 0x7f)
    {
        *value = p[0];
        return 0;
    }
    if (p[0] >= 0xe0)
    {
        *value = (int8_t)p[0];
        return 0;
    }
    switch (p[0])
    {
        case 0xcc: case 0xd0: need = 1; break;
        case 0xcd: case 0xd1: need = 2; break;
        case 0xce: case 0xd2: need = 4; break;
        case 0xcf: case 0xd3: need = 8; break;
        default:
            return TE_RC(TE_TAPI, TE_EPROTO);
    }
    if (len < 1 + need)
        return TE_RC(TE_TAPI, TE_EPROTO);
    for (i = 0; i < need; i++)
        u = (u << 8) | p[1 + i];

    switch (p[0])
    {
        case 0xd0: *value = (int8_t)u; break;
        case 0xd1: *value = (int16_t)u; break;
        case 0xd2: *value = (int32_t)u; break;
        case 0xd3: *value = (int64_t)u; break;
        default:   *value = (int64_t)u; break;
    }
    return 0;
}

void
rbus_ts_body_get(te_dbuf *b, const char *name)
{
    rbus_ts_mp_str(b, "rbus-ts");   /* component name of the caller */
    rbus_ts_mp_i32(b, 1);           /* number of names */
    rbus_ts_mp_str(b, name);
    rbus_ts_mp_finish(b, "METHOD_GETPARAMETERVALUES");
}

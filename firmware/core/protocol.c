#include "protocol.h"
#include "crc16.h"
#include <string.h>

static uint8_t *put_u16(uint8_t *p, uint16_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); return p + 2; }
static uint8_t *put_u32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24);
    return p + 4;
}
static uint8_t *put_f32(uint8_t *p, float f) { uint32_t v; memcpy(&v, &f, 4); return put_u32(p, v); }
static uint16_t get_u16(const uint8_t *p) { return (uint16_t)(p[0] | (p[1] << 8)); }
static uint32_t get_u32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
static float get_f32(const uint8_t *p) { uint32_t v = get_u32(p); float f; memcpy(&f, &v, 4); return f; }

size_t proto_encode(uint8_t type, const uint8_t *payload, uint8_t len, uint8_t *out, size_t cap)
{
    if (len > PROTO_MAX_PAYLOAD || cap < (size_t)len + PROTO_OVERHEAD) {
        return 0;
    }
    out[0] = PROTO_SYNC1;
    out[1] = PROTO_SYNC2;
    out[2] = type;
    out[3] = len;
    if (len) {
        memcpy(&out[4], payload, len);
    }
    uint16_t crc = crc16(&out[2], (size_t)len + 2);
    put_u16(&out[4 + len], crc);
    return (size_t)len + PROTO_OVERHEAD;
}

size_t proto_encode_result(const msg_result_t *m, uint8_t *out, size_t cap)
{
    uint8_t b[21], *p = b;
    p = put_u32(p, m->seq);
    p = put_f32(p, m->rms_mg);
    p = put_f32(p, m->peak_hz);
    p = put_f32(p, m->peak_mg);
    *p++ = m->alarm;
    put_u32(p, m->dsp_us);
    return proto_encode(MSG_RESULT, b, sizeof b, out, cap);
}

size_t proto_encode_status(const msg_status_t *m, uint8_t *out, size_t cap)
{
    uint8_t b[16], *p = b;
    p = put_u32(p, m->uptime_ms);
    p = put_u16(p, m->cpu_load_x10);
    p = put_u32(p, m->samples);
    p = put_u32(p, m->dropped);
    put_u16(p, m->stack_free);
    return proto_encode(MSG_STATUS, b, sizeof b, out, cap);
}

size_t proto_encode_error(const msg_error_t *m, uint8_t *out, size_t cap)
{
    return proto_encode(MSG_ERROR, &m->code, 1, out, cap);
}

int proto_decode_result(const uint8_t *b, uint8_t len, msg_result_t *m)
{
    if (len != 21) return 0;
    m->seq = get_u32(b);
    m->rms_mg = get_f32(b + 4);
    m->peak_hz = get_f32(b + 8);
    m->peak_mg = get_f32(b + 12);
    m->alarm = b[16];
    m->dsp_us = get_u32(b + 17);
    return 1;
}

int proto_decode_status(const uint8_t *b, uint8_t len, msg_status_t *m)
{
    if (len != 16) return 0;
    m->uptime_ms = get_u32(b);
    m->cpu_load_x10 = get_u16(b + 4);
    m->samples = get_u32(b + 6);
    m->dropped = get_u32(b + 10);
    m->stack_free = get_u16(b + 14);
    return 1;
}

void proto_decoder_init(proto_decoder_t *d)
{
    memset(d, 0, sizeof *d);
    d->state = ST_SYNC1;
}

int proto_decoder_feed(proto_decoder_t *d, uint8_t c)
{
    switch (d->state) {
    case ST_SYNC1:
        if (c == PROTO_SYNC1) d->state = ST_SYNC2;
        break;
    case ST_SYNC2:
        d->state = (c == PROTO_SYNC2) ? ST_TYPE : (c == PROTO_SYNC1 ? ST_SYNC2 : ST_SYNC1);
        break;
    case ST_TYPE:
        d->type = c;
        d->state = ST_LEN;
        break;
    case ST_LEN:
        if (c > PROTO_MAX_PAYLOAD) {
            d->state = ST_SYNC1;          /* impossible length: resync */
            d->crc_errors++;
            break;
        }
        d->len = c;
        d->idx = 0;
        d->state = c ? ST_PAYLOAD : ST_CRC_LO;
        break;
    case ST_PAYLOAD:
        d->payload[d->idx++] = c;
        if (d->idx == d->len) d->state = ST_CRC_LO;
        break;
    case ST_CRC_LO:
        d->crc_rx = c;
        d->state = ST_CRC_HI;
        break;
    case ST_CRC_HI: {
        d->crc_rx |= (uint16_t)c << 8;
        d->state = ST_SYNC1;
        uint8_t hdr[2] = { d->type, d->len };
        uint16_t crc = crc16_update(crc16(hdr, 2), d->payload, d->len);
        if (crc == d->crc_rx) {
            d->frames_ok++;
            return 1;
        }
        d->crc_errors++;
        break;
    }
    }
    return 0;
}

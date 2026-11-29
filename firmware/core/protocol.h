/* Framed binary telemetry protocol (device -> host over UART).
 *
 *   | 0xAA | 0x55 | type | len | payload[len] | crc16 lo | crc16 hi |
 *
 * CRC-16/CCITT-FALSE over type, len and payload. All multi-byte fields
 * are little-endian. The decoder resynchronises on the next 0xAA 0x55 after
 * any corrupt or truncated frame. */
#ifndef PROTOCOL_H
#define PROTOCOL_H

#include <stdint.h>
#include <stddef.h>

#define PROTO_SYNC1        0xAAu
#define PROTO_SYNC2        0x55u
#define PROTO_MAX_PAYLOAD  64u
#define PROTO_OVERHEAD     6u
#define PROTO_MAX_FRAME    (PROTO_MAX_PAYLOAD + PROTO_OVERHEAD)

typedef enum {
    MSG_RESULT = 0x01,   /* one analysis window */
    MSG_STATUS = 0x02,   /* 1 Hz health report */
    MSG_ERROR  = 0x03,   /* fatal start-up error */
} msg_type_t;

typedef struct {
    uint32_t seq;          /* window counter */
    float    rms_mg;       /* RMS of the vibration (DC removed) */
    float    peak_hz;      /* dominant frequency */
    float    peak_mg;      /* amplitude at the dominant frequency */
    uint8_t  alarm;        /* 1 = vibration alarm active */
    uint32_t dsp_us;       /* time to process this window */
} msg_result_t;            /* 21 bytes on the wire */

typedef struct {
    uint32_t uptime_ms;
    uint16_t cpu_load_x10; /* CPU load in 0.1 % */
    uint32_t samples;      /* samples read from the sensor */
    uint32_t dropped;      /* samples lost (queue full or FIFO overrun) */
    uint16_t stack_free;   /* lowest stack high-water mark, words */
} msg_status_t;            /* 16 bytes on the wire */

typedef struct {
    uint8_t code;
} msg_error_t;

/* Encoders return the frame length written to out, or 0 if out is too small. */
size_t proto_encode(uint8_t type, const uint8_t *payload, uint8_t len, uint8_t *out, size_t cap);
size_t proto_encode_result(const msg_result_t *m, uint8_t *out, size_t cap);
size_t proto_encode_status(const msg_status_t *m, uint8_t *out, size_t cap);
size_t proto_encode_error(const msg_error_t *m, uint8_t *out, size_t cap);

int proto_decode_result(const uint8_t *payload, uint8_t len, msg_result_t *m);
int proto_decode_status(const uint8_t *payload, uint8_t len, msg_status_t *m);

/* Byte-at-a-time decoder. */
typedef struct {
    enum { ST_SYNC1, ST_SYNC2, ST_TYPE, ST_LEN, ST_PAYLOAD, ST_CRC_LO, ST_CRC_HI } state;
    uint8_t  type;
    uint8_t  len;
    uint8_t  idx;
    uint8_t  payload[PROTO_MAX_PAYLOAD];
    uint16_t crc_rx;
    uint32_t crc_errors;
    uint32_t frames_ok;
} proto_decoder_t;

void proto_decoder_init(proto_decoder_t *d);
/* Returns 1 when a complete, CRC-valid frame is available in d->type/len/payload. */
int proto_decoder_feed(proto_decoder_t *d, uint8_t byte);

#endif

#include "unity.h"
#include "protocol.h"
#include "crc16.h"
#include <string.h>

static proto_decoder_t dec;

void setUp(void) { proto_decoder_init(&dec); }
void tearDown(void) {}

static int feed(const uint8_t *b, size_t n)
{
    int frames = 0;
    for (size_t i = 0; i < n; i++) frames += proto_decoder_feed(&dec, b[i]);
    return frames;
}

static void test_crc_known_vector(void)
{
    TEST_ASSERT_EQUAL_HEX16(0x29B1, crc16((const uint8_t *)"123456789", 9));
}

static void test_result_round_trip(void)
{
    msg_result_t in = { 42, 141.4f, 120.25f, 199.0f, 1, 812 }, out;
    uint8_t f[PROTO_MAX_FRAME];
    size_t n = proto_encode_result(&in, f, sizeof f);
    TEST_ASSERT_EQUAL_size_t(27, n);
    TEST_ASSERT_EQUAL(1, feed(f, n));
    TEST_ASSERT_EQUAL_UINT8(MSG_RESULT, dec.type);
    TEST_ASSERT_TRUE(proto_decode_result(dec.payload, dec.len, &out));
    TEST_ASSERT_EQUAL_UINT32(42, out.seq);
    TEST_ASSERT_EQUAL_FLOAT(141.4f, out.rms_mg);
    TEST_ASSERT_EQUAL_FLOAT(120.25f, out.peak_hz);
    TEST_ASSERT_EQUAL_UINT8(1, out.alarm);
    TEST_ASSERT_EQUAL_UINT32(812, out.dsp_us);
}

static void test_status_round_trip(void)
{
    msg_status_t in = { 123456, 87, 800000, 3, 140 }, out;
    uint8_t f[PROTO_MAX_FRAME];
    size_t n = proto_encode_status(&in, f, sizeof f);
    TEST_ASSERT_EQUAL(1, feed(f, n));
    TEST_ASSERT_TRUE(proto_decode_status(dec.payload, dec.len, &out));
    TEST_ASSERT_EQUAL_UINT32(123456, out.uptime_ms);
    TEST_ASSERT_EQUAL_UINT16(87, out.cpu_load_x10);
    TEST_ASSERT_EQUAL_UINT32(3, out.dropped);
    TEST_ASSERT_EQUAL_UINT16(140, out.stack_free);
}

static void test_corrupted_frame_rejected(void)
{
    msg_result_t in = {0};
    uint8_t f[PROTO_MAX_FRAME];
    size_t n = proto_encode_result(&in, f, sizeof f);
    for (size_t i = 2; i < n; i++) {               /* flip every byte after the sync */
        proto_decoder_init(&dec);
        f[i] ^= 0x10;
        TEST_ASSERT_EQUAL_MESSAGE(0, feed(f, n), "corrupt frame accepted");
        f[i] ^= 0x10;
    }
}

static void test_resync_after_garbage_and_truncation(void)
{
    msg_status_t s = {1, 2, 3, 4, 5};
    uint8_t f[PROTO_MAX_FRAME], stream[200];
    size_t n = proto_encode_status(&s, f, sizeof f), k = 0;
    const uint8_t junk[] = { 0x00, 0xAA, 0xAA, 0x13, 0xFF, 0x55 };
    memcpy(stream + k, junk, sizeof junk); k += sizeof junk;
    memcpy(stream + k, f, n - 3); k += n - 3;      /* truncated frame */
    memcpy(stream + k, f, n); k += n;              /* good frame */
    memcpy(stream + k, f, n); k += n;              /* good frame */
    TEST_ASSERT_GREATER_OR_EQUAL(1, feed(stream, k));
    TEST_ASSERT_EQUAL_UINT8(MSG_STATUS, dec.type);
}

static void test_oversized_length_resyncs(void)
{
    const uint8_t bad[] = { 0xAA, 0x55, 0x01, 0xF0 };
    msg_error_t e = { 7 };
    uint8_t f[PROTO_MAX_FRAME];
    size_t n = proto_encode_error(&e, f, sizeof f);
    feed(bad, sizeof bad);
    TEST_ASSERT_EQUAL(1, feed(f, n));
    TEST_ASSERT_EQUAL_UINT8(7, dec.payload[0]);
}

static void test_encode_refuses_small_buffer(void)
{
    msg_result_t in = {0};
    uint8_t f[10];
    TEST_ASSERT_EQUAL_size_t(0, proto_encode_result(&in, f, sizeof f));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_crc_known_vector);
    RUN_TEST(test_result_round_trip);
    RUN_TEST(test_status_round_trip);
    RUN_TEST(test_corrupted_frame_rejected);
    RUN_TEST(test_resync_after_garbage_and_truncation);
    RUN_TEST(test_oversized_length_resyncs);
    RUN_TEST(test_encode_refuses_small_buffer);
    return UNITY_END();
}

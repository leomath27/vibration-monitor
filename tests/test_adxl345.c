#include "unity.h"
#include "adxl345.h"
#include "fake_adxl345.h"

static fake_adxl345_t fake;
static adxl345_t dev;
static adxl345_bus_t bus;

void setUp(void)
{
    fake_adxl345_init(&fake);
    bus.xfer = fake_adxl345_xfer;
    bus.ctx = &fake;
}
void tearDown(void) {}

static void test_init_configures_registers(void)
{
    TEST_ASSERT_EQUAL(ADXL345_OK, adxl345_init(&dev, bus, 16));
    TEST_ASSERT_EQUAL_HEX8(ADXL345_RATE_800HZ, fake.regs[ADXL345_REG_BW_RATE]);
    TEST_ASSERT_EQUAL_HEX8(ADXL345_FULL_RES | ADXL345_RANGE_4G, fake.regs[ADXL345_REG_DATA_FORMAT]);
    TEST_ASSERT_EQUAL_HEX8(ADXL345_FIFO_STREAM | 16, fake.regs[ADXL345_REG_FIFO_CTL]);
    TEST_ASSERT_EQUAL_HEX8(ADXL345_INT_WATERMARK, fake.regs[ADXL345_REG_INT_ENABLE]);
    TEST_ASSERT_EQUAL_HEX8(0x00, fake.regs[ADXL345_REG_INT_MAP]);
    TEST_ASSERT_EQUAL_HEX8(ADXL345_MEASURE, fake.regs[ADXL345_REG_POWER_CTL]);
    TEST_ASSERT_EQUAL_UINT32(0, fake.bad_frames);
}

static void test_init_rejects_wrong_device_id(void)
{
    fake.regs[ADXL345_REG_DEVID] = 0x00;           /* e.g. sensor not wired */
    TEST_ASSERT_EQUAL(ADXL345_ERR_DEVID, adxl345_init(&dev, bus, 16));
    TEST_ASSERT_EQUAL_HEX8(0x00, fake.regs[ADXL345_REG_POWER_CTL]);  /* never started */
}

static void test_init_reports_bus_failure(void)
{
    fake.fail_bus = 1;
    TEST_ASSERT_EQUAL(ADXL345_ERR_BUS, adxl345_init(&dev, bus, 16));
}

static void test_init_rejects_bad_watermark(void)
{
    TEST_ASSERT_EQUAL(ADXL345_ERR_ARG, adxl345_init(&dev, bus, 0));
    TEST_ASSERT_EQUAL(ADXL345_ERR_ARG, adxl345_init(&dev, bus, 32));
}

static void test_read_fifo_returns_samples_in_order(void)
{
    adxl345_sample_t out[32];
    size_t n = 0;
    TEST_ASSERT_EQUAL(ADXL345_OK, adxl345_init(&dev, bus, 16));
    for (int i = 0; i < 20; i++) {
        adxl345_sample_t s = { (int16_t)i, (int16_t)(-i), (int16_t)(256 + i) };
        fake_adxl345_push(&fake, s);
    }
    TEST_ASSERT_EQUAL(ADXL345_OK, adxl345_read_fifo(&dev, out, 32, &n));
    TEST_ASSERT_EQUAL_size_t(20, n);
    for (int i = 0; i < 20; i++) {
        TEST_ASSERT_EQUAL_INT16(i, out[i].x);
        TEST_ASSERT_EQUAL_INT16(-i, out[i].y);
        TEST_ASSERT_EQUAL_INT16(256 + i, out[i].z);
    }
    TEST_ASSERT_EQUAL_size_t(0, fake.count);
    TEST_ASSERT_EQUAL_UINT32(0, fake.bad_frames);
}

static void test_read_fifo_respects_caller_buffer_size(void)
{
    adxl345_sample_t out[4];
    size_t n = 0;
    adxl345_init(&dev, bus, 16);
    for (int i = 0; i < 10; i++) fake_adxl345_push(&fake, (adxl345_sample_t){0, 0, (int16_t)i});
    adxl345_read_fifo(&dev, out, 4, &n);
    TEST_ASSERT_EQUAL_size_t(4, n);
    TEST_ASSERT_EQUAL_size_t(6, fake.count);
    TEST_ASSERT_EQUAL_INT16(3, out[3].z);
}

static void test_negative_values_decode_correctly(void)
{
    adxl345_sample_t out[1];
    size_t n = 0;
    adxl345_init(&dev, bus, 16);
    fake_adxl345_push(&fake, (adxl345_sample_t){-1024, 1023, -1});
    adxl345_read_fifo(&dev, out, 1, &n);
    TEST_ASSERT_EQUAL_INT16(-1024, out[0].x);
    TEST_ASSERT_EQUAL_INT16(1023, out[0].y);
    TEST_ASSERT_EQUAL_INT16(-1, out[0].z);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, -3993.6f, adxl345_to_mg(out[0].x));
}

static void test_overrun_detected_and_cleared(void)
{
    int ov = 0;
    adxl345_init(&dev, bus, 16);
    for (int i = 0; i < 40; i++) fake_adxl345_push(&fake, (adxl345_sample_t){0, 0, 0});
    TEST_ASSERT_EQUAL(ADXL345_OK, adxl345_check_overrun(&dev, &ov));
    TEST_ASSERT_TRUE(ov);
    adxl345_check_overrun(&dev, &ov);
    TEST_ASSERT_FALSE(ov);
}

static void test_spi_command_byte_format(void)
{
    uint8_t buf[6];
    adxl345_init(&dev, bus, 16);
    uint32_t before = fake.bad_frames;
    adxl345_read_regs(&dev, ADXL345_REG_DATAX0, buf, 6);   /* must set MB bit */
    adxl345_read_regs(&dev, ADXL345_REG_DEVID, buf, 1);
    TEST_ASSERT_EQUAL_UINT32(before, fake.bad_frames);
    TEST_ASSERT_EQUAL(ADXL345_ERR_ARG, adxl345_read_regs(&dev, 0, buf, 9));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_init_configures_registers);
    RUN_TEST(test_init_rejects_wrong_device_id);
    RUN_TEST(test_init_reports_bus_failure);
    RUN_TEST(test_init_rejects_bad_watermark);
    RUN_TEST(test_read_fifo_returns_samples_in_order);
    RUN_TEST(test_read_fifo_respects_caller_buffer_size);
    RUN_TEST(test_negative_values_decode_correctly);
    RUN_TEST(test_overrun_detected_and_cleared);
    RUN_TEST(test_spi_command_byte_format);
    return UNITY_END();
}

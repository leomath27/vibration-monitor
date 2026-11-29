#include "unity.h"
#include "vibmon.h"
#include "adxl345.h"
#include "fake_adxl345.h"
#include <math.h>

static vibmon_t vm;
static const vibmon_alarm_cfg_t CFG = { 150.0f, 100.0f, 3 };

void setUp(void) { vibmon_init(&vm, CFG); }
void tearDown(void) {}

static void test_alarm_needs_consecutive_windows(void)
{
    TEST_ASSERT_EQUAL(0, vibmon_update_alarm(&vm, 200));
    TEST_ASSERT_EQUAL(0, vibmon_update_alarm(&vm, 200));
    TEST_ASSERT_EQUAL(0, vibmon_update_alarm(&vm, 50));    /* streak broken */
    TEST_ASSERT_EQUAL(0, vibmon_update_alarm(&vm, 200));
    TEST_ASSERT_EQUAL(0, vibmon_update_alarm(&vm, 200));
    TEST_ASSERT_EQUAL(1, vibmon_update_alarm(&vm, 200));
}

static void test_alarm_hysteresis(void)
{
    for (int i = 0; i < 3; i++) vibmon_update_alarm(&vm, 200);
    for (int i = 0; i < 10; i++) TEST_ASSERT_EQUAL(1, vibmon_update_alarm(&vm, 120)); /* between off and on */
    vibmon_update_alarm(&vm, 90);
    vibmon_update_alarm(&vm, 90);
    TEST_ASSERT_EQUAL(0, vibmon_update_alarm(&vm, 90));
}

static void test_window_emits_every_256_samples(void)
{
    vibmon_result_t r;
    int windows = 0;
    for (int i = 0; i < 256 * 4 + 10; i++) windows += vibmon_push(&vm, 1000.0f, &r);
    TEST_ASSERT_EQUAL(4, windows);
    TEST_ASSERT_EQUAL_UINT32(3, r.seq);
}

/* End to end: fake sensor -> driver -> pipeline, like the firmware does. */
static void test_end_to_end_with_fake_sensor(void)
{
    fake_adxl345_t fake;
    adxl345_t dev;
    adxl345_bus_t bus = { fake_adxl345_xfer, &fake };
    fake_adxl345_init(&fake);
    TEST_ASSERT_EQUAL(ADXL345_OK, adxl345_init(&dev, bus, 16));

    vibmon_result_t r = {0};
    int windows = 0;
    uint32_t t = 0;
    while (windows < 5) {
        for (int i = 0; i < 16; i++, t++) {                 /* one watermark's worth */
            float z_mg = 1000.0f + 250.0f * sinf(2.0f * 3.14159265f * 60.0f * (float)t / 800.0f);
            fake_adxl345_push(&fake, (adxl345_sample_t){0, 0, (int16_t)lrintf(z_mg / ADXL345_MG_PER_LSB)});
        }
        adxl345_sample_t buf[32];
        size_t n = 0;
        TEST_ASSERT_EQUAL(ADXL345_OK, adxl345_read_fifo(&dev, buf, 32, &n));
        TEST_ASSERT_EQUAL_size_t(16, n);
        for (size_t i = 0; i < n; i++) windows += vibmon_push(&vm, adxl345_to_mg(buf[i].z), &r);
    }
    TEST_ASSERT_FLOAT_WITHIN(1.0f, 60.0f, r.peak_hz);
    TEST_ASSERT_FLOAT_WITHIN(10.0f, 176.8f, r.rms_mg);      /* 250 / sqrt(2) */
    TEST_ASSERT_EQUAL(1, r.alarm);                          /* 3+ windows above 150 mg */
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_alarm_needs_consecutive_windows);
    RUN_TEST(test_alarm_hysteresis);
    RUN_TEST(test_window_emits_every_256_samples);
    RUN_TEST(test_end_to_end_with_fake_sensor);
    return UNITY_END();
}

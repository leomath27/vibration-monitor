#include "unity.h"
#include "dsp.h"
#include <math.h>

static dsp_ctx_t ctx;
static float x[DSP_N];
static const float FS = 800.0f;

void setUp(void) { dsp_init(&ctx); }
void tearDown(void) {}

static void make_sine(float amp, float hz, float dc)
{
    for (size_t i = 0; i < DSP_N; i++) x[i] = dc + amp * sinf(2.0f * 3.14159265f * hz * (float)i / FS);
}

static void test_fft_of_impulse_is_flat(void)
{
    for (size_t i = 0; i < DSP_N; i++) { ctx.re[i] = 0; ctx.im[i] = 0; }
    ctx.re[0] = 1.0f;
    dsp_fft(&ctx);
    for (size_t k = 0; k < DSP_N; k++) {
        TEST_ASSERT_FLOAT_WITHIN(1e-5f, 1.0f, ctx.re[k]);
        TEST_ASSERT_FLOAT_WITHIN(1e-5f, 0.0f, ctx.im[k]);
    }
}

static void test_fft_matches_naive_dft(void)
{
    float in[DSP_N];
    for (size_t i = 0; i < DSP_N; i++) in[i] = (float)((i * 37u) % 11u) - 5.0f;
    for (size_t i = 0; i < DSP_N; i++) { ctx.re[i] = in[i]; ctx.im[i] = 0; }
    dsp_fft(&ctx);
    for (size_t k = 0; k < DSP_N; k += 17) {
        double sr = 0, si = 0;
        for (size_t n = 0; n < DSP_N; n++) {
            double a = -2.0 * 3.14159265358979 * (double)k * (double)n / DSP_N;
            sr += in[n] * cos(a);
            si += in[n] * sin(a);
        }
        TEST_ASSERT_FLOAT_WITHIN(1e-2f, (float)sr, ctx.re[k]);
        TEST_ASSERT_FLOAT_WITHIN(1e-2f, (float)si, ctx.im[k]);
    }
}

static void test_rms_of_sine_is_amplitude_over_root2(void)
{
    make_sine(100.0f, 100.0f, 0.0f);   /* exactly 32 cycles in the window */
    TEST_ASSERT_FLOAT_WITHIN(0.1f, 70.71f, dsp_rms(x, DSP_N));
}

static void test_remove_mean(void)
{
    make_sine(10.0f, 100.0f, 1000.0f);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 1000.0f, dsp_remove_mean(x, DSP_N));
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.0f, dsp_remove_mean(x, DSP_N));
}

static void test_analyze_finds_frequency_amplitude_and_ignores_gravity(void)
{
    /* 1 g of gravity plus a 120 Hz, 200 mg vibration (not on a bin centre). */
    make_sine(200.0f, 120.0f, 1000.0f);
    dsp_result_t r = dsp_analyze(&ctx, x, FS, 10.0f);
    TEST_ASSERT_FLOAT_WITHIN(0.5f, 120.0f, r.peak_hz);         /* bin width is 3.125 Hz */
    TEST_ASSERT_FLOAT_WITHIN(200.0f * 0.03f, 200.0f, r.peak_amp);  /* within 3 % */
    TEST_ASSERT_FLOAT_WITHIN(2.0f, 141.4f, r.rms);
}

static void test_analyze_sweep_accuracy(void)
{
    for (float hz = 20.0f; hz < 380.0f; hz += 23.7f) {
        make_sine(50.0f, hz, 0.0f);
        dsp_result_t r = dsp_analyze(&ctx, x, FS, 10.0f);
        TEST_ASSERT_FLOAT_WITHIN(0.75f, hz, r.peak_hz);
        TEST_ASSERT_FLOAT_WITHIN(50.0f * 0.03f, 50.0f, r.peak_amp);
    }
}

static void test_analyze_picks_strongest_of_two_tones(void)
{
    for (size_t i = 0; i < DSP_N; i++)
        x[i] = 30.0f * sinf(2 * 3.14159265f * 50.0f * i / FS) + 90.0f * sinf(2 * 3.14159265f * 250.0f * i / FS);
    dsp_result_t r = dsp_analyze(&ctx, x, FS, 10.0f);
    TEST_ASSERT_FLOAT_WITHIN(1.0f, 250.0f, r.peak_hz);
}

static void test_min_hz_ignores_slow_motion(void)
{
    for (size_t i = 0; i < DSP_N; i++)
        x[i] = 500.0f * sinf(2 * 3.14159265f * 2.0f * i / FS) + 20.0f * sinf(2 * 3.14159265f * 150.0f * i / FS);
    dsp_result_t r = dsp_analyze(&ctx, x, FS, 10.0f);
    TEST_ASSERT_FLOAT_WITHIN(1.0f, 150.0f, r.peak_hz);
}

static void test_silence_gives_zero(void)
{
    for (size_t i = 0; i < DSP_N; i++) x[i] = 1000.0f;
    dsp_result_t r = dsp_analyze(&ctx, x, FS, 10.0f);
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, 0.0f, r.rms);
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, 0.0f, r.peak_amp);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_fft_of_impulse_is_flat);
    RUN_TEST(test_fft_matches_naive_dft);
    RUN_TEST(test_rms_of_sine_is_amplitude_over_root2);
    RUN_TEST(test_remove_mean);
    RUN_TEST(test_analyze_finds_frequency_amplitude_and_ignores_gravity);
    RUN_TEST(test_analyze_sweep_accuracy);
    RUN_TEST(test_analyze_picks_strongest_of_two_tones);
    RUN_TEST(test_min_hz_ignores_slow_motion);
    RUN_TEST(test_silence_gives_zero);
    return UNITY_END();
}

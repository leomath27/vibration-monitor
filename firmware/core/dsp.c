#include "dsp.h"
#include <math.h>

#define PI_F 3.14159265358979f

void dsp_init(dsp_ctx_t *c)
{
    for (size_t i = 0; i < DSP_N; i++) {
        c->hann[i] = 0.5f * (1.0f - cosf(2.0f * PI_F * (float)i / (float)DSP_N));
    }
    for (size_t k = 0; k < DSP_N / 2; k++) {
        c->cos_tab[k] = cosf(2.0f * PI_F * (float)k / (float)DSP_N);
        c->sin_tab[k] = sinf(2.0f * PI_F * (float)k / (float)DSP_N);
    }
}

float dsp_remove_mean(float *x, size_t n)
{
    float sum = 0.0f;
    for (size_t i = 0; i < n; i++) sum += x[i];
    float mean = sum / (float)n;
    for (size_t i = 0; i < n; i++) x[i] -= mean;
    return mean;
}

float dsp_rms(const float *x, size_t n)
{
    float acc = 0.0f;
    for (size_t i = 0; i < n; i++) acc += x[i] * x[i];
    return sqrtf(acc / (float)n);
}

/* Iterative radix-2 decimation-in-time FFT with precomputed twiddles. */
void dsp_fft(dsp_ctx_t *c)
{
    float *re = c->re, *im = c->im;
    for (size_t i = 1, j = 0; i < DSP_N; i++) {          /* bit-reversal permutation */
        size_t bit = DSP_N >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) {
            float t = re[i]; re[i] = re[j]; re[j] = t;
            t = im[i]; im[i] = im[j]; im[j] = t;
        }
    }
    for (size_t len = 2; len <= DSP_N; len <<= 1) {
        size_t half = len >> 1, step = DSP_N / len;
        for (size_t s = 0; s < DSP_N; s += len) {
            for (size_t k = 0; k < half; k++) {
                float wr = c->cos_tab[k * step], wi = -c->sin_tab[k * step];
                size_t a = s + k, b = a + half;
                float tr = re[b] * wr - im[b] * wi;
                float ti = re[b] * wi + im[b] * wr;
                re[b] = re[a] - tr; im[b] = im[a] - ti;
                re[a] += tr;        im[a] += ti;
            }
        }
    }
}

dsp_result_t dsp_analyze(dsp_ctx_t *c, const float *x, float fs, float min_hz)
{
    dsp_result_t r = {0};
    float mean = 0.0f;
    for (size_t i = 0; i < DSP_N; i++) mean += x[i];
    mean /= (float)DSP_N;

    float acc = 0.0f;
    for (size_t i = 0; i < DSP_N; i++) {
        float v = x[i] - mean;
        acc += v * v;
        c->re[i] = v * c->hann[i];
        c->im[i] = 0.0f;
    }
    r.rms = sqrtf(acc / (float)DSP_N);

    dsp_fft(c);

    const float bin_hz = fs / (float)DSP_N;
    size_t k0 = (size_t)ceilf(min_hz / bin_hz);
    if (k0 < 1) k0 = 1;
    size_t best = k0;
    float best_mag = -1.0f;
    for (size_t k = k0; k < DSP_N / 2; k++) {               /* store |X|^2 in re[] */
        float m = c->re[k] * c->re[k] + c->im[k] * c->im[k];
        c->re[k] = m;
        if (m > best_mag) { best_mag = m; best = k; }
    }
    if (best_mag <= 0.0f) return r;

    /* Parabolic interpolation on log magnitude for sub-bin frequency accuracy. */
    float delta = 0.0f;
    if (best > k0 && best + 1 < DSP_N / 2) {
        float a = logf(sqrtf(c->re[best - 1]) + 1e-12f);
        float b = logf(sqrtf(c->re[best]) + 1e-12f);
        float g = logf(sqrtf(c->re[best + 1]) + 1e-12f);
        float den = a - 2.0f * b + g;
        if (den != 0.0f) delta = 0.5f * (a - g) / den;
    }
    r.peak_hz = ((float)best + delta) * bin_hz;
    /* Hann coherent gain is 0.5, so a sine of amplitude A gives |X| = A*N/4.
     * When the tone falls between bins, divide by the Hann response at the
     * offset (scalloping correction) to recover the true amplitude. */
    float w = 1.0f;
    if (fabsf(delta) > 1e-4f) {
        float pd = PI_F * delta;
        w = (sinf(pd) / pd) / (1.0f - delta * delta);
    }
    r.peak_amp = 4.0f * sqrtf(best_mag) / (float)DSP_N / w;
    return r;
}

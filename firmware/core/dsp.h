/* Small, allocation-free DSP helpers for the vibration pipeline. */
#ifndef DSP_H
#define DSP_H

#include <stddef.h>

#define DSP_N 256u   /* FFT length (power of two) */

typedef struct {
    float re[DSP_N];
    float im[DSP_N];
    float hann[DSP_N];
    float cos_tab[DSP_N / 2];
    float sin_tab[DSP_N / 2];
} dsp_ctx_t;

typedef struct {
    float rms;        /* RMS after DC removal, same unit as the input */
    float peak_hz;    /* dominant frequency, parabolic-interpolated */
    float peak_amp;   /* sine amplitude at the peak, same unit as the input */
} dsp_result_t;

void  dsp_init(dsp_ctx_t *c);
float dsp_remove_mean(float *x, size_t n);           /* returns the removed mean */
float dsp_rms(const float *x, size_t n);
void  dsp_fft(dsp_ctx_t *c);                          /* in place on c->re / c->im */
/* Full analysis of DSP_N samples taken at fs Hz. Peaks below min_hz are ignored. */
dsp_result_t dsp_analyze(dsp_ctx_t *c, const float *x, float fs, float min_hz);

#endif

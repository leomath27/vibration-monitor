/* Vibration-monitoring pipeline: samples in, one result per window out.
 * Pure C with no RTOS or hardware calls, so it is unit-tested on the host
 * and runs unchanged inside the FreeRTOS DSP task. */
#ifndef VIBMON_H
#define VIBMON_H

#include <stdint.h>
#include "dsp.h"

#define VIBMON_FS_HZ       800.0f   /* ADXL345 output data rate */
#define VIBMON_MIN_HZ      10.0f    /* ignore tilt / handling motion below this */

typedef struct {
    float on_mg;       /* RMS that counts as "high" */
    float off_mg;      /* RMS that counts as "back to normal" (hysteresis) */
    uint8_t count;     /* consecutive windows needed to change state */
} vibmon_alarm_cfg_t;

typedef struct {
    float rms_mg;
    float peak_hz;
    float peak_mg;
    uint8_t alarm;
    uint32_t seq;
} vibmon_result_t;

typedef struct {
    dsp_ctx_t dsp;
    float window[DSP_N];
    uint32_t fill;
    uint32_t seq;
    vibmon_alarm_cfg_t cfg;
    uint8_t alarm;
    uint8_t streak;
} vibmon_t;

void vibmon_init(vibmon_t *v, vibmon_alarm_cfg_t cfg);
/* Adds one sample (mg). Returns 1 and fills *out when a window completes. */
int vibmon_push(vibmon_t *v, float sample_mg, vibmon_result_t *out);
/* Alarm state machine, exposed for testing. Returns the new alarm state. */
uint8_t vibmon_update_alarm(vibmon_t *v, float rms_mg);

#endif

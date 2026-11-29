#include "vibmon.h"
#include <string.h>

void vibmon_init(vibmon_t *v, vibmon_alarm_cfg_t cfg)
{
    memset(v, 0, sizeof *v);
    v->cfg = cfg;
    dsp_init(&v->dsp);
}

uint8_t vibmon_update_alarm(vibmon_t *v, float rms_mg)
{
    int crossing = v->alarm ? (rms_mg < v->cfg.off_mg) : (rms_mg > v->cfg.on_mg);
    if (crossing) {
        if (++v->streak >= v->cfg.count) {
            v->alarm = !v->alarm;
            v->streak = 0;
        }
    } else {
        v->streak = 0;
    }
    return v->alarm;
}

int vibmon_push(vibmon_t *v, float sample_mg, vibmon_result_t *out)
{
    v->window[v->fill++] = sample_mg;
    if (v->fill < DSP_N) {
        return 0;
    }
    v->fill = 0;
    dsp_result_t r = dsp_analyze(&v->dsp, v->window, VIBMON_FS_HZ, VIBMON_MIN_HZ);
    out->rms_mg = r.rms;
    out->peak_hz = r.peak_hz;
    out->peak_mg = r.peak_amp;
    out->alarm = vibmon_update_alarm(v, r.rms);
    out->seq = v->seq++;
    return 1;
}

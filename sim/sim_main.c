/* Software-in-the-loop simulator.
 * Runs the real driver, pipeline and protocol code against the fake ADXL345,
 * feeding it a scripted vibration profile, and writes the same framed
 * telemetry the board sends over UART. Lets the host tools and tests run
 * without hardware:   ./build/sim | python3 -m vibmon_host --stdin        */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <time.h>
#include "adxl345.h"
#include "fake_adxl345.h"
#include "vibmon.h"
#include "protocol.h"

typedef struct { float t_end, hz, amp_mg; } segment_t;

/* Default profile: idle, machine starts (alarm), machine stops (alarm clears). */
static const segment_t DEFAULT_PROFILE[] = {
    { 2.0f,  60.0f,  20.0f },
    { 6.0f, 120.0f, 300.0f },
    { 9.0f,  45.0f,  30.0f },
};

static float noise(unsigned *seed)   /* uniform in [-1, 1] */
{
    *seed = *seed * 1103515245u + 12345u;
    return (float)((*seed >> 8) & 0xFFFF) / 32768.0f - 1.0f;
}

static uint32_t now_us(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint32_t)(ts.tv_sec * 1000000u + ts.tv_nsec / 1000u);
}

int main(int argc, char **argv)
{
    int text = 0;
    segment_t custom = { 0 };
    const segment_t *profile = DEFAULT_PROFILE;
    size_t nseg = sizeof DEFAULT_PROFILE / sizeof DEFAULT_PROFILE[0];

    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--text")) text = 1;
        else if (!strcmp(argv[i], "--tone") && i + 3 < argc) {
            custom.hz = strtof(argv[++i], NULL);
            custom.amp_mg = strtof(argv[++i], NULL);
            custom.t_end = strtof(argv[++i], NULL);
            profile = &custom; nseg = 1;
        } else {
            fprintf(stderr, "usage: %s [--text] [--tone HZ AMP_MG SECONDS]\n", argv[0]);
            return 2;
        }
    }

    fake_adxl345_t fake;
    adxl345_t dev;
    fake_adxl345_init(&fake);
    if (adxl345_init(&dev, (adxl345_bus_t){ fake_adxl345_xfer, &fake }, 16) != ADXL345_OK) {
        fprintf(stderr, "sensor init failed\n");
        return 1;
    }

    static vibmon_t vm;
    vibmon_init(&vm, (vibmon_alarm_cfg_t){ 150.0f, 100.0f, 3 });

    unsigned seed = 1;
    uint32_t sample = 0, samples_read = 0;
    float duration = profile[nseg - 1].t_end, phase = 0.0f;
    size_t seg = 0;
    uint8_t frame[PROTO_MAX_FRAME];

    while ((float)sample / VIBMON_FS_HZ < duration) {
        for (int i = 0; i < 16; i++, sample++) {
            float t = (float)sample / VIBMON_FS_HZ;
            while (seg + 1 < nseg && t >= profile[seg].t_end) seg++;
            phase += 2.0f * 3.14159265f * profile[seg].hz / VIBMON_FS_HZ;
            float z = 1000.0f + profile[seg].amp_mg * sinf(phase) + 8.0f * noise(&seed);
            fake_adxl345_push(&fake, (adxl345_sample_t){ 0, 0, (int16_t)lrintf(z / ADXL345_MG_PER_LSB) });
        }
        adxl345_sample_t buf[ADXL345_FIFO_DEPTH];
        size_t n = 0;
        adxl345_read_fifo(&dev, buf, ADXL345_FIFO_DEPTH, &n);
        samples_read += (uint32_t)n;

        for (size_t i = 0; i < n; i++) {
            vibmon_result_t r;
            uint32_t t0 = now_us();
            if (!vibmon_push(&vm, adxl345_to_mg(buf[i].z), &r)) continue;
            msg_result_t m = { r.seq, r.rms_mg, r.peak_hz, r.peak_mg, r.alarm, now_us() - t0 };
            if (text) {
                printf("t=%5.2fs seq=%3u rms=%7.1f mg peak=%6.1f Hz (%6.1f mg) alarm=%u\n",
                       (float)sample / VIBMON_FS_HZ, m.seq, m.rms_mg, m.peak_hz, m.peak_mg, m.alarm);
            } else {
                fwrite(frame, 1, proto_encode_result(&m, frame, sizeof frame), stdout);
            }
        }
        if (sample % 800 == 0 && !text) {          /* 1 Hz status, like the firmware */
            msg_status_t s = { sample * 1000u / 800u, 0, samples_read, 0, 0 };
            fwrite(frame, 1, proto_encode_status(&s, frame, sizeof frame), stdout);
        }
    }
    return 0;
}

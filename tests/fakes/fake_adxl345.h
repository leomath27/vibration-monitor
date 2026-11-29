/* Behavioural model of the ADXL345 SPI interface for host tests and the
 * software-in-the-loop simulator: register file, 32-entry FIFO in stream
 * mode (oldest sample overwritten on overflow), overrun flag, fault injection. */
#ifndef FAKE_ADXL345_H
#define FAKE_ADXL345_H

#include <stdint.h>
#include <stddef.h>
#include "adxl345.h"

typedef struct {
    uint8_t regs[64];
    adxl345_sample_t fifo[ADXL345_FIFO_DEPTH];
    size_t head, count;
    int overrun;
    int fail_bus;          /* nonzero: every transfer fails */
    uint32_t transfers;
    uint32_t bad_frames;   /* transfers that violated the SPI framing rules */
} fake_adxl345_t;

void fake_adxl345_init(fake_adxl345_t *f);
void fake_adxl345_push(fake_adxl345_t *f, adxl345_sample_t s);
int  fake_adxl345_xfer(void *ctx, const uint8_t *tx, uint8_t *rx, size_t len);

#endif

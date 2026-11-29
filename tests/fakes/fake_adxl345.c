#include "fake_adxl345.h"
#include <string.h>

void fake_adxl345_init(fake_adxl345_t *f)
{
    memset(f, 0, sizeof *f);
    f->regs[ADXL345_REG_DEVID] = ADXL345_DEVID;
    f->regs[ADXL345_REG_BW_RATE] = 0x0A;   /* datasheet reset values */
}

void fake_adxl345_push(fake_adxl345_t *f, adxl345_sample_t s)
{
    if (f->count == ADXL345_FIFO_DEPTH) {          /* stream mode: drop oldest */
        f->head = (f->head + 1) % ADXL345_FIFO_DEPTH;
        f->count--;
        f->overrun = 1;
    }
    f->fifo[(f->head + f->count) % ADXL345_FIFO_DEPTH] = s;
    f->count++;
}

static uint8_t read_reg(fake_adxl345_t *f, uint8_t reg, adxl345_sample_t *cur)
{
    if (reg >= ADXL345_REG_DATAX0 && reg <= ADXL345_REG_DATAX0 + 5) {
        uint16_t v[3] = { (uint16_t)cur->x, (uint16_t)cur->y, (uint16_t)cur->z };
        unsigned off = reg - ADXL345_REG_DATAX0;
        uint16_t w = v[off / 2];
        return (off & 1u) ? (uint8_t)(w >> 8) : (uint8_t)w;
    }
    switch (reg) {
    case ADXL345_REG_FIFO_STATUS:
        return (uint8_t)(f->count & 0x3Fu);
    case ADXL345_REG_INT_SOURCE: {
        uint8_t wm = (uint8_t)(f->regs[ADXL345_REG_FIFO_CTL] & 0x1Fu);
        uint8_t v = (uint8_t)((f->count >= wm && wm ? ADXL345_INT_WATERMARK : 0) |
                              (f->overrun ? ADXL345_INT_OVERRUN : 0));
        f->overrun = 0;                             /* cleared by reading */
        return v;
    }
    default:
        return f->regs[reg & 0x3Fu];
    }
}

int fake_adxl345_xfer(void *ctx, const uint8_t *tx, uint8_t *rx, size_t len)
{
    fake_adxl345_t *f = ctx;
    f->transfers++;
    if (f->fail_bus) return -1;
    if (len < 2) { f->bad_frames++; return -1; }

    uint8_t cmd = tx[0];
    uint8_t reg = cmd & 0x3Fu;
    int is_read = (cmd & ADXL345_SPI_READ) != 0;
    int multi = (cmd & ADXL345_SPI_MB) != 0;
    if (len > 2 && !multi) f->bad_frames++;        /* real part would repeat one register */

    rx[0] = 0;
    if (is_read) {
        adxl345_sample_t cur = {0};
        int data_burst = reg >= ADXL345_REG_DATAX0 && reg <= ADXL345_REG_DATAX0 + 5;
        if (data_burst && f->count) cur = f->fifo[f->head];
        for (size_t i = 1; i < len; i++) {
            rx[i] = read_reg(f, (uint8_t)(reg + (multi ? i - 1 : 0)), &cur);
        }
        if (data_burst && f->count) {               /* CS rising pops one entry */
            f->head = (f->head + 1) % ADXL345_FIFO_DEPTH;
            f->count--;
        }
    } else {
        for (size_t i = 1; i < len; i++) {
            f->regs[(reg + (multi ? i - 1 : 0)) & 0x3Fu] = tx[i];
            rx[i] = 0;
        }
    }
    return 0;
}

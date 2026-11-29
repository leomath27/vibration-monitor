/* ADXL345 3-axis accelerometer driver (Analog Devices), SPI, portable.
 * The driver never touches hardware directly: it talks through adxl345_bus_t,
 * so the same code runs on the STM32 and against a fake device in host tests. */
#ifndef ADXL345_H
#define ADXL345_H

#include <stdint.h>
#include <stddef.h>

/* Registers used by this driver (ADXL345 datasheet, Rev. G, Table 19) */
#define ADXL345_REG_DEVID        0x00u
#define ADXL345_REG_BW_RATE      0x2Cu
#define ADXL345_REG_POWER_CTL    0x2Du
#define ADXL345_REG_INT_ENABLE   0x2Eu
#define ADXL345_REG_INT_MAP      0x2Fu
#define ADXL345_REG_INT_SOURCE   0x30u
#define ADXL345_REG_DATA_FORMAT  0x31u
#define ADXL345_REG_DATAX0       0x32u
#define ADXL345_REG_FIFO_CTL     0x38u
#define ADXL345_REG_FIFO_STATUS  0x39u

#define ADXL345_DEVID            0xE5u
#define ADXL345_SPI_READ         0x80u
#define ADXL345_SPI_MB           0x40u   /* multi-byte (auto-increment) */

#define ADXL345_RATE_800HZ       0x0Du
#define ADXL345_MEASURE          0x08u
#define ADXL345_INT_WATERMARK    0x02u
#define ADXL345_INT_OVERRUN      0x01u
#define ADXL345_FULL_RES         0x08u
#define ADXL345_RANGE_4G         0x01u
#define ADXL345_FIFO_STREAM      0x80u
#define ADXL345_FIFO_DEPTH       32u

#define ADXL345_MG_PER_LSB       3.9f    /* full-resolution mode */

typedef enum {
    ADXL345_OK = 0,
    ADXL345_ERR_BUS,
    ADXL345_ERR_DEVID,
    ADXL345_ERR_ARG,
} adxl345_status_t;

/* Full-duplex transfer with chip-select held low for the whole transfer.
 * Returns 0 on success. */
typedef int (*adxl345_xfer_fn)(void *ctx, const uint8_t *tx, uint8_t *rx, size_t len);

typedef struct {
    adxl345_xfer_fn xfer;
    void *ctx;
} adxl345_bus_t;

typedef struct {
    int16_t x, y, z;   /* raw counts, 3.9 mg/LSB */
} adxl345_sample_t;

typedef struct {
    adxl345_bus_t bus;
    uint8_t watermark;
} adxl345_t;

adxl345_status_t adxl345_write_reg(adxl345_t *dev, uint8_t reg, uint8_t val);
adxl345_status_t adxl345_read_regs(adxl345_t *dev, uint8_t reg, uint8_t *out, size_t n);

/* Checks DEVID, configures 800 Hz, +/-4 g full-res, FIFO stream mode with a
 * watermark interrupt on INT1 (active high), then starts measuring. */
adxl345_status_t adxl345_init(adxl345_t *dev, adxl345_bus_t bus, uint8_t watermark);

/* Drains up to max samples from the FIFO. *count gets the number read. */
adxl345_status_t adxl345_read_fifo(adxl345_t *dev, adxl345_sample_t *out,
                                   size_t max, size_t *count);

/* Reads and clears INT_SOURCE; sets *overrun if the FIFO overflowed. */
adxl345_status_t adxl345_check_overrun(adxl345_t *dev, int *overrun);

static inline float adxl345_to_mg(int16_t raw) { return (float)raw * ADXL345_MG_PER_LSB; }

#endif

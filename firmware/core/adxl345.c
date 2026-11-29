#include "adxl345.h"

adxl345_status_t adxl345_write_reg(adxl345_t *dev, uint8_t reg, uint8_t val)
{
    uint8_t tx[2] = { (uint8_t)(reg & 0x3Fu), val };
    uint8_t rx[2];
    return dev->bus.xfer(dev->bus.ctx, tx, rx, 2) == 0 ? ADXL345_OK : ADXL345_ERR_BUS;
}

adxl345_status_t adxl345_read_regs(adxl345_t *dev, uint8_t reg, uint8_t *out, size_t n)
{
    uint8_t tx[1 + 8] = {0};
    uint8_t rx[1 + 8];
    if (n == 0 || n > 8) {
        return ADXL345_ERR_ARG;
    }
    tx[0] = (uint8_t)((reg & 0x3Fu) | ADXL345_SPI_READ | (n > 1 ? ADXL345_SPI_MB : 0u));
    if (dev->bus.xfer(dev->bus.ctx, tx, rx, n + 1) != 0) {
        return ADXL345_ERR_BUS;
    }
    for (size_t i = 0; i < n; i++) {
        out[i] = rx[i + 1];
    }
    return ADXL345_OK;
}

adxl345_status_t adxl345_init(adxl345_t *dev, adxl345_bus_t bus, uint8_t watermark)
{
    uint8_t id = 0;
    if (dev == NULL || bus.xfer == NULL || watermark == 0 || watermark >= ADXL345_FIFO_DEPTH) {
        return ADXL345_ERR_ARG;
    }
    dev->bus = bus;
    dev->watermark = watermark;

    if (adxl345_read_regs(dev, ADXL345_REG_DEVID, &id, 1) != ADXL345_OK) {
        return ADXL345_ERR_BUS;
    }
    if (id != ADXL345_DEVID) {
        return ADXL345_ERR_DEVID;
    }

    const uint8_t cfg[][2] = {
        { ADXL345_REG_POWER_CTL,   0x00u },                       /* standby while configuring */
        { ADXL345_REG_BW_RATE,     ADXL345_RATE_800HZ },
        { ADXL345_REG_DATA_FORMAT, ADXL345_FULL_RES | ADXL345_RANGE_4G },
        { ADXL345_REG_FIFO_CTL,    (uint8_t)(ADXL345_FIFO_STREAM | watermark) },
        { ADXL345_REG_INT_MAP,     0x00u },                       /* everything on INT1 */
        { ADXL345_REG_INT_ENABLE,  ADXL345_INT_WATERMARK },
        { ADXL345_REG_POWER_CTL,   ADXL345_MEASURE },
    };
    for (size_t i = 0; i < sizeof cfg / sizeof cfg[0]; i++) {
        if (adxl345_write_reg(dev, cfg[i][0], cfg[i][1]) != ADXL345_OK) {
            return ADXL345_ERR_BUS;
        }
    }
    return ADXL345_OK;
}

adxl345_status_t adxl345_read_fifo(adxl345_t *dev, adxl345_sample_t *out,
                                   size_t max, size_t *count)
{
    uint8_t status = 0;
    *count = 0;
    if (adxl345_read_regs(dev, ADXL345_REG_FIFO_STATUS, &status, 1) != ADXL345_OK) {
        return ADXL345_ERR_BUS;
    }
    size_t entries = status & 0x3Fu;
    if (entries > max) {
        entries = max;
    }
    for (size_t i = 0; i < entries; i++) {
        uint8_t raw[6];
        /* One 6-byte burst pops exactly one FIFO entry. */
        if (adxl345_read_regs(dev, ADXL345_REG_DATAX0, raw, sizeof raw) != ADXL345_OK) {
            return ADXL345_ERR_BUS;
        }
        out[i].x = (int16_t)((uint16_t)raw[0] | ((uint16_t)raw[1] << 8));
        out[i].y = (int16_t)((uint16_t)raw[2] | ((uint16_t)raw[3] << 8));
        out[i].z = (int16_t)((uint16_t)raw[4] | ((uint16_t)raw[5] << 8));
        (*count)++;
    }
    return ADXL345_OK;
}

adxl345_status_t adxl345_check_overrun(adxl345_t *dev, int *overrun)
{
    uint8_t src = 0;
    if (adxl345_read_regs(dev, ADXL345_REG_INT_SOURCE, &src, 1) != ADXL345_OK) {
        return ADXL345_ERR_BUS;
    }
    *overrun = (src & ADXL345_INT_OVERRUN) != 0;
    return ADXL345_OK;
}

#ifndef CRC16_H
#define CRC16_H
#include <stdint.h>
#include <stddef.h>
/* CRC-16/CCITT-FALSE: poly 0x1021, init 0xFFFF. crc16("123456789") == 0x29B1 */
uint16_t crc16_update(uint16_t crc, const uint8_t *data, size_t len);
static inline uint16_t crc16(const uint8_t *data, size_t len) { return crc16_update(0xFFFFu, data, len); }
#endif

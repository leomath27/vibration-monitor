/* NUCLEO-F446RE board support: clocks, pins and register-level drivers.
 *
 *  ADXL345 (SPI2, mode 3)      NUCLEO pin        Header pin
 *    SCL/SCLK  -> PB13 (AF5)   CN10-30
 *    SDO       -> PB14 (AF5)   CN10-28
 *    SDA/SDI   -> PB15 (AF5)   CN10-26
 *    CS        -> PB12 (GPIO)  CN10-16
 *    INT1      -> PB0  (EXTI0) CN8-4             A3
 *    VCC 3V3, GND
 *  USART2 PA2/PA3 -> ST-LINK virtual COM port, 115200 8N1
 *  LD2 (green LED) PA5 = vibration alarm                                     */
#ifndef BOARD_H
#define BOARD_H

#include <stdint.h>
#include <stddef.h>
#include "stm32f4xx.h"

#define SYSCLK_HZ   84000000u
#define APB1_HZ     42000000u
#define UART_BAUD   115200u

void clock_init(void);              /* HSI 16 MHz -> PLL -> 84 MHz */
void led_init(void);
void led_set(int on);
void cycle_counter_init(void);      /* DWT CYCCNT: profiling + FreeRTOS run-time stats */
static inline uint32_t cycles_now(void) { return DWT->CYCCNT; }

void spi2_init(void);
/* adxl345_xfer_fn: full-duplex, CS low for the whole transfer. */
int  spi2_xfer(void *ctx, const uint8_t *tx, uint8_t *rx, size_t len);

void sensor_irq_init(void);         /* PB0 rising edge -> EXTI0 */
void sensor_irq_handler(void);      /* implemented by the application */

void uart2_init(void);
/* Starts a DMA transfer. Calls uart2_tx_done_isr() from the DMA interrupt. */
void uart2_write_dma(const uint8_t *buf, size_t len);
void uart2_tx_done_isr(void);       /* implemented by the application */
void uart2_write_blocking(const uint8_t *buf, size_t len);

#endif

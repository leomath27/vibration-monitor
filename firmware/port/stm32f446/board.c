#include "board.h"

uint32_t SystemCoreClock = 16000000u;

void SystemInit(void) {}   /* referenced by CMSIS; real setup is clock_init() */

void clock_init(void)
{
    RCC->APB1ENR |= RCC_APB1ENR_PWREN;
    PWR->CR |= PWR_CR_VOS;                                   /* scale 1 */

    /* 84 MHz needs 2 wait states at 3.3 V; enable prefetch and caches. */
    FLASH->ACR = FLASH_ACR_LATENCY_2WS | FLASH_ACR_PRFTEN | FLASH_ACR_ICEN | FLASH_ACR_DCEN;

    /* PLL: HSI 16 MHz / M16 = 1 MHz, * N336 = 336 MHz, / P4 = 84 MHz, / Q7 = 48 MHz */
    RCC->PLLCFGR = (16u << RCC_PLLCFGR_PLLM_Pos) | (336u << RCC_PLLCFGR_PLLN_Pos) |
                   (1u << RCC_PLLCFGR_PLLP_Pos) | RCC_PLLCFGR_PLLSRC_HSI |
                   (7u << RCC_PLLCFGR_PLLQ_Pos) | (2u << RCC_PLLCFGR_PLLR_Pos);
    RCC->CR |= RCC_CR_PLLON;
    while (!(RCC->CR & RCC_CR_PLLRDY)) {}

    RCC->CFGR = RCC_CFGR_HPRE_DIV1 | RCC_CFGR_PPRE1_DIV2 | RCC_CFGR_PPRE2_DIV1 | RCC_CFGR_SW_PLL;
    while ((RCC->CFGR & RCC_CFGR_SWS) != RCC_CFGR_SWS_PLL) {}
    SystemCoreClock = SYSCLK_HZ;
}

void cycle_counter_init(void)
{
    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
    DWT->CYCCNT = 0;
    DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
}

/* ---- GPIO helpers ------------------------------------------------------ */
static void gpio_mode(GPIO_TypeDef *p, unsigned pin, unsigned mode)
{
    p->MODER = (p->MODER & ~(3u << (pin * 2))) | (mode << (pin * 2));
}
static void gpio_af(GPIO_TypeDef *p, unsigned pin, unsigned af)
{
    volatile uint32_t *r = &p->AFR[pin >> 3];
    unsigned sh = (pin & 7u) * 4u;
    *r = (*r & ~(0xFu << sh)) | (af << sh);
    gpio_mode(p, pin, 2u);
    p->OSPEEDR |= 2u << (pin * 2);                           /* fast */
}

void led_init(void)
{
    RCC->AHB1ENR |= RCC_AHB1ENR_GPIOAEN;
    gpio_mode(GPIOA, 5, 1u);
}
void led_set(int on) { GPIOA->BSRR = on ? GPIO_BSRR_BS5 : GPIO_BSRR_BR5; }

/* ---- SPI2 (ADXL345) ---------------------------------------------------- */
#define CS_LOW()  (GPIOB->BSRR = GPIO_BSRR_BR12)
#define CS_HIGH() (GPIOB->BSRR = GPIO_BSRR_BS12)

void spi2_init(void)
{
    RCC->AHB1ENR |= RCC_AHB1ENR_GPIOBEN;
    RCC->APB1ENR |= RCC_APB1ENR_SPI2EN;
    gpio_af(GPIOB, 13, 5u);
    gpio_af(GPIOB, 14, 5u);
    gpio_af(GPIOB, 15, 5u);
    CS_HIGH();
    gpio_mode(GPIOB, 12, 1u);

    /* Master, mode 3 (CPOL=1, CPHA=1), 42 MHz / 16 = 2.6 MHz (ADXL345 max 5 MHz),
     * software slave management, MSB first, 8-bit frames. */
    SPI2->CR1 = SPI_CR1_MSTR | SPI_CR1_CPOL | SPI_CR1_CPHA | (3u << SPI_CR1_BR_Pos) |
                SPI_CR1_SSM | SPI_CR1_SSI;
    SPI2->CR1 |= SPI_CR1_SPE;
}

int spi2_xfer(void *ctx, const uint8_t *tx, uint8_t *rx, size_t len)
{
    (void)ctx;
    CS_LOW();
    for (size_t i = 0; i < len; i++) {
        uint32_t guard = 100000u;
        while (!(SPI2->SR & SPI_SR_TXE)) { if (!--guard) { CS_HIGH(); return -1; } }
        *(volatile uint8_t *)&SPI2->DR = tx[i];
        guard = 100000u;
        while (!(SPI2->SR & SPI_SR_RXNE)) { if (!--guard) { CS_HIGH(); return -1; } }
        rx[i] = *(volatile uint8_t *)&SPI2->DR;
    }
    while (SPI2->SR & SPI_SR_BSY) {}
    CS_HIGH();
    return 0;
}

/* ---- ADXL345 INT1 on PB0 / EXTI0 --------------------------------------- */
void sensor_irq_init(void)
{
    RCC->APB2ENR |= RCC_APB2ENR_SYSCFGEN;
    gpio_mode(GPIOB, 0, 0u);                                 /* input */
    SYSCFG->EXTICR[0] = (SYSCFG->EXTICR[0] & ~SYSCFG_EXTICR1_EXTI0) | SYSCFG_EXTICR1_EXTI0_PB;
    EXTI->RTSR |= EXTI_RTSR_TR0;
    EXTI->PR = EXTI_PR_PR0;
    EXTI->IMR |= EXTI_IMR_MR0;
    /* Must be numerically >= configMAX_SYSCALL_INTERRUPT_PRIORITY (5) to use FreeRTOS FromISR APIs. */
    NVIC_SetPriority(EXTI0_IRQn, 6);
    NVIC_EnableIRQ(EXTI0_IRQn);
}

void EXTI0_IRQHandler(void)
{
    EXTI->PR = EXTI_PR_PR0;
    sensor_irq_handler();
}

/* ---- USART2 TX with DMA1 Stream6 Channel4 ------------------------------ */
void uart2_init(void)
{
    RCC->AHB1ENR |= RCC_AHB1ENR_GPIOAEN | RCC_AHB1ENR_DMA1EN;
    RCC->APB1ENR |= RCC_APB1ENR_USART2EN;
    gpio_af(GPIOA, 2, 7u);
    gpio_af(GPIOA, 3, 7u);

    USART2->BRR = (APB1_HZ + UART_BAUD / 2u) / UART_BAUD;   /* 16x oversampling */
    USART2->CR3 = USART_CR3_DMAT;
    USART2->CR1 = USART_CR1_TE | USART_CR1_RE | USART_CR1_UE;

    DMA1_Stream6->CR = 0;
    while (DMA1_Stream6->CR & DMA_SxCR_EN) {}
    DMA1_Stream6->PAR = (uint32_t)&USART2->DR;
    DMA1_Stream6->CR = (4u << DMA_SxCR_CHSEL_Pos) | DMA_SxCR_MINC |
                       (1u << DMA_SxCR_DIR_Pos) | DMA_SxCR_TCIE | DMA_SxCR_TEIE;
    NVIC_SetPriority(DMA1_Stream6_IRQn, 7);
    NVIC_EnableIRQ(DMA1_Stream6_IRQn);
}

#define DMA_S6_FLAGS (DMA_HIFCR_CTCIF6 | DMA_HIFCR_CHTIF6 | DMA_HIFCR_CTEIF6 | \
                      DMA_HIFCR_CDMEIF6 | DMA_HIFCR_CFEIF6)

void uart2_write_dma(const uint8_t *buf, size_t len)
{
    DMA1->HIFCR = DMA_S6_FLAGS;
    DMA1_Stream6->M0AR = (uint32_t)buf;
    DMA1_Stream6->NDTR = (uint32_t)len;
    USART2->SR &= ~USART_SR_TC;
    DMA1_Stream6->CR |= DMA_SxCR_EN;
}

void DMA1_Stream6_IRQHandler(void)
{
    DMA1->HIFCR = DMA_S6_FLAGS;
    uart2_tx_done_isr();
}

void uart2_write_blocking(const uint8_t *buf, size_t len)
{
    for (size_t i = 0; i < len; i++) {
        while (!(USART2->SR & USART_SR_TXE)) {}
        USART2->DR = buf[i];
    }
    while (!(USART2->SR & USART_SR_TC)) {}
}

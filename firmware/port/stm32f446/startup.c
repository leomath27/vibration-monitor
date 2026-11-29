/* Minimal startup and vector table for the STM32F446RE (Cortex-M4F). */
#include <stdint.h>
#include "stm32f4xx.h"

extern uint32_t _sidata, _sdata, _edata, _sbss, _ebss, _estack;
extern int main(void);
extern void __libc_init_array(void);

void Reset_Handler(void);
void Default_Handler(void);
void HardFault_Handler(void);

#define WEAK_ALIAS __attribute__((weak, alias("Default_Handler")))
void NMI_Handler(void) WEAK_ALIAS;
void MemManage_Handler(void) WEAK_ALIAS;
void BusFault_Handler(void) WEAK_ALIAS;
void UsageFault_Handler(void) WEAK_ALIAS;
void SVC_Handler(void) WEAK_ALIAS;
void DebugMon_Handler(void) WEAK_ALIAS;
void PendSV_Handler(void) WEAK_ALIAS;
void SysTick_Handler(void) WEAK_ALIAS;
void EXTI0_IRQHandler(void) WEAK_ALIAS;
void DMA1_Stream6_IRQHandler(void) WEAK_ALIAS;

#define NUM_IRQS 97u

__attribute__((section(".isr_vector"), used))
void (*const g_vectors[16 + NUM_IRQS])(void) = {
    [0]  = (void (*)(void))(&_estack),
    [1]  = Reset_Handler,
    [2]  = NMI_Handler,
    [3]  = HardFault_Handler,
    [4]  = MemManage_Handler,
    [5]  = BusFault_Handler,
    [6]  = UsageFault_Handler,
    [11] = SVC_Handler,
    [12] = DebugMon_Handler,
    [14] = PendSV_Handler,
    [15] = SysTick_Handler,
    [16 + EXTI0_IRQn]        = EXTI0_IRQHandler,
    [16 + DMA1_Stream6_IRQn] = DMA1_Stream6_IRQHandler,
};

void Reset_Handler(void)
{
    uint32_t *src = &_sidata, *dst = &_sdata;
    while (dst < &_edata) *dst++ = *src++;
    for (dst = &_sbss; dst < &_ebss;) *dst++ = 0;

    SCB->CPACR |= (0xFu << 20);                 /* enable the FPU (CP10/CP11) */
    __DSB(); __ISB();

    __libc_init_array();
    main();
    for (;;) {}
}

void Default_Handler(void)
{
    for (;;) {}                                  /* unexpected interrupt: halt for the debugger */
}

void HardFault_Handler(void)
{
    __disable_irq();
    GPIOA->BSRR = GPIO_BSRR_BS5;                 /* LED solid on */
    for (;;) {}
}

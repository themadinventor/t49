#include "mm32f103.h"

extern uint32_t _estack, _sidata, _sdata, _edata, _sbss, _ebss;
int main(void);

void Default_Handler(void) { for (;;) {} }

__attribute__((used, noreturn)) void Reset_Handler(void);

#define WEAK __attribute__((weak, alias("Default_Handler")))
void NMI_Handler(void) WEAK;
void HardFault_Handler(void) WEAK;
void MemManage_Handler(void) WEAK;
void BusFault_Handler(void) WEAK;
void UsageFault_Handler(void) WEAK;
void SVC_Handler(void) WEAK;
void DebugMon_Handler(void) WEAK;
void PendSV_Handler(void) WEAK;
void SysTick_Handler(void) WEAK;
void USB_IRQHandler(void) WEAK;

typedef void (*vector_t)(void);
__attribute__((section(".vectors"), used, aligned(512)))
const vector_t vectors[16 + 68] = {
    (vector_t)&_estack, Reset_Handler, NMI_Handler, HardFault_Handler,
    MemManage_Handler, BusFault_Handler, UsageFault_Handler, 0, 0, 0, 0,
    SVC_Handler, DebugMon_Handler, 0, PendSV_Handler, SysTick_Handler,
    [16 ... 16 + 18] = Default_Handler,
    [16 + USB_IRQ_A] = USB_IRQHandler, /* shared with CAN TX */
    [16 + USB_IRQ_B] = USB_IRQHandler, /* shared with CAN RX0 */
    [16 + 21 ... 16 + 67] = Default_Handler,
};

void Reset_Handler(void)
{
    SCB_VTOR = (uint32_t)vectors;
    for (uint32_t *s = &_sidata, *d = &_sdata; d < &_edata;) *d++ = *s++;
    for (uint32_t *d = &_sbss; d < &_ebss;) *d++ = 0;
    main();
    for (;;) {}
}

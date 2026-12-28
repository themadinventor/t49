/* Minimal register definitions for the MindMotion MM32F103xB ("n" version).
 *
 * This is NOT an STM32F103: GPIO matches ST, but the PLL fields live in RCC_CR
 * and the UART, SPI and USB blocks are different peripherals. Add registers
 * here as they are needed and verified. */
#ifndef MM32F103_H
#define MM32F103_H
#include <stdint.h>

#define REG32(a) (*(volatile uint32_t *)(a))

typedef struct {
    volatile uint32_t CRL, CRH, IDR, ODR, BSRR, BRR, LCKR;
} gpio_t;
#define GPIOA ((gpio_t *)0x40010800)
#define GPIOB ((gpio_t *)0x40010C00)
#define GPIOC ((gpio_t *)0x40011000)
#define GPIOD ((gpio_t *)0x40011400)
#define AFIO_MAPR REG32(0x40010004)

typedef struct {
    volatile uint32_t CR, CFGR, CIR, APB2RSTR, APB1RSTR, AHBENR, APB2ENR, APB1ENR, BDCR, CSR;
} rcc_t;
#define RCC ((rcc_t *)0x40021000)
#define RCC_CR_HSION      (1u << 0)
#define RCC_CR_HSIRDY     (1u << 1)
#define RCC_CR_HSEON      (1u << 16)
#define RCC_CR_HSERDY     (1u << 17)
#define RCC_CR_PLLON      (1u << 24)
#define RCC_CR_PLLRDY     (1u << 25)
/* PLL output = input * (DN + 1) / (DM + 1) */
#define RCC_CR_PLLDM(x)   ((uint32_t)(x) << 20)
#define RCC_CR_PLLDN(x)   ((uint32_t)(x) << 26)
#define RCC_CR_PLL_MASK   (RCC_CR_PLLDM(7) | RCC_CR_PLLDN(63))
#define RCC_CFGR_SW_MASK  (3u << 0)
#define RCC_CFGR_SW_PLL   (2u << 0)
#define RCC_CFGR_SWS_MASK (3u << 2)
#define RCC_CFGR_SWS_PLL  (2u << 2)
#define RCC_CFGR_PPRE1_DIV2 (4u << 8)
#define RCC_CFGR_PLLSRC_HSE (1u << 16)
#define RCC_CFGR_PLLXTPRE (1u << 17)
#define RCC_APB2ENR_AFIO  (1u << 0)
#define RCC_APB2ENR_GPIO_ALL (0xFu << 2) /* ports A..D */

#define RCC_APB2ENR_UART1 (1u << 14)
#define RCC_APB1ENR_USB   (1u << 23)
#define RCC_APB1RSTR_USB  (1u << 23)
#define RCC_CFGR_USBPRE_MASK (3u << 22) /* 0: USB clock = PLL */

/* Full-speed USB device. Not ST's: each endpoint has a byte-wide FIFO
 * register, and the hardware tracks address and data toggles by itself. */
typedef struct {
    volatile uint32_t TOP, INT_STATE, EP_INT_STATE, EP0_INT_STATE; /* 00 */
    volatile uint32_t INT_EN, EP_INT_EN, EP0_INT_EN, _r0;          /* 10 */
    volatile uint32_t EPX_INT_STATE[4], _r1[4];                    /* 20, EP1..4 */
    volatile uint32_t EPX_INT_EN[4], _r2[4];                       /* 40, EP1..4 */
    volatile uint32_t ADDR, EP_EN, _r3[4], TOG_CTRL, _r4;          /* 60 */
    volatile uint32_t SETUP[8];                                    /* 80 */
    volatile uint32_t PACKET_SIZE[2], _r5[22];                     /* A0 */
    volatile uint32_t AVAIL[5], _r6[11];                           /* 100 */
    volatile uint32_t CTRL[5], _r7[3];                             /* 140 */
    volatile uint32_t FIFO[5], _r8[4];                             /* 160 */
    volatile uint32_t DMA, HALT, _r9[13], POWER;                   /* 184 */
} usb_t;
#define USB ((usb_t *)0x40005C00)
_Static_assert(__builtin_offsetof(usb_t, SETUP) == 0x80, "usb_t");
_Static_assert(__builtin_offsetof(usb_t, AVAIL) == 0x100, "usb_t");
_Static_assert(__builtin_offsetof(usb_t, CTRL) == 0x140, "usb_t");
_Static_assert(__builtin_offsetof(usb_t, DMA) == 0x184, "usb_t");
_Static_assert(__builtin_offsetof(usb_t, POWER) == 0x1C0, "usb_t");
#define USB_TOP_CONNECT  (1u << 1)
#define USB_TOP_RESET    (1u << 3)
#define USB_INT_RESET    (1u << 0)
#define USB_INT_SUSPEND  (1u << 1)
#define USB_INT_RESUME   (1u << 2)
#define USB_INT_EP       (1u << 4)
#define USB_EP_SETUP     (1u << 0)
#define USB_EP_INACK     (1u << 3)
#define USB_EP_OUTACK    (1u << 6)
#define USB_CTRL_SEND    (1u << 7)
#define USB_POWER_RUN    3u /* SUSPEN | SUSP: not suspended */

/* Register use as in the boot ROM. Baud rate = clock / 16 / BRR. */
typedef struct {
    volatile uint32_t TDR, RDR, CSR, ISR, IER, ICR, GCR, CCR, BRR, FRA;
} uart_t;
#define UART1 ((uart_t *)0x40013800)
#define UART_INT_RX      (1u << 1)  /* same bit in ISR and ICR */
#define UART_INT_ERRORS  (0x7u << 4) /* framing, parity, break */
#define UART_GCR_EN      (1u << 0)
#define UART_GCR_RXEN    (1u << 3)
#define UART_GCR_TXEN    (1u << 4)
#define UART_CCR_8BIT    (3u << 4)

#define UID_BASE 0x1FFFF7E8 /* 96-bit unique ID */
#define USB_IRQ_A 19
#define USB_IRQ_B 20
#define NVIC_ISER0 REG32(0xE000E100)

#define FLASH_ACR  REG32(0x40022000)
#define FLASH_KEYR REG32(0x40022004)
#define FLASH_SR   REG32(0x4002200C)
#define FLASH_CR   REG32(0x40022010)
#define FLASH_AR   REG32(0x40022014)
#define FLASH_SR_BSY   (1u << 0)
#define FLASH_SR_FLAGS (1u << 2 | 1u << 4 | 1u << 5) /* errors, done; write 1 to clear */
#define FLASH_CR_PG    (1u << 0)
#define FLASH_CR_PER   (1u << 1)
#define FLASH_CR_STRT  (1u << 6)
#define FLASH_CR_LOCK  (1u << 7)

/* Cortex-M3 core */
#define SYST_CSR  REG32(0xE000E010)
#define SYST_RVR  REG32(0xE000E014)
#define SYST_CVR  REG32(0xE000E018)
#define SCB_VTOR  REG32(0xE000ED08)
#define SCB_AIRCR REG32(0xE000ED0C)
#define SCB_AIRCR_SYSRESETREQ 0x05FA0004u /* with the write key */
#define DEMCR     REG32(0xE000EDFC)
#define DWT_CTRL  REG32(0xE0001000)
#define DWT_CYCCNT REG32(0xE0001004)

/* 4-bit GPIO CRL/CRH modes */
#define PIN_IN_FLOAT 0x4u
#define PIN_IN_PULL  0x8u
#define PIN_OUT_2M   0x2u
#define PIN_OUT_50M  0x3u
#define PIN_AF_2M    0xAu

static inline void gpio_mode(gpio_t *p, unsigned pin, uint32_t mode)
{
    volatile uint32_t *cr = pin < 8 ? &p->CRL : &p->CRH;
    unsigned sh = (pin & 7) * 4;
    *cr = (*cr & ~(0xFu << sh)) | (mode << sh);
}
#endif

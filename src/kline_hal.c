/* K-line on UART1. TX high releases the line and RX follows it;
 * see docs/hardware.md. */
#include "kline_hal.h"
#include "board.h"
#include "kline.h"

#define UART_CLOCK (CYCLES_PER_US * 1000000u) /* APB2 runs at the core clock */

void kline_hal_init(void)
{
    RCC->APB2ENR |= RCC_APB2ENR_UART1;
    UART1->GCR = UART_GCR_RXEN | UART_GCR_TXEN;
    UART1->CCR = UART_CCR_8BIT; /* 8N1 */
    UART1->BRR = (UART_CLOCK / 16 + KLINE_BAUD / 2) / KLINE_BAUD; /* 0.2% fast */
    UART1->FRA = 0;
    UART1->GCR |= UART_GCR_EN;

    KLINE_PORT->BSRR = 1u << KLINE_RX; /* pull-up; the comparator only pulls low */
    gpio_mode(KLINE_PORT, KLINE_RX, PIN_IN_PULL);
    kline_hal_low(false);
}

void kline_hal_low(bool low)
{
    if (low) { /* take the pin from the UART */
        KLINE_PORT->BRR = 1u << KLINE_TX;
        gpio_mode(KLINE_PORT, KLINE_TX, PIN_OUT_2M);
    } else {
        KLINE_PORT->BSRR = 1u << KLINE_TX;
        gpio_mode(KLINE_PORT, KLINE_TX, PIN_AF_2M);
    }
}

void kline_hal_tx(uint8_t b)
{
    UART1->TDR = b; /* kline.c waits for the echo, so the last byte is gone */
}

bool kline_hal_rx(uint8_t *b)
{
    uint32_t isr = UART1->ISR;
    if (!(isr & UART_INT_RX)) {
        /* A break sets its flags without delivering a byte. Clear them, or the
         * next good byte would be taken for a damaged one. */
        if (isr & UART_INT_ERRORS)
            UART1->ICR = UART_INT_ERRORS;
        return false;
    }
    UART1->ICR = UART_INT_RX | UART_INT_ERRORS;
    *b = (uint8_t)UART1->RDR;
    return !(isr & UART_INT_ERRORS); /* drop breaks and damaged bytes */
}

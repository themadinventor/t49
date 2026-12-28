#include "board.h"
#include "clock.h"
#include "rtt.h"
#include "usb_cdc.h"

volatile uint32_t board_ms;
void SysTick_Handler(void) { board_ms++; }

uint32_t board_us(void)
{
    uint32_t ms, left;
    do {
        ms = board_ms;
        left = SYST_CVR;
    } while (ms != board_ms);
    return ms * 1000 + (SYST_RVR - left) / CYCLES_PER_US;
}

void board_wait_usb(void)
{
    uint32_t t0 = board_ms;
    while (board_ms - t0 < 50) {}
}

void led(unsigned pin, bool on) /* active low */
{
    LED_PORT->BSRR = 1u << (pin + (on ? 16 : 0));
}

void board_pins(void)
{
    RCC->APB2ENR |= RCC_APB2ENR_AFIO | RCC_APB2ENR_GPIO_ALL;
    BUZZER_PORT->BRR = 1u << BUZZER_PIN;
    gpio_mode(BUZZER_PORT, BUZZER_PIN, PIN_OUT_2M);
    SF_CS_PORT->BSRR = 1u << SF_CS;
    gpio_mode(SF_CS_PORT, SF_CS, PIN_OUT_2M);

    /* J1850 off. Left floating, PA3 pulls J1850 - low. */
    J1850_PORT->BSRR = 1u << J1850_P_HIGH | 1u << J1850_P_MID | 1u << (J1850_N_LOW + 16);
    gpio_mode(J1850_PORT, J1850_P_HIGH, PIN_OUT_2M);
    gpio_mode(J1850_PORT, J1850_P_MID, PIN_OUT_2M);
    gpio_mode(J1850_PORT, J1850_N_LOW, PIN_OUT_2M);

    KLINE_PORT->BSRR = 1u << KLINE_TX; /* left floating, it can pull K low */
    gpio_mode(KLINE_PORT, KLINE_TX, PIN_OUT_2M);

    static const uint8_t leds[] = {LED_GREEN, LED_YELLOW, LED_RED};
    for (unsigned i = 0; i < 3; i++) {
        led(leds[i], false);
        gpio_mode(LED_PORT, leds[i], PIN_OUT_2M);
    }
}

bool board_init(void)
{
    bool hse = clock_init();
    rtt_init();
    rtt_puts(hse ? "\nt49: 48 MHz from crystal\n" : "\nt49: crystal failed, no USB\n");

    board_pins();
    led(LED_RED, !hse);

    DEMCR |= 1u << 24; /* TRCENA: enable the cycle counter */
    DWT_CTRL |= 1;
    SYST_RVR = (hse ? 48000u : 8000u) - 1;
    SYST_CVR = 0;
    SYST_CSR = 7; /* core clock, interrupt, enable */

    if (hse) { /* the internal oscillator is not accurate enough for USB */
        usb_detach();
        while (board_ms < 200)
            __asm volatile("wfi");
        usb_init();
    }
    return hse;
}

void board_poll(void)
{
    static bool was_ready;
    bool ready = usb_ready();
    if (ready != was_ready) {
        rtt_puts(ready ? "usb: configured\n" : "usb: gone\n");
        led(LED_GREEN, ready);
        was_ready = ready;
    }
    led(LED_YELLOW, board_ms % 1000 < 50);
}

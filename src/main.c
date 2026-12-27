#include "board.h"
#include "clock.h"
#include "rtt.h"
#include "usb_cdc.h"

static volatile uint32_t ms;
void SysTick_Handler(void) { ms++; }

static void led(unsigned pin, bool on) /* active low */
{
    LED_PORT->BSRR = 1u << (pin + (on ? 16 : 0));
}

int main(void)
{
    bool hse = clock_init();
    rtt_init();
    rtt_puts(hse ? "\nt49: 48 MHz from crystal\n" : "\nt49: crystal failed, no USB\n");

    RCC->APB2ENR |= RCC_APB2ENR_AFIO | RCC_APB2ENR_GPIO_ALL;
    BUZZER_PORT->BRR = 1u << BUZZER_PIN;
    gpio_mode(BUZZER_PORT, BUZZER_PIN, PIN_OUT_2M);
    SF_CS_PORT->BSRR = 1u << SF_CS;
    gpio_mode(SF_CS_PORT, SF_CS, PIN_OUT_2M);

    static const uint8_t leds[] = {LED_GREEN, LED_YELLOW, LED_RED};
    for (unsigned i = 0; i < 3; i++) {
        led(leds[i], false);
        gpio_mode(LED_PORT, leds[i], PIN_OUT_2M);
    }

    SYST_RVR = (hse ? 48000u : 8000u) - 1;
    SYST_CVR = 0;
    SYST_CSR = 7; /* core clock, interrupt, enable */

    if (hse) { /* the internal oscillator is not accurate enough for USB */
        usb_detach();
        while (ms < 200)
            __asm volatile("wfi");
        usb_init();
    }

    /* Green: USB configured. Red: no crystal. Yellow: heartbeat.
     * For now the serial port just echoes. */
    led(LED_RED, !hse);
    bool was_ready = false;
    static uint8_t buf[64];
    uint32_t len = 0, off = 0;
    for (;;) {
        bool ready = usb_ready();
        if (ready != was_ready) {
            rtt_puts(ready ? "usb: configured\n" : "usb: gone\n");
            led(LED_GREEN, ready);
            was_ready = ready;
            len = off = 0;
        }
        led(LED_YELLOW, ms % 1000 < 50);

        if (off == len) {
            len = usb_read(buf, sizeof buf);
            off = 0;
        }
        off += usb_write(buf + off, len - off);
    }
}

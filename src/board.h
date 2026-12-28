/* T49 board wiring. See docs/hardware.md for how sure we are of each pin. */
#ifndef BOARD_H
#define BOARD_H
#include <stdbool.h>
#include "mm32f103.h"

/* Put every output in its safe, idle state. board_init() does this too. */
void board_pins(void);
/* Clock, LEDs, log, timers and USB. Returns false if the crystal failed, in
 * which case USB stays off and the red LED is lit. */
bool board_init(void);
/* Call from the main loop: heartbeat and USB status LEDs. */
void board_poll(void);
void led(unsigned pin, bool on);
extern volatile uint32_t board_ms;

/* Microseconds since start; wraps after 71 minutes. Not for interrupts. */
uint32_t board_us(void);
/* Let USB finish what was just sent or answered, before a restart. */
void board_wait_usb(void);

/* Free-running cycle counter; wraps every 89 s, so only compare differences. */
#define CYCLES_PER_US 48u
static inline uint32_t cycles(void) { return DWT_CYCCNT; }

#define HSE_HZ 8000000u

/* LEDs: active low */
#define LED_PORT GPIOB
#define LED_GREEN 13
#define LED_YELLOW 14
#define LED_RED 15

#define BUZZER_PORT GPIOB
#define BUZZER_PIN 10 /* through a transistor */

/* Buttons: active low, external pull-ups */
#define BTN_ENTER_PORT GPIOB
#define BTN_ENTER_PIN 1
#define BTN_SCROLL_PORT GPIOB
#define BTN_SCROLL_PIN 2
#define BTN_FN_PORT GPIOD
#define BTN_FN_PIN 2

/* Supply detection: high when present */
#define USB_DETECT_PORT GPIOB
#define USB_DETECT_PIN 11
#define SUPPLY_DETECT_PORT GPIOB
#define SUPPLY_DETECT_PIN 0 /* 12 V on the OBD plug */

/* Display: 16-bit 8080 bus, D0-D15 on all of port C */
#define LCD_DATA_PORT GPIOC
#define LCD_CTRL_PORT GPIOB
#define LCD_RD 5
#define LCD_WR 6
#define LCD_DC 7 /* high = data */

/* J1850 transmit, unused so far but wired to the OBD plug. */
#define J1850_PORT GPIOA
#define J1850_P_HIGH 0 /* low drives J1850 + to its high level */
#define J1850_N_LOW 3  /* high pulls J1850 - low */
#define J1850_P_MID 4  /* low drives J1850 + to a lower level */

/* K-line on UART1. TX goes through a comparator and Q18, RX comes from a
 * comparator. PA8 (L-line, polarity unknown) is left as an input. */
#define KLINE_PORT GPIOA
#define KLINE_TX 9
#define KLINE_RX 10

/* W25Q64 SPI flash: SPI1 pins, but chip select is on PB12. The board does not
 * pull CS up, so firmware must drive it high early. */
#define SF_CS_PORT GPIOB
#define SF_CS 12
#define SF_PORT GPIOA
#define SF_SCK 5
#define SF_MISO 6
#define SF_MOSI 7
#endif

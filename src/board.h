/* T49 board wiring. See docs/hardware.md for how sure we are of each pin. */
#ifndef BOARD_H
#define BOARD_H
#include "mm32f103.h"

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

/* W25Q64 SPI flash: SPI1 pins, but chip select is on PB12. The board does not
 * pull CS up, so firmware must drive it high early. */
#define SF_CS_PORT GPIOB
#define SF_CS 12
#define SF_PORT GPIOA
#define SF_SCK 5
#define SF_MISO 6
#define SF_MOSI 7
#endif

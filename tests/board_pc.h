/* Takes the place of src/board.h when the firmware's code runs on a PC. */
#define BOARD_H
#include <stdbool.h>
#include <stdint.h>

#define CYCLES_PER_US 48u
extern uint32_t board_ms;
uint32_t cycles(void);
uint32_t board_us(void);

typedef struct { uint32_t IDR; } gpio_t;
extern gpio_t supply_port;
#define SUPPLY_DETECT_PORT (&supply_port)
#define SUPPLY_DETECT_PIN 0

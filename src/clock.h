#ifndef CLOCK_H
#define CLOCK_H
#include <stdbool.h>
#include <stdint.h>

/* Switch to 48 MHz from the 8 MHz crystal. Returns false, still running on
 * the internal oscillator, if the crystal or PLL does not start. */
bool clock_init(void);
#endif

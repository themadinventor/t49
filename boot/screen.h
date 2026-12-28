/* The update screen: a symbol and a progress bar. */
#ifndef SCREEN_H
#define SCREEN_H
#include <stdint.h>

enum screen_state { SCREEN_WAITING, SCREEN_BUSY, SCREEN_DONE, SCREEN_FAILED };

void screen_init(enum screen_state s); /* blocks for about 250 ms */
void screen_state(enum screen_state s); /* recolours, and empties the bar on BUSY */
void screen_progress(uint32_t done, uint32_t total);
#endif

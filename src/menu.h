/* The popup that selects the mode: SCROLL opens it and moves the selection, ENTER
 * confirms, Fn or 10 s without a press cancels. */
#ifndef MENU_H
#define MENU_H
#include <stdbool.h>

/* Call from the main loop. Draws at most one character per call. Returns true
 * while the popup owns the display. */
bool menu_poll(void);
#endif

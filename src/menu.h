/* The popup that selects the mode: Fn+SCROLL opens it, SCROLL moves the selection,
 * ENTER confirms, Fn alone or 10 s without a press cancels. While it is closed,
 * SCROLL and ENTER by themselves are free for other uses. */
#ifndef MENU_H
#define MENU_H
#include <stdbool.h>

/* Call from the main loop. Draws at most one character per call. Returns true
 * while the popup owns the display. */
bool menu_poll(void);
#endif

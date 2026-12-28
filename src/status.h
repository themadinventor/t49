/* The status screen: firmware build, USB and 12 V, mode and K-line counters. */
#ifndef STATUS_H
#define STATUS_H

void status_init(void); /* after display_init() */
/* Call from the main loop. Draws at most one character per call, so that it
 * does not upset the K-line timing. */
void status_poll(void);
#endif

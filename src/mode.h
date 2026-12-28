/* What the T49 does: a mode of the first USB serial port, or the reader on its own
 * display. The choice survives a power cycle. */
#ifndef MODE_H
#define MODE_H
#include <stdbool.h>

enum mode { MODE_RAW, MODE_ELM, MODE_READER, MODES };

/* Start in the mode used last; after kline_init() and status_init() */
void mode_init(void);
void mode_poll(void); /* call from the main loop */
/* The mode's screen. Call from the main loop unless a popup covers it. Draws at
 * most one character per call, so that it does not upset the K-line timing. */
void mode_draw(void);
void mode_restore(unsigned col, unsigned row); /* a character that was covered; not row 0 */
void mode_press(bool enter); /* ENTER, or else SCROLL, was pressed */
enum mode mode_get(void);
/* Switch and remember it. Returns false if that could not be saved. */
bool mode_set(enum mode m);
const char *mode_name(enum mode m); /* for the display */
const char *mode_id(enum mode m);   /* for the shell */
#endif

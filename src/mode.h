/* What the first USB serial port does. The choice survives a power cycle. */
#ifndef MODE_H
#define MODE_H
#include <stdbool.h>

enum mode { MODE_RAW, MODE_ELM, MODES };

void mode_init(void); /* start in the mode used last; after kline_init() */
void mode_poll(void); /* call from the main loop */
enum mode mode_get(void);
/* Switch and remember it. Returns false if that could not be saved. */
bool mode_set(enum mode m);
const char *mode_name(enum mode m); /* for the display */
const char *mode_id(enum mode m);   /* for the shell */
#endif

/* Reader mode: shows the car's trouble codes and live values on the T49 itself,
 * without a PC. Generic OBD-II over the K-line. It only reads: nothing is cleared. */
#ifndef READER_H
#define READER_H
#include <stdbool.h>

void reader_start(void); /* clears the screen, which blocks for some 10 ms */
void reader_poll(void);  /* call from the main loop */
void reader_press(bool enter); /* ENTER: read the codes again. Else SCROLL: next page */
/* The screen, as mode_draw() and mode_restore() describe */
void reader_draw(void);
void reader_restore(unsigned col, unsigned row);
#endif

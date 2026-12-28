/* ST7789V display, 320x240 landscape. There is no RAM for a frame buffer, so
 * everything is drawn straight into the controller's memory. */
#ifndef DISPLAY_H
#define DISPLAY_H
#include <stdint.h>
#include "font.h"

#define DISPLAY_W 320
#define DISPLAY_H_PX 240
#define DISPLAY_COLS (DISPLAY_W / FONT_W)
#define DISPLAY_ROWS (DISPLAY_H_PX / FONT_H)

/* Colours are RGB565. */
#define RGB(r, g, b) (uint16_t)(((r) & 0xF8) << 8 | ((g) & 0xFC) << 3 | (b) >> 3)

/* Reset, clear to black and switch on. Blocks for about 250 ms. Needs board_init(). */
void display_init(void);
/* Fill a rectangle, which must be on the screen. Nothing if w or h is 0. */
void display_fill(unsigned x, unsigned y, unsigned w, unsigned h, uint16_t colour);
/* Fill the whole screen. Blocks for some 10 ms: too long while bridging. */
void display_clear(uint16_t colour);
/* Draw text at a character cell, background included. Text is cut off at the
 * right edge; anything but printable ASCII shows as '?'. */
void display_char(unsigned col, unsigned row, char c, uint16_t fg, uint16_t bg);
void display_text(unsigned col, unsigned row, const char *s, uint16_t fg, uint16_t bg);
#endif

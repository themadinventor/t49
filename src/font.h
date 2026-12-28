/* 10x20 fixed-width bitmap font, printable ASCII. */
#ifndef FONT_10X20_H
#define FONT_10X20_H
#include <stdint.h>

#define FONT_W 10
#define FONT_H 20
#define FONT_FIRST 0x20
#define FONT_COUNT 95

/* One word per row, top first; bit 0 is the leftmost pixel. */
extern const uint16_t font_glyphs[FONT_COUNT][FONT_H];
#endif

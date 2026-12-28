#include "screen.h"
#include "display.h"

#define SCALE 8
#define ICON_N 16
#define ICON_X ((DISPLAY_W - ICON_N * SCALE) / 2)
#define ICON_Y 28

#define BAR_W 240 /* inside the frame */
#define BAR_H 16
#define BAR_X ((DISPLAY_W - BAR_W) / 2)
#define BAR_Y 188
#define FRAME 2
#define GAP 2 /* between the frame and the bar */

/* An arrow into a tray; the top bit is the left-hand pixel. */
static const uint16_t icon[ICON_N] = {
    0x03C0, /* ......####...... */
    0x03C0, /* ......####...... */
    0x03C0, /* ......####...... */
    0x03C0, /* ......####...... */
    0x03C0, /* ......####...... */
    0x3FFC, /* ..############.. */
    0x1FF8, /* ...##########... */
    0x0FF0, /* ....########.... */
    0x07E0, /* .....######..... */
    0x03C0, /* ......####...... */
    0x0180, /* .......##....... */
    0x0000, /* ................ */
    0xC003, /* ##............## */
    0xC003, /* ##............## */
    0xFFFF, /* ################ */
    0xFFFF, /* ################ */
};

static const uint16_t colours[] = {
    [SCREEN_WAITING] = RGB(255, 255, 255),
    [SCREEN_BUSY] = RGB(0, 150, 255),
    [SCREEN_DONE] = RGB(0, 230, 0),
    [SCREEN_FAILED] = RGB(255, 40, 0),
};
static uint16_t colour;
static unsigned filled; /* pixels of the bar */

void screen_state(enum screen_state s)
{
    colour = colours[s];
    for (unsigned y = 0; y < ICON_N; y++)
        for (unsigned x = 0; x < ICON_N; x++)
            if (icon[y] >> (ICON_N - 1 - x) & 1)
                display_fill(ICON_X + x * SCALE, ICON_Y + y * SCALE, SCALE, SCALE, colour);
    if (s == SCREEN_BUSY)
        filled = 0;
    display_fill(BAR_X, BAR_Y, filled, BAR_H, colour);
    display_fill(BAR_X + filled, BAR_Y, BAR_W - filled, BAR_H, 0);
}

void screen_init(enum screen_state s)
{
    display_init();
    unsigned d = FRAME + GAP;
    display_fill(BAR_X - d, BAR_Y - d, BAR_W + 2 * d, BAR_H + 2 * d, RGB(150, 150, 150));
    display_fill(BAR_X - GAP, BAR_Y - GAP, BAR_W + 2 * GAP, BAR_H + 2 * GAP, 0);
    screen_state(s);
}

void screen_progress(uint32_t done, uint32_t total)
{
    unsigned want = done >= total ? BAR_W : done * BAR_W / total;
    if (want > filled) { /* only the new part, so it does not flicker */
        display_fill(BAR_X + filled, BAR_Y, want - filled, BAR_H, colour);
        filled = want;
    }
}

#include "menu.h"
#include <string.h>
#include "board.h"
#include "display.h"
#include "mode.h"

#define SAMPLE_MS 20 /* longer than the buttons bounce */
#define TIMEOUT_MS 10000

#define WIDTH 26
#define LEFT ((DISPLAY_COLS - WIDTH) / 2)
#define TOP 2
#define FIRST 3 /* row of the first mode in the popup */
#define HEIGHT (FIRST + MODES + 2)

#define WHITE RGB(255, 255, 255)
#define BLUE  RGB(0, 60, 150)

enum { SCROLL = 1, ENTER = 2, FN = 4, CANCEL = 8 };

static bool open;
static enum mode selected, current;
static unsigned cell = WIDTH * HEIGHT; /* next one to draw */
static uint32_t t_press;

/* Buttons that went down, SCROLL with FN if that is held. CANCEL: Fn was pressed
 * and released without SCROLL. */
static unsigned pressed(void)
{
    static bool fn_alone;
    static uint32_t t_sample;
    static unsigned before = ~0u; /* a button held at power-on is not a press */
    if (board_ms - t_sample < SAMPLE_MS)
        return 0;
    t_sample = board_ms;
    unsigned now = (BTN_SCROLL_PORT->IDR >> BTN_SCROLL_PIN & 1 ? 0 : SCROLL) |
                   (BTN_ENTER_PORT->IDR >> BTN_ENTER_PIN & 1 ? 0 : ENTER) |
                   (BTN_FN_PORT->IDR >> BTN_FN_PIN & 1 ? 0 : FN);
    unsigned new = now & ~before, released = before & ~now;
    before = now;
    if (new & FN)
        fn_alone = true;
    if (new & SCROLL) {
        fn_alone = false;
        new |= now & FN;
    }
    if (released & FN && fn_alone)
        new |= CANCEL;
    return new;
}

static char text_at(const char *s, unsigned start, unsigned col)
{
    return col >= start && col - start < strlen(s) ? s[col - start] : ' ';
}

static void draw(unsigned col, unsigned row)
{
    char c = ' ';
    bool invert = false;
    if (row == 1) {
        c = text_at("Select mode", 2, col);
    } else if (row >= FIRST && row < FIRST + MODES) {
        enum mode m = (enum mode)(row - FIRST);
        invert = m == selected && col >= 1 && col < WIDTH - 1;
        c = col < 15 ? text_at(mode_name(m), 2, col)
                     : text_at(m == current ? "current" : "", 16, col);
    } else if (row == HEIGHT - 1) {
        c = text_at("SCROLL: next  ENTER: OK", 1, col);
    }
    display_char(LEFT + col, TOP + row, c, invert ? BLUE : WHITE, invert ? WHITE : BLUE);
}

bool menu_poll(void)
{
    unsigned keys = pressed();
    if (keys)
        t_press = board_ms;
    if (!open) {
        if (keys & SCROLL && keys & FN) {
            open = true;
            current = mode_get();
            selected = (enum mode)((current + 1) % MODES);
            cell = 0;
        } else if (keys & (SCROLL | ENTER)) {
            mode_press(keys & ENTER);
        }
    } else if (keys & ENTER) {
        mode_set(selected);
        open = false;
        cell = 0;
    } else if (keys & CANCEL || board_ms - t_press > TIMEOUT_MS) {
        open = false;
        cell = 0;
    } else if (keys & SCROLL) {
        selected = (enum mode)((selected + 1) % MODES);
        cell = 0;
    } else if (mode_get() != current) { /* by the shell; that redrew the screen */
        current = mode_get();
        cell = 0;
    }

    if (cell < WIDTH * HEIGHT) {
        unsigned col = cell % WIDTH, row = cell / WIDTH;
        cell++;
        if (open)
            draw(col, row);
        else
            mode_restore(LEFT + col, TOP + row);
        return true;
    }
    return open;
}

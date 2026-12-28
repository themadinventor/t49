#include "status.h"
#include <string.h>
#include "board.h"
#include "display.h"
#include "kline.h"
#include "mode.h"
#include "usb_cdc.h"
#include "version.h"

#define REFRESH_MS 100

#define BLACK RGB(0, 0, 0)
#define WHITE RGB(255, 255, 255)
#define GREY  RGB(150, 150, 150)
#define GREEN RGB(0, 230, 0)
#define AMBER RGB(255, 180, 0)
#define RED   RGB(255, 60, 40)

#define LEFT 1 /* the bezel may cover the very edge */
#define VALUE_COL 11
#define VALUE_LEN 12

enum { USB_STATE, SUPPLY, MODE, SENT, RECEIVED, INITS, NO_ECHO, BAD_ECHO, FIELDS };

static const struct { uint8_t row; const char *label; } layout[FIELDS] = {
    [USB_STATE] = {2, "USB"},
    [SUPPLY]    = {3, "12 V"},
    [MODE]      = {4, "Mode"},
    [SENT]      = {6, "Sent"},
    [RECEIVED]  = {7, "Received"},
    [INITS]     = {8, "Inits"},
    [NO_ECHO]   = {9, "No echo"},  /* our byte did not appear on the line */
    [BAD_ECHO]  = {10, "Bad echo"}, /* it appeared damaged */
};

static struct {
    char want[VALUE_LEN], shown[VALUE_LEN]; /* shown: 0 = must be drawn */
    uint16_t colour;
} field[FIELDS];
static unsigned cursor; /* next character to check; the end means all done */
static uint32_t t_refresh;

static void set(unsigned f, const char *s, uint16_t colour)
{
    for (unsigned i = 0; i < VALUE_LEN; i++) {
        field[f].want[i] = *s ? *s++ : ' ';
        if (field[f].colour != colour)
            field[f].shown[i] = 0;
    }
    field[f].colour = colour;
}

static void set_count(unsigned f, uint32_t v, uint16_t colour)
{
    char b[11], *p = b + 10;
    *p = 0;
    do *--p = (char)('0' + v % 10); while (v /= 10);
    set(f, p, colour);
}

static void refresh(void)
{
    if (usb_ready())
        set(USB_STATE, "connected", GREEN);
    else if (USB_DETECT_PORT->IDR >> USB_DETECT_PIN & 1)
        set(USB_STATE, "power only", AMBER); /* a charger, or not enumerated yet */
    else
        set(USB_STATE, "no", GREY);

    if (SUPPLY_DETECT_PORT->IDR >> SUPPLY_DETECT_PIN & 1)
        set(SUPPLY, "present", GREEN);
    else
        set(SUPPLY, "no", GREY);

    set(MODE, mode_name(mode_get()), WHITE);
    set_count(SENT, kline_stats.tx, WHITE);
    set_count(RECEIVED, kline_stats.rx, WHITE);
    set_count(INITS, kline_stats.inits, WHITE);
    set_count(NO_ECHO, kline_stats.no_echo, kline_stats.no_echo ? RED : WHITE);
    set_count(BAD_ECHO, kline_stats.bad_echo, kline_stats.bad_echo ? RED : WHITE);
    cursor = 0;
    t_refresh = board_ms;
}

void status_init(void)
{
    gpio_mode(USB_DETECT_PORT, USB_DETECT_PIN, PIN_IN_FLOAT);
    gpio_mode(SUPPLY_DETECT_PORT, SUPPLY_DETECT_PIN, PIN_IN_FLOAT);
    status_show();
}

void status_show(void)
{
    display_clear(BLACK);
    display_text(LEFT, 0, "T49 OBD bridge", WHITE, BLACK);
    display_text(LEFT + 15, 0, VERSION_HASH, GREY, BLACK);
    for (unsigned f = 0; f < FIELDS; f++)
        display_text(LEFT, layout[f].row, layout[f].label, GREY, BLACK);
    display_text(VALUE_COL + VALUE_LEN, layout[SENT].row, "bytes", GREY, BLACK);
    display_text(VALUE_COL + VALUE_LEN, layout[RECEIVED].row, "bytes", GREY, BLACK);
    for (unsigned f = 0; f < FIELDS; f++)
        memset(field[f].shown, 0, VALUE_LEN);
    refresh();
}

void status_restore(unsigned col, unsigned row)
{
    char c = ' ';
    for (unsigned f = 0; f < FIELDS; f++) {
        if (layout[f].row != row)
            continue;
        const char *s = layout[f].label;
        unsigned start = LEFT;
        if (col >= VALUE_COL + VALUE_LEN) {
            s = f == SENT || f == RECEIVED ? "bytes" : "";
            start = VALUE_COL + VALUE_LEN;
        } else if (col >= VALUE_COL) {
            field[f].shown[col - VALUE_COL] = 0; /* status_poll() draws it */
            return;
        }
        if (col >= start && col - start < strlen(s))
            c = s[col - start];
    }
    display_char(col, row, c, GREY, BLACK);
}

void status_poll(void)
{
    for (; cursor < FIELDS * VALUE_LEN; cursor++) {
        unsigned f = cursor / VALUE_LEN, i = cursor % VALUE_LEN;
        char c = field[f].want[i];
        if (c != field[f].shown[i]) {
            display_char(VALUE_COL + i, layout[f].row, c, field[f].colour, BLACK);
            field[f].shown[i] = c;
            cursor++;
            return;
        }
    }
    if (board_ms - t_refresh >= REFRESH_MS)
        refresh();
}

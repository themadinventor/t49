#include "mode.h"
#include "bridge.h"
#include "elm.h"
#include "kline.h"
#include "reader.h"
#include "settings.h"
#include "status.h"
#include "usb_cdc.h"

static const struct { const char *name, *id; } modes[MODES] = {
    [MODE_RAW] = {"Raw K-line", "raw"},
    [MODE_ELM] = {"ELM327", "elm"},
    [MODE_READER] = {"Reader", "reader"},
};
static enum mode mode;

static void start(enum mode m)
{
    bool was_reader = mode == MODE_READER;
    mode = m;
    kline_abort();
    usb_flush_rx(USB_BRIDGE); /* it was meant for the other mode */
    usb_take_break();
    if (m == MODE_ELM)
        elm_start(&elm_usb, usb_open(USB_BRIDGE));
    else if (m == MODE_READER)
        reader_start();
    if (was_reader)
        status_show();
}

void mode_init(void)
{
    uint32_t m = settings_load();
    start(m < MODES ? (enum mode)m : MODE_RAW);
}

void mode_poll(void)
{
    if (mode == MODE_ELM) {
        elm_poll();
    } else if (mode == MODE_READER) {
        usb_flush_rx(USB_BRIDGE); /* nobody reads it, and the PC must not block */
        reader_poll();
    } else {
        bridge_poll();
    }
}

void mode_draw(void)
{
    if (mode == MODE_READER)
        reader_draw();
    else
        status_poll();
}

void mode_restore(unsigned col, unsigned row)
{
    if (mode == MODE_READER)
        reader_restore(col, row);
    else
        status_restore(col, row);
}

void mode_press(bool enter)
{
    if (mode == MODE_READER)
        reader_press(enter);
}

enum mode mode_get(void) { return mode; }

bool mode_set(enum mode m)
{
    if (m != mode)
        start(m);
    return settings_load() == (uint32_t)m || settings_save(m);
}

const char *mode_name(enum mode m) { return modes[m].name; }
const char *mode_id(enum mode m) { return modes[m].id; }

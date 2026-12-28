#include "mode.h"
#include "bridge.h"
#include "elm.h"
#include "kline.h"
#include "settings.h"
#include "usb_cdc.h"

static enum mode mode;

static void start(enum mode m)
{
    mode = m;
    kline_abort();
    usb_flush_rx(USB_BRIDGE); /* it was meant for the other mode */
    usb_take_break();
    if (m == MODE_ELM)
        elm_start();
}

void mode_init(void)
{
    uint32_t m = settings_load();
    start(m < MODES ? (enum mode)m : MODE_RAW);
}

void mode_poll(void)
{
    if (mode == MODE_ELM)
        elm_poll();
    else
        bridge_poll();
}

enum mode mode_get(void) { return mode; }

bool mode_set(enum mode m)
{
    if (m != mode)
        start(m);
    return settings_load() == (uint32_t)m || settings_save(m);
}

const char *mode_name(enum mode m) { return m == MODE_ELM ? "ELM327" : "Raw K-line"; }
const char *mode_id(enum mode m) { return m == MODE_ELM ? "elm" : "raw"; }

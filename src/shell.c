#include "shell.h"
#include <stdbool.h>
#include <string.h>
#include "board.h"
#include "image.h"
#include "kline.h"
#include "mode.h"
#include "trace.h"
#include "usb_cdc.h"
#include "version.h"

#define REPLY_MAX 640 /* no command prints more than this */
#define EVENT_MAX 48

static char line[32];
static uint32_t len;
static bool too_long, last_cr;

static bool printing, live;  /* the trace: being printed, and not to end */
static uint32_t next_event;
static bool in_status;       /* the status reply is being printed */
static unsigned status_line; /* its next line */
static uint32_t last_us;     /* time of the event printed before */

static void put_n(const char *s, uint32_t n)
{
    if (usb_open(USB_SHELL)) /* or the next program to open it would get this */
        usb_write(USB_SHELL, (const uint8_t *)s, n);
}

static void put(const char *s) { put_n(s, strlen(s)); }

/* Decimal, right-aligned in `width`, padded with `pad`. */
static void put_num(uint32_t v, unsigned width, char pad)
{
    char b[11], *p = b + 10;
    *p = 0;
    do *--p = (char)('0' + v % 10); while (v /= 10);
    while (p > b && (unsigned)(b + 10 - p) < width)
        *--p = pad;
    put(p);
}

static void put_field(const char *name, uint32_t v)
{
    put(name);
    put_num(v, 0, ' ');
    put("\r\n");
}

static bool pin(gpio_t *port, unsigned n) { return port->IDR >> n & 1; }

/* One line per call: all at once would delay a K-line init by up to 0.5 ms. */
static bool print_status(unsigned n)
{
    switch (n) {
    case 0: put("firmware   " VERSION_HASH ", built " VERSION_DATE "\r\n"); break;
    case 1: put_field("uptime s   ", board_ms / 1000); break;
    case 2: put_field("12 V       ", pin(SUPPLY_DETECT_PORT, SUPPLY_DETECT_PIN)); break;
    case 3: put_field("K level    ", pin(KLINE_PORT, KLINE_RX)); break;
    case 4: put("mode       "); put(mode_id(mode_get())); put("\r\n"); break;
    case 5: put_field("sent       ", kline_stats.tx); break;
    case 6: put_field("received   ", kline_stats.rx); break;
    case 7: put_field("inits      ", kline_stats.inits); break;
    case 8: put_field("no echo    ", kline_stats.no_echo); break;
    case 9: put_field("bad echo   ", kline_stats.bad_echo); break;
    default: return false;
    }
    return true;
}

static void trace_start(bool keep_going)
{
    next_event = trace_count > TRACE_LEN ? trace_count - TRACE_LEN : 0;
    last_us = trace_buf[next_event % TRACE_LEN].us;
    printing = true;
    live = keep_going;
}

static void set_mode(enum mode m)
{
    bool saved = mode_set(m);
    if (mode_get() != m)
        put("not in this test image\r\n");
    else if (!saved)
        put("switched, but could not save it\r\n");
}

static void run(void)
{
    if (!strcmp(line, "help")) {
        put("status     firmware, supply and K-line counters\r\n"
            "mode       show the mode\r\n"
            "mode raw   plain K-line bridge; remembered\r\n"
            "mode elm   ELM327 emulation; remembered\r\n"
            "mode reader show trouble codes and live values; remembered\r\n"
            "clear      zero the counters and forget the trace\r\n"
            "trace      print the last K-line events, and the ms before each\r\n"
            "trace on   the same, then print new ones as they happen\r\n"
            "trace off  stop that; so does Ctrl-C\r\n"
            "reboot     restart the firmware\r\n"
            "boot       start the USB bootloader\r\n");
    } else if (!strcmp(line, "status")) {
        in_status = true;
        status_line = 0;
    } else if (!strcmp(line, "mode")) {
        put(mode_id(mode_get()));
        put("\r\n");
    } else if (!strcmp(line, "mode raw")) {
        set_mode(MODE_RAW);
    } else if (!strcmp(line, "mode elm")) {
        set_mode(MODE_ELM);
    } else if (!strcmp(line, "mode reader")) {
        set_mode(MODE_READER);
    } else if (!strcmp(line, "clear")) {
        memset(&kline_stats, 0, sizeof kline_stats);
        trace_count = next_event = 0;
    } else if (!strcmp(line, "trace")) {
        trace_start(false);
    } else if (!strcmp(line, "trace on")) {
        trace_start(true);
    } else if (!strcmp(line, "trace off")) {
        printing = false;
    } else if (!strcmp(line, "reboot")) {
        board_wait_usb();
        system_reset();
    } else if (!strcmp(line, "boot")) {
        board_wait_usb();
        boot_enter();
    } else if (len) {
        put("unknown command, try help\r\n");
    }
}

static void prompt(void) { put("> "); }

static void end_line(void)
{
    put("\r\n");
    if (too_long) {
        put("line too long\r\n");
    } else {
        line[len] = 0;
        run();
    }
    len = 0;
    too_long = false;
    if (!printing && !in_status)
        prompt();
}

static void on_char(char c)
{
    bool after_cr = last_cr;
    last_cr = c == '\r';
    if (c == '\n' && after_cr)
        return;
    if (c == '\r' || c == '\n') {
        end_line();
    } else if (c == 3) { /* Ctrl-C */
        printing = false;
        len = 0;
        too_long = false;
        put("\r\n");
        prompt();
    } else if (c == 8 || c == 127) {
        if (len) {
            len--;
            put("\b \b");
        }
    } else if (c >= ' ' && c <= '~') {
        if (len == sizeof line - 1) {
            too_long = true;
            return;
        }
        line[len++] = c;
        put_n(&c, 1);
    }
}

static void print_event(void)
{
    static const char *const names[] = {
        [TRACE_LOW] = "init: low", [TRACE_HIGH] = "init: high", [TRACE_RUN] = "init: done",
        [TRACE_TX] = "tx ", [TRACE_RX] = "rx ",
        [TRACE_NO_ECHO] = "no echo of ", [TRACE_BAD_ECHO] = "bad echo ",
    };
    if (trace_count - next_event > TRACE_LEN) { /* overtaken */
        put("(events lost)\r\n");
        next_event = trace_count - TRACE_LEN;
        return;
    }
    const trace_event_t *e = &trace_buf[next_event++ % TRACE_LEN];
    uint32_t gap = e->us - last_us;
    last_us = e->us;
    put_num(gap / 1000, 7, ' ');
    put(".");
    put_num(gap % 1000, 3, '0');
    put("  ");
    put(names[e->kind]);
    if (e->kind >= TRACE_TX) {
        static const char digits[] = "0123456789abcdef";
        char h[] = {digits[e->byte >> 4], digits[e->byte & 15], 0};
        put(h);
    }
    put("\r\n");
}

void shell_poll(void)
{
    if (!usb_open(USB_SHELL))
        printing = in_status = false;
    if (in_status) { /* on_char() made sure that there is room */
        if (!print_status(status_line++)) {
            in_status = false;
            if (!printing)
                prompt();
        }
        return;
    }
    if (printing && usb_room(USB_SHELL) >= EVENT_MAX) {
        if (next_event != trace_count) {
            print_event(); /* one per call, to not upset the K-line timing */
        } else if (!live) {
            printing = false;
            prompt();
        }
    }
    uint8_t c;
    if (usb_room(USB_SHELL) < REPLY_MAX)
        return;
    /* Even if closed by now: `echo reboot > /dev/ttyACM1` should work. */
    if (usb_read(USB_SHELL, &c, 1)) {
        on_char((char)c);
    } else if (!usb_open(USB_SHELL)) {
        len = 0; /* forget a line that was never finished */
        too_long = false;
    }
}

/* Simulated K-line for `t49.py bridgetest`: every byte is echoed after the time
 * it would take on the wire, and an "ECU" answers 30 ms after the last byte with
 * the same bytes inverted. Also measures the bridge's timing. */
#include "kline_hal.h"
#include "board.h"
#include "kline.h"

#define US(x) ((x) * CYCLES_PER_US)
#define BYTE US(10u * 1000000u / KLINE_BAUD)

struct {
    uint32_t low_us;      /* length of the last init pulse */
    uint32_t high_us;     /* from its end to the first byte */
    uint32_t min_gap_us;  /* between bytes */
} sim_stats = {0, 0, ~0u};

static uint8_t msg[256];
static uint32_t len, replied, t_start, t_end, t_low, t_high;
static bool sending, replying, after_init;

void kline_hal_init(void) {}

void kline_hal_low(bool low)
{
    if (low) {
        t_low = cycles();
        len = 0;
        sending = replying = false;
    } else if (t_low) {
        t_high = cycles();
        sim_stats.low_us = (t_high - t_low) / CYCLES_PER_US;
        after_init = true;
    }
}

void kline_hal_tx(uint8_t b)
{
    t_start = cycles();
    if (after_init) {
        sim_stats.high_us = (t_start - t_high) / CYCLES_PER_US;
        after_init = false;
    } else if (len) {
        uint32_t gap = (t_start - t_end) / CYCLES_PER_US;
        if (gap < sim_stats.min_gap_us)
            sim_stats.min_gap_us = gap;
    }
    msg[len++ % sizeof msg] = b;
    sending = true;
}

bool kline_hal_rx(uint8_t *b)
{
    uint32_t now = cycles();
    if (sending) {
        if (now - t_start < BYTE)
            return false;
        sending = false;
        t_end = now;
        *b = msg[(len - 1) % sizeof msg];
        return true;
    }
    if (!len || now - t_end < (replying ? BYTE : US(30000u)))
        return false;
    replying = true;
    t_end = now;
    *b = (uint8_t)~msg[replied++];
    if (replied == len) {
        len = replied = 0;
        replying = false;
    }
    return true;
}

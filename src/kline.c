#include "kline.h"
#include "board.h"
#include "kline_hal.h"
#include "trace.h"

#define US(x) ((x) * CYCLES_PER_US)
#define INIT_HALF US(25000u)   /* fast init: 25 ms low, 25 ms high */
#define TX_GAP US(5000u)       /* P4min, from the end of one byte to the next */
#define ECHO_TIMEOUT US(3000u) /* a byte takes 0.96 ms */

struct kline_stats kline_stats;

static enum { RUN, INIT_LOW, INIT_HIGH } state;
static uint32_t t_edge;   /* start of the current init phase */
static uint32_t t_tx;     /* start of the byte being sent, or end of the last */
static bool tx_busy;      /* sent a byte, waiting for its echo */
static uint8_t tx_byte;
static bool is_low;       /* by kline_low() */

void kline_init(void)
{
    kline_hal_init();
    kline_hal_low(false);
    t_tx = cycles();
}

void kline_abort(void)
{
    kline_hal_low(false);
    is_low = tx_busy = false;
    state = RUN;
    t_tx = cycles();
}

void kline_low(bool low)
{
    if (low == is_low)
        return;
    kline_hal_low(low);
    is_low = low;
    tx_busy = false;
    trace_add(low ? TRACE_LOW : TRACE_HIGH, 0);
}

void kline_fast_init(void)
{
    kline_hal_low(true);
    t_edge = cycles();
    tx_busy = false;
    state = INIT_LOW;
    kline_stats.inits++;
    trace_add(TRACE_LOW, 0);
}

bool kline_read(uint8_t *b)
{
    while (kline_hal_rx(b)) {
        if (state != RUN)
            continue; /* our own pulse */
        if (tx_busy) {
            tx_busy = false;
            t_tx = cycles();
            if (*b != tx_byte) { /* collision or line fault */
                kline_stats.bad_echo++;
                trace_add(TRACE_BAD_ECHO, *b);
            }
            continue;
        }
        kline_stats.rx++;
        trace_add(TRACE_RX, *b);
        return true;
    }
    return false;
}

bool kline_ready(void)
{
    uint32_t now = cycles();
    switch (state) {
    case INIT_LOW:
        if (now - t_edge >= INIT_HALF) {
            kline_hal_low(false);
            t_edge = now;
            state = INIT_HIGH;
            trace_add(TRACE_HIGH, 0);
        }
        return false;
    case INIT_HIGH:
        if (now - t_edge < INIT_HALF)
            return false;
        state = RUN;
        trace_add(TRACE_RUN, 0);
        t_tx = now - TX_GAP; /* the first byte may follow at once */
        break;
    case RUN:
        break;
    }

    if (tx_busy) {
        if (now - t_tx < ECHO_TIMEOUT)
            return false;
        tx_busy = false;
        t_tx = now;
        kline_stats.no_echo++;
        trace_add(TRACE_NO_ECHO, tx_byte);
    }
    return now - t_tx >= TX_GAP;
}

void kline_send(uint8_t b)
{
    tx_byte = b;
    tx_busy = true;
    t_tx = cycles();
    kline_stats.tx++;
    kline_hal_tx(b);
    trace_add(TRACE_TX, b);
}

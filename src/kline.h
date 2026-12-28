/* Sends and receives bytes on the K-line: pacing, echo removal, init pulses.
 * Nothing here blocks. Call kline_ready() and kline_read() from every pass of the
 * main loop; timing is only as good as the call rate. */
#ifndef KLINE_H
#define KLINE_H
#include <stdbool.h>
#include <stdint.h>

#define KLINE_BAUD 10400u

void kline_init(void);
/* May the next byte be sent? Also drives the init pulse. */
bool kline_ready(void);
void kline_send(uint8_t b); /* only when kline_ready() */
/* Next byte from the ECU. Our own echo is removed. */
bool kline_read(uint8_t *b);
/* Start the KWP2000 fast init pulse; kline_ready() is false until it is over. */
void kline_fast_init(void);
/* Hold the line low or release it, for a 5-baud init. */
void kline_low(bool low);
/* Release the line and forget about any pulse or echo. */
void kline_abort(void);

extern struct kline_stats {
    uint32_t inits, tx, rx, no_echo, bad_echo;
} kline_stats;
#endif

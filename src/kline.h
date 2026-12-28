/* K-line bridge: USB serial port <-> K-line, with KWP2000 fast init. */
#ifndef KLINE_H
#define KLINE_H
#include <stdint.h>

#define KLINE_BAUD 10400u
#define KLINE_MODE "KWP2000" /* the only mode so far; for the status screen */

void kline_init(void);
void kline_poll(void); /* call often; timing is only as good as the call rate */

extern struct kline_stats {
    uint32_t inits, tx, rx, no_echo, bad_echo;
} kline_stats;
#endif

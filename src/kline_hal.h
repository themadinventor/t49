/* What the bridge needs from the K-line hardware. None of these may block. */
#ifndef KLINE_HAL_H
#define KLINE_HAL_H
#include <stdbool.h>
#include <stdint.h>

void kline_hal_init(void);
void kline_hal_low(bool low);      /* hold the line low, or release it */
void kline_hal_tx(uint8_t b);      /* start sending one byte */
bool kline_hal_rx(uint8_t *b);     /* next byte seen on the line, own echo included */
#endif

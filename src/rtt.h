/* Tiny one-way logger speaking SEGGER's RTT memory protocol. */
#ifndef RTT_H
#define RTT_H
#include <stdint.h>
void rtt_init(void);
void rtt_puts(const char *s); /* drops text when the buffer is full */
void rtt_putu(uint32_t v);
#endif

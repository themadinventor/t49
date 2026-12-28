/* Records what happens on the K-line. The shell prints it. Main loop only. */
#ifndef TRACE_H
#define TRACE_H
#include <stdint.h>

#define TRACE_LEN 256u /* a power of two */
enum trace_kind { TRACE_LOW, TRACE_HIGH, TRACE_RUN, TRACE_TX, TRACE_RX, TRACE_NO_ECHO, TRACE_BAD_ECHO };

typedef struct {
    uint32_t us; /* wraps after 71 minutes */
    uint8_t kind, byte;
} trace_event_t;

extern trace_event_t trace_buf[TRACE_LEN];
extern uint32_t trace_count; /* events so far; number n is at n % TRACE_LEN */
void trace_add(enum trace_kind kind, uint8_t byte);
#endif

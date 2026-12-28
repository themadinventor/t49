#include "trace.h"
#include "board.h"

trace_event_t trace_buf[TRACE_LEN];
uint32_t trace_count;

void trace_add(enum trace_kind kind, uint8_t byte)
{
    trace_event_t *e = &trace_buf[trace_count++ % TRACE_LEN];
    e->us = board_us();
    e->kind = (uint8_t)kind;
    e->byte = byte;
}

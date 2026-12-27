/* Mailbox shared with tools/t49.py. The host fills in the arguments, writes
 * cmd last, then waits for cmd to return to 0. Keep both sides in step. */
#ifndef PROBE_H
#define PROBE_H
#include <stdint.h>

#define PROBE_MAGIC 0x50393454u /* "T49P" */
#define PROBE_BUF 8192

enum { CMD_IDLE = 0, CMD_SF_REG = 1, CMD_SF_READ = 2 };
enum { ST_OK = 0, ST_BAD_ARG = 1, ST_REFUSED = 2 };

typedef struct {
    uint32_t magic;
    volatile uint32_t cmd;
    volatile uint32_t arg0, arg1;
    volatile uint32_t status, crc;
    uint8_t *buf;
    volatile uint32_t clock_ok, cycles;
} mailbox_t;
#endif

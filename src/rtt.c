#include "rtt.h"

typedef struct {
    const char *name;
    char *buf;
    uint32_t size;
    volatile uint32_t wr, rd;
    uint32_t flags;
} ring_t;

static struct {
    char id[16];
    int32_t n_up, n_down;
    ring_t up, down;
} cb __attribute__((aligned(4)));

static char up_buf[512], down_buf[16];

#define BARRIER() __asm volatile("dmb" ::: "memory")

void rtt_init(void)
{
    cb.n_up = cb.n_down = 1;
    cb.up = (ring_t){"Terminal", up_buf, sizeof up_buf, 0, 0, 0};
    cb.down = (ring_t){"Terminal", down_buf, sizeof down_buf, 0, 0, 0};
    /* Written last and back to front, so the debugger can't find the block
     * half-initialised or mistake a constant in the image for it. */
    static const char rev[] = "TTR REGGES";
    BARRIER();
    for (int i = 0; i < 10; i++)
        ((volatile char *)cb.id)[9 - i] = rev[i];
    BARRIER();
}

void rtt_puts(const char *s)
{
    uint32_t wr = cb.up.wr;
    for (; *s; s++) {
        uint32_t next = (wr + 1) % sizeof up_buf;
        if (next == cb.up.rd)
            break;
        up_buf[wr] = *s;
        wr = next;
    }
    BARRIER();
    cb.up.wr = wr;
}

void rtt_putu(uint32_t v)
{
    char b[11], *p = b + 10;
    *p = 0;
    do *--p = (char)('0' + v % 10); while (v /= 10);
    rtt_puts(p);
}

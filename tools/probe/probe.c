/* RAM-only bring-up helper. The host pokes GPIO directly over SWD; this side
 * only does what needs speed, i.e. reading the SPI flash.
 *
 * It deliberately cannot modify the SPI flash: only the read-type opcodes in
 * sf_reg_allowed() and READ (0x03) are ever sent. */
#include "probe.h"
#include "board.h"
#include "clock.h"

static uint8_t buf[PROBE_BUF];

__attribute__((section(".mailbox"), used)) mailbox_t mbox = {
    .magic = PROBE_MAGIC, .buf = buf,
};

#define HI(p) (SF_PORT->BSRR = 1u << (p))
#define LO(p) (SF_PORT->BRR = 1u << (p))

static uint8_t xfer(uint8_t out)
{
    uint32_t in = 0;
    for (int i = 7; i >= 0; i--) {
        if (out >> i & 1) HI(SF_MOSI); else LO(SF_MOSI);
        __asm volatile("nop\nnop\nnop");
        HI(SF_SCK);
        __asm volatile("nop\nnop\nnop");
        in = in << 1 | (SF_PORT->IDR >> SF_MISO & 1);
        LO(SF_SCK);
    }
    return (uint8_t)in;
}

static void sf_begin(void)
{
    (SF_CS_PORT->BSRR = 1u << SF_CS);
    LO(SF_SCK);
    gpio_mode(SF_CS_PORT, SF_CS, PIN_OUT_50M);
    gpio_mode(SF_PORT, SF_SCK, PIN_OUT_50M);
    gpio_mode(SF_PORT, SF_MOSI, PIN_OUT_50M);
    HI(SF_MISO); /* pull-up: a missing chip reads as FF */
    gpio_mode(SF_PORT, SF_MISO, PIN_IN_PULL);
    for (volatile int i = 0; i < 20; i++) {}
    (SF_CS_PORT->BRR = 1u << SF_CS);
}

static void sf_end(void)
{
    (SF_CS_PORT->BSRR = 1u << SF_CS);
    for (volatile int i = 0; i < 20; i++) {}
}

static int sf_reg_allowed(uint32_t op)
{
    return op == 0x9F    /* JEDEC ID */
        || op == 0x05 || op == 0x35 || op == 0x15 /* status 1..3 */
        || op == 0x4B    /* unique ID */
        || op == 0x5A    /* SFDP */
        || op == 0xAB;   /* release power-down */
}

static uint32_t crc32(const uint8_t *p, uint32_t n)
{
    uint32_t c = ~0u;
    while (n--) {
        c ^= *p++;
        for (int i = 0; i < 8; i++)
            c = c >> 1 ^ (0xEDB88320u & -(c & 1));
    }
    return ~c;
}

static uint32_t run(uint32_t cmd, uint32_t a0, uint32_t a1)
{
    if (a1 > sizeof buf)
        return ST_BAD_ARG;
    switch (cmd) {
    case CMD_SF_REG: /* a0 = opcode, a1 = reply length incl. dummy bytes */
        if (!sf_reg_allowed(a0))
            return ST_REFUSED;
        sf_begin();
        xfer((uint8_t)a0);
        break;
    case CMD_SF_READ: /* a0 = address, a1 = length */
        sf_begin();
        xfer(0x03);
        xfer((uint8_t)(a0 >> 16));
        xfer((uint8_t)(a0 >> 8));
        xfer((uint8_t)a0);
        break;
    default:
        return ST_BAD_ARG;
    }
    for (uint32_t i = 0; i < a1; i++)
        buf[i] = xfer(0);
    sf_end();
    mbox.crc = crc32(buf, a1);
    return ST_OK;
}

int main(void)
{
    RCC->APB2ENR |= RCC_APB2ENR_AFIO | RCC_APB2ENR_GPIO_ALL;
    DEMCR |= 1u << 24; /* TRCENA: enable the cycle counter */
    DWT_CTRL |= 1;
    sf_begin(); /* CS floats low at reset: deselect the chip */
    sf_end();
    mbox.clock_ok = clock_init() ? 1 : 2;

    for (;;) {
        uint32_t cmd = mbox.cmd;
        mbox.cycles = DWT_CYCCNT; /* reading it over SWD gives stale values */
        if (cmd == CMD_IDLE)
            continue;
        mbox.status = run(cmd, mbox.arg0, mbox.arg1);
        __asm volatile("dmb" ::: "memory");
        mbox.cmd = CMD_IDLE;
    }
}

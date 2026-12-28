#include "ecu.h"
#include <stdlib.h>
#include <string.h>
#include "kline.h"
#include "kline_hal.h"

#define STEP 20u /* us per pass of the main loop */
#define BYTE 960u

uint64_t now;
uint32_t board_ms;
gpio_t supply_port = {1};
uint32_t cycles(void) { return (uint32_t)(now * CYCLES_PER_US); }
uint32_t board_us(void) { return (uint32_t)now; }

int failures;

struct ecu ecu;

/* Bytes on their way to the T49's receiver, in order of time */
static struct { uint64_t t; uint8_t b; } wire[1024];
static unsigned wire_r, wire_w;
static uint64_t t_quiet;  /* end of the last activity on the line */
static uint8_t msg[64];   /* from the tester */
static unsigned msg_len;
static uint64_t t_tx_end;

bool low;
static uint64_t t_edge;
static uint64_t t_address; /* start of a 5-baud address; 0 = none */
static unsigned address_bits;
static uint8_t address;
static bool expect_ack;
static uint64_t t_keys;
static uint64_t t_pulse;   /* end of a good low pulse */
bool interrupting;

static void queue(uint64_t t, uint8_t b)
{
    wire[wire_w].t = t;
    wire[wire_w++].b = b;
    if (wire_w == sizeof wire / sizeof *wire)
        abort();
    if (t > t_quiet)
        t_quiet = t;
}

uint64_t ecu_send(uint64_t t, const uint8_t *d, unsigned n)
{
    uint8_t m[270], sum = 0;
    unsigned len = 0;
    if (ecu.kind == ISO) {
        m[len++] = 0x48;
        m[len++] = 0x6B;
    } else {
        m[len++] = (uint8_t)(0x80 | (n < 64 ? n : 0));
        m[len++] = 0xF1;
    }
    m[len++] = 0x10;
    if (ecu.kind != ISO && n >= 64)
        m[len++] = (uint8_t)n;
    memcpy(m + len, d, n);
    len += n;
    for (unsigned i = 0; i < len; i++)
        sum += m[i];
    m[len++] = (uint8_t)(sum + ecu.corrupt);
    for (unsigned i = 0; i < len; i++) {
        t += BYTE + 1000; /* 1 ms between bytes */
        queue(t, m[i]);
    }
    return t;
}

static void ecu_message(void)
{
    uint8_t sum = 0;
    for (unsigned i = 0; i + 1 < msg_len; i++)
        sum += msg[i];
    if (sum != msg[msg_len - 1]) {
        CHECK(interrupting, "checksum of the request");
        return;
    }
    memcpy(ecu.last, msg, msg_len);
    ecu.last_len = msg_len;

    uint64_t t = t_tx_end + ecu.p2 * MS;
    unsigned head = ecu.kind == ISO || msg[0] & 0x3F ? 3 : 4;
    const uint8_t *d = msg + head;
    unsigned n = msg_len - head - 1;
    if (t_pulse) { /* the message right after a fast init */
        t_pulse = 0;
        if (ecu.kind == KWP_FAST && n == 1 && d[0] == 0x81) {
            uint8_t r[] = {0xC1, ecu.keys[0], ecu.keys[1]};
            ecu.session = true;
            ecu.inits++;
            ecu_send(t, r, 3);
        }
        return;
    }
    if (!ecu.session || ecu.silent)
        return;
    if (d[0] == 0x3E) {
        uint8_t r[] = {0x7E};
        ecu.wakes++;
        ecu_send(t, r, 1);
        return;
    }
    ecu.requests++;
    for (unsigned i = 0; i < ecu.pending; i++) {
        uint8_t r[] = {0x7F, d[0], 0x78};
        t = ecu_send(t, r, 3) + 2000 * MS;
    }
    if (ecu.answer) {
        ecu.answer(t, d, n);
    } else if (d[0] == 1 && d[1] == 0) {
        uint8_t r[] = {0x41, 0x00, 0xBE, 0x3E, 0xB8, 0x11};
        ecu_send(t, r, sizeof r);
    } else if (d[0] == 9) { /* five messages, as for a VIN */
        for (uint8_t i = 1; i <= 5; i++) {
            uint8_t r[] = {0x49, 0x02, i, 0x31, 0x32, 0x33, 0x34};
            t = ecu_send(t, r, sizeof r) + 30 * MS;
        }
    } else if (d[0] == 0x21) { /* long, with a length byte */
        uint8_t r[100];
        for (unsigned i = 0; i < sizeof r; i++)
            r[i] = (uint8_t)i;
        r[0] = 0x61;
        ecu_send(t, r, sizeof r);
    }
}

static void ecu_poll(void)
{
    if (ecu.session && now > t_quiet + 5000 * MS)
        ecu.session = false; /* P3max */
    if (msg_len && now > t_tx_end + 8 * MS) {
        ecu_message();
        msg_len = 0;
    }
    if (t_address && now >= t_address + (200 * address_bits + 100) * MS) { /* mid-bit */
        if (!address_bits)
            CHECK(low, "start bit");
        else if (address_bits <= 8)
            address |= (uint8_t)(!low << (address_bits - 1));
        else
            CHECK(!low, "stop bit");
        if (++address_bits == 10) {
            t_address = 0;
            if ((ecu.kind == ISO || ecu.kind == KWP_SLOW) && address == 0x33) {
                uint64_t t = now + 100 * MS + 100 * MS; /* rest of the stop bit, W1 */
                queue(t, 0x55);
                queue(t += 10 * MS, ecu.keys[0]);
                queue(t += 10 * MS, ecu.keys[1]);
                t_keys = t;
                expect_ack = true;
            }
        }
    }
}

/* The T49's side of the line */
void kline_hal_init(void) {}

void kline_hal_low(bool want)
{
    if (want == low)
        return;
    low = want;
    if (low && !t_address) {
        CHECK(now >= t_quiet + 300 * MS, "init %llu us after the last activity",
              (unsigned long long)(now - t_quiet));
        t_pulse = 0;
        address = 0;
        address_bits = 0;
        t_address = now;
    } else if (!low && t_address && now - t_address < 100 * MS) {
        uint64_t us = now - t_address;
        CHECK(interrupting || (us >= 24000 && us <= 26000), "fast init low for %llu us", (unsigned long long)us);
        t_pulse = now;
        t_address = 0;
    }
    t_edge = t_quiet = now;
}

void kline_hal_tx(uint8_t b)
{
    if (expect_ack) {
        expect_ack = false;
        CHECK(now >= t_keys + 25 * MS && now + BYTE <= t_keys + 50 * MS, "W4 is %llu us",
              (unsigned long long)(now - t_keys));
        if (b == (uint8_t)~ecu.keys[1]) {
            ecu.session = true;
            ecu.inits++;
            queue(now + BYTE, b);
            queue(now + BYTE + 30 * MS, 0xCC);
        }
        return;
    }
    if (!msg_len && t_pulse) {
        uint64_t high = now - t_pulse;
        CHECK(high >= 24000 && high <= 26000, "fast init high for %llu us", (unsigned long long)high);
    } else if (!msg_len) {
        CHECK(now >= t_quiet + 55 * MS, "P3 is %llu us", (unsigned long long)(now - t_quiet));
    } else {
        CHECK(now >= t_tx_end + 4900, "P4 is %llu us", (unsigned long long)(now - t_tx_end));
    }
    msg[msg_len++] = b;
    t_tx_end = now + BYTE;
    queue(t_tx_end, b); /* the echo */
}

bool kline_hal_rx(uint8_t *b)
{
    if (wire_r == wire_w || now < wire[wire_r].t)
        return false;
    *b = wire[wire_r++].b;
    if (wire_r == wire_w)
        wire_r = wire_w = 0;
    return true;
}

void ecu_forget_init(void)
{
    t_address = 0;
    expect_ack = false;
}

void ecu_plug_in(enum ecu_kind kind, uint8_t k1, uint8_t k2)
{
    memset(&ecu, 0, sizeof ecu);
    ecu.kind = kind;
    ecu.keys[0] = k1;
    ecu.keys[1] = k2;
    ecu.p2 = 30;
    ecu_forget_init();
    t_pulse = 0;
    msg_len = 0;
}

void step(void (*poll)(void))
{
    now += STEP;
    board_ms = (uint32_t)(now / 1000);
    ecu_poll();
    poll();
}

/* Runs ELM327 mode (src/elm.c, src/kline.c) on the PC, against a simulated ECU
 * that insists on the timing of ISO 9141-2 and ISO 14230-2. See tests/run.sh. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "elm.h"
#include "kline.h"
#include "kline_hal.h"
#include "usb_cdc.h"

#define STEP 20u /* us per pass of the main loop */
#define BYTE 960u
#define MS 1000ull

static uint64_t now; /* us */
uint32_t board_ms;
gpio_t supply_port = {1};
uint32_t cycles(void) { return (uint32_t)(now * CYCLES_PER_US); }
uint32_t board_us(void) { return (uint32_t)now; }

static int failures;
#define CHECK(c, ...) \
    do { if (!(c)) { failures++; printf("FAILED %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); puts(""); } } while (0)

/* USB */
static char in[512], out[8192];
static size_t in_r, in_w, out_n;
uint32_t usb_read(unsigned port, uint8_t *dst, uint32_t max)
{
    uint32_t n = 0;
    (void)port;
    while (n < max && in_r < in_w)
        dst[n++] = (uint8_t)in[in_r++];
    return n;
}
uint32_t usb_write(unsigned port, const uint8_t *src, uint32_t len)
{
    (void)port;
    if (out_n + len >= sizeof out)
        abort();
    memcpy(out + out_n, src, len);
    out[out_n += len] = 0;
    return len;
}
uint32_t usb_room(unsigned port) { (void)port; return 1024; }
bool usb_open(unsigned port) { (void)port; return true; }
bool usb_take_break(void) { return false; }

/* The ECU */
enum ecu_kind { NONE, ISO, KWP_SLOW, KWP_FAST };
static struct {
    enum ecu_kind kind;
    bool session;
    bool silent;          /* answers inits only */
    bool corrupt;         /* wrong checksums */
    unsigned pending;     /* "response pending" messages before the reply */
    unsigned p2;          /* ms */
    uint8_t keys[2];
    unsigned inits, requests, wakes;
    uint8_t last[64];     /* the last message, checksum included */
    unsigned last_len;
} ecu;

/* Bytes on their way to the T49's receiver, in order of time */
static struct { uint64_t t; uint8_t b; } wire[1024];
static unsigned wire_r, wire_w;
static uint64_t t_quiet;  /* end of the last activity on the line */
static uint8_t msg[64];   /* from the tester */
static unsigned msg_len;
static uint64_t t_tx_end;

static bool low;
static uint64_t t_edge;
static uint64_t t_address; /* start of a 5-baud address; 0 = none */
static unsigned address_bits;
static uint8_t address;
static bool expect_ack;
static uint64_t t_keys;
static uint64_t t_pulse;   /* end of a good low pulse */
static bool interrupting;  /* the test cuts messages and pulses short */

static void queue(uint64_t t, uint8_t b)
{
    wire[wire_w].t = t;
    wire[wire_w++].b = b;
    if (wire_w == sizeof wire / sizeof *wire)
        abort();
    if (t > t_quiet)
        t_quiet = t;
}

/* Returns when it ends. */
static uint64_t ecu_send(uint64_t t, const uint8_t *d, unsigned n)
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
    if (d[0] == 1 && d[1] == 0) {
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

/* The test */
static void step(void)
{
    now += STEP;
    board_ms = (uint32_t)(now / 1000);
    ecu_poll();
    elm_poll();
}

static void run_ms(unsigned ms)
{
    for (uint64_t end = now + ms * MS; now < end;)
        step();
}

static void type(const char *s)
{
    size_t n = strlen(s);
    if (in_r == in_w)
        in_r = in_w = 0;
    memcpy(in + in_w, s, n);
    in_w += n;
}

static void until_prompt(void)
{
    for (uint64_t end = now + 30000 * MS; now < end;) {
        step();
        if (out_n && out[out_n - 1] == '>')
            return;
    }
    CHECK(0, "no prompt");
}

static const char *visible(const char *s)
{
    static char b[4][4096];
    static unsigned i;
    char *p = b[i = (i + 1) % 4];
    char *start = p;
    for (; *s; s++) {
        if (*s == '\r') { *p++ = '\\'; *p++ = 'r'; }
        else if (*s == '\n') { *p++ = '\\'; *p++ = 'n'; }
        else *p++ = *s;
    }
    *p = 0;
    return start;
}

static void expect_at(int line, const char *send, const char *want)
{
    out_n = 0;
    out[0] = 0;
    type(send);
    until_prompt();
    if (strcmp(out, want)) {
        failures++;
        printf("FAILED line %d: sent \"%s\"\n   got \"%s\"\n  want \"%s\"\n",
               line, visible(send), visible(out), visible(want));
    }
}
#define EXPECT(send, want) expect_at(__LINE__, send, want)

static void plug_in(enum ecu_kind kind, uint8_t k1, uint8_t k2)
{
    kline_abort();
    run_ms(6000);
    memset(&ecu, 0, sizeof ecu);
    ecu.kind = kind;
    ecu.keys[0] = k1;
    ecu.keys[1] = k2;
    ecu.p2 = 30;
    expect_ack = false;
    t_address = t_pulse = 0;
    msg_len = 0;
    elm_start();
    EXPECT("ATE0\r", "ATE0\rOK\r\r>");
}

#define REPLY "41 00 BE 3E B8 11 \r\r>"

static void test_commands(void)
{
    plug_in(NONE, 0, 0);
    EXPECT("ATZ\r", "\r\rELM327 v1.4b\r\r>");
    EXPECT("at i\r", "at i\rELM327 v1.4b\r\r>"); /* echo is on again */
    EXPECT("\x7f\x7f\r", "\x7f\x7f\r?\r\r>"); /* python-OBD looks for the speed like this */
    EXPECT("ATL1\r", "ATL1\rOK\r\n\r\n>");
    EXPECT("ATE0\r\n", "ATE0\r\nOK\r\n\r\n>");
    EXPECT("ATL0\r\n", "OK\r\r>");
    EXPECT("ATDP\r", "AUTO\r\r>");
    EXPECT("ATDPN\r", "A0\r\r>");
    EXPECT("\r", "A0\r\r>"); /* repeats */
    EXPECT("ATSPA5\r", "OK\r\r>");
    EXPECT("ATDPN\r", "A5\r\r>");
    EXPECT("AT SP 3\r", "OK\r\r>");
    EXPECT("ATDP\r", "ISO 9141-2\r\r>");
    EXPECT("ATSPD\r", "?\r\r>");
    EXPECT("ATKW\r", "1:-- 2:--\r\r>");
    EXPECT("ATRV\r", "12.0V\r\r>");
    EXPECT("ATFI\r", "?\r\r>"); /* only with protocol 5 */
    EXPECT("ATSH7DF\r", "?\r\r>");
    EXPECT("ATMA\r", "?\r\r>");
    EXPECT("ATCAF1\r", "OK\r\r>");
    EXPECT("AT\r", "?\r\r>");
    EXPECT("01 0G\r", "?\r\r>");
    EXPECT("1\r", "?\r\r>");
    EXPECT("0102030405060708\r", "?\r\r>"); /* 8 bytes need AT AL */
    char longer[120];
    memset(longer, '0', sizeof longer);
    longer[100] = '\r';
    longer[101] = 0;
    EXPECT(longer, "?\r\r>");
    EXPECT("ATSP6\r", "OK\r\r>");
    EXPECT("0100\r", "UNABLE TO CONNECT\r\r>");
    out_n = 0;
    type("01");
    until_prompt(); /* gives up on an unfinished command */
    CHECK(!strcmp(out, "?\r\r>"), "unfinished: %s", visible(out));
    EXPECT("ATSP5\r", "OK\r\r>");
    EXPECT("0100\r", "BUS INIT: ERROR\r\r>");
    EXPECT("ATSP4\r", "OK\r\r>");
    EXPECT("0100\r", "BUS INIT: ...ERROR\r\r>");
    EXPECT("ATSP0\r", "OK\r\r>");
    EXPECT("0100\r", "SEARCHING...\rUNABLE TO CONNECT\r\r>");
    EXPECT("ATDPN\r", "A0\r\r>");
}

static void test_iso(void)
{
    plug_in(ISO, 0x08, 0x08);
    EXPECT("0100\r", "SEARCHING...\r" REPLY);
    EXPECT("ATDP\r", "AUTO, ISO 9141-2\r\r>");
    EXPECT("ATKW\r", "1:08 2:08\r\r>");
    EXPECT("ATH1\r", "OK\r\r>");
    EXPECT("0100\r", "48 6B 10 41 00 BE 3E B8 11 C9 \r\r>");
    EXPECT("ATS0\r", "OK\r\r>");
    EXPECT("0100\r", "486B104100BE3EB811C9\r\r>");
    EXPECT("ATH0\r", "OK\r\r>");
    EXPECT("0902\r", "49020131323334\r49020231323334\r49020331323334\r"
                     "49020431323334\r49020531323334\r\r>");
    EXPECT("09025\r", "49020131323334\r49020231323334\r49020331323334\r"
                      "49020431323334\r49020531323334\r\r>");
    run_ms(20000);
    CHECK(ecu.session && ecu.inits == 1, "session kept alive, %u inits", ecu.inits);
    ecu.corrupt = true;
    EXPECT("0100\r", "486B104100BE3EB811CA<DATA ERROR\r\r>");
    ecu.corrupt = false;
    EXPECT("ATSP4\r", "OK\r\r>");
    EXPECT("0100\r", "BUS INIT: ...ERROR\r\r>"); /* wrong key bytes */

    plug_in(ISO, 0x94, 0x94);
    ecu.p2 = 0; /* such an ECU may answer at once */
    EXPECT("ATSP3\r", "OK\r\r>");
    EXPECT("0100\r", "BUS INIT: ...OK\r" REPLY);
    EXPECT("0105\r", "NO DATA\r\r>");
}

static void test_kwp(void)
{
    static const uint8_t request[] = {0xC2, 0x33, 0xF1, 0x01, 0x00, 0xE7};
    static const uint8_t physical[] = {0x82, 0x10, 0xF1, 0x01, 0x00, 0x84};
    static const uint8_t four[] = {0x80, 0x10, 0xF1, 0x02, 0x01, 0x00, 0x84};

    plug_in(KWP_SLOW, 0xE9, 0x8F);
    EXPECT("0100\r", "SEARCHING...\r" REPLY);
    EXPECT("ATDPN\r", "A4\r\r>");

    plug_in(KWP_FAST, 0xE9, 0x8F);
    EXPECT("0100\r", "SEARCHING...\r" REPLY);
    EXPECT("ATDP\r", "AUTO, ISO 14230-4 (KWP FAST)\r\r>");
    CHECK(ecu.last_len == 6 && !memcmp(ecu.last, request, 6), "request header");
    EXPECT("ATH1\r", "OK\r\r>");
    EXPECT("0100\r", "86 F1 10 41 00 BE 3E B8 11 8D \r\r>");
    EXPECT("ATSRF2\r", "OK\r\r>");
    EXPECT("0100\r", "NO DATA\r\r>");
    EXPECT("ATAR\r", "OK\r\r>");
    EXPECT("ATH0\r", "OK\r\r>");

    /* Kept alive while idle, and while a command is only half typed */
    run_ms(12000);
    type("01");
    run_ms(12000);
    EXPECT("00\r", REPLY);
    CHECK(ecu.inits == 1 && ecu.wakes >= 6, "%u inits, %u wakeups", ecu.inits, ecu.wakes);

    EXPECT("ATSH 82 10 F1\r", "OK\r\r>");
    EXPECT("0100\r", REPLY);
    CHECK(ecu.last_len == 6 && !memcmp(ecu.last, physical, 6), "physical header");
    EXPECT("ATSH 80 10 F1\r", "OK\r\r>");
    EXPECT("0100\r", REPLY);
    CHECK(ecu.last_len == 7 && !memcmp(ecu.last, four, 7), "four-byte header");

    ecu.pending = 3;
    EXPECT("0100\r", "7F 01 78 \r7F 01 78 \r7F 01 78 \r" REPLY);
    EXPECT("01001\r", "7F 01 78 \r7F 01 78 \r7F 01 78 \r" REPLY);
    ecu.pending = 0;

    out_n = 0;
    type("2101\r");
    until_prompt();
    CHECK(out_n == 100 * 3 + 3 && !strncmp(out, "61 01 02 ", 9), "long reply, %zu", out_n);

    /* The count makes it return without waiting for more */
    uint64_t t0 = now;
    EXPECT("0100\r", REPLY);
    uint64_t t1 = now;
    run_ms(100);
    uint64_t t2 = now;
    EXPECT("0100 1\r", REPLY);
    CHECK(now - t2 + 50 * MS < t1 - t0, "count: %llu against %llu us",
          (unsigned long long)(now - t2), (unsigned long long)(t1 - t0));

    /* The car is switched off, then on again */
    ecu.session = false;
    run_ms(4000);
    EXPECT("0100\r", "SEARCHING...\r" REPLY);
    CHECK(ecu.inits == 2, "%u inits after the car came back", ecu.inits);

    EXPECT("ATSP5\r", "OK\r\r>");
    EXPECT("ATFI\r", "BUS INIT: OK\r\r>");
    EXPECT("0100\r", REPLY);
    EXPECT("ATPC\r", "OK\r\r>");
    EXPECT("0100\r", "BUS INIT: OK\r" REPLY);
    EXPECT("ATR0\r", "OK\r\r>");
    EXPECT("0100\r", "\r>");
    run_ms(300);
    CHECK(ecu.requests && out_n == 2, "no reply with AT R0");
}

static void test_stop(void)
{
    plug_in(KWP_FAST, 0xE9, 0x8F);
    interrupting = true;
    /* At many moments of the search, init and request */
    for (unsigned ms = 1; ms < 4500; ms += 37) {
        EXPECT("ATPC\r", "OK\r\r>");
        EXPECT("ATSP0\r", "OK\r\r>");
        out_n = 0;
        type("0100\r");
        run_ms(ms);
        if (out[out_n - 1] == '>')
            continue; /* it was faster */
        type("x");
        until_prompt();
        CHECK(strstr(out, "\rSTOPPED\r\r>"), "%u ms: %s", ms, visible(out));
        CHECK(!low, "%u ms: line released", ms);
        t_address = 0;
        expect_ack = false;
    }
    run_ms(400);
    interrupting = false;
    EXPECT("ATSP5\r", "OK\r\r>");
    EXPECT("0100\r", "BUS INIT: OK\r" REPLY);

    /* Also right after a wakeup message */
    run_ms(3500);
    EXPECT("ATSP5\r", "OK\r\r>");
    out_n = 0;
    type("0100\r");
    run_ms(100);
    type(" ");
    until_prompt();
    CHECK(!strcmp(out, "BUS INIT: \rSTOPPED\r\r>"), "after a wakeup: %s", visible(out));
}

int main(void)
{
    now = 1000 * MS;
    kline_init();
    test_commands();
    test_iso();
    test_kwp();
    test_stop();
    printf(failures ? "%d FAILED\n" : "ELM327 mode: all tests passed\n", failures);
    return failures != 0;
}

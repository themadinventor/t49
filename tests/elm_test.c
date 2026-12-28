/* Runs ELM327 mode (src/elm.c, src/kline.c) on the PC, against the simulated ECU
 * of ecu.c. See tests/run.sh. */
#include <stdlib.h>
#include <string.h>
#include "ecu.h"
#include "elm.h"
#include "kline.h"
#include "usb_cdc.h"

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

/* The test */
static void run_ms(unsigned ms)
{
    for (uint64_t end = now + ms * MS; now < end;)
        step(elm_poll);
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
        step(elm_poll);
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
    ecu_plug_in(kind, k1, k2);
    elm_start(&elm_usb, true);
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
        ecu_forget_init();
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
    elm_start(&elm_usb, false);
    test_commands();
    test_iso();
    test_kwp();
    test_stop();
    printf(failures ? "%d FAILED\n" : "ELM327 mode: all tests passed\n", failures);
    return failures != 0;
}

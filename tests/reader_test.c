/* Runs reader mode (src/reader.c, on top of src/elm.c and src/kline.c) on the PC,
 * against the simulated ECU of ecu.c. Shows its screens with -v. See tests/run.sh. */
#include <string.h>
#include "display.h"
#include "ecu.h"
#include "kline.h"
#include "reader.h"
#include "usb_cdc.h"

/* Nothing here may use the USB port. */
uint32_t usb_read(unsigned p, uint8_t *d, uint32_t n) { (void)p, (void)d, (void)n; CHECK(0, "USB read"); return 0; }
uint32_t usb_write(unsigned p, const uint8_t *s, uint32_t n) { (void)p, (void)s, (void)n; CHECK(0, "USB write"); return 0; }
uint32_t usb_room(unsigned p) { (void)p; return 0; }
bool usb_take_break(void) { return false; }

/* The display */
static char screen[DISPLAY_ROWS][DISPLAY_COLS + 1];
static unsigned drawn_now;
void display_char(unsigned col, unsigned row, char c, uint16_t fg, uint16_t bg)
{
    (void)fg, (void)bg;
    CHECK(col < DISPLAY_COLS && row < DISPLAY_ROWS && c >= ' ' && c <= '~', "character %d at %u, %u", c, col, row);
    screen[row][col] = c;
    drawn_now++;
}
void display_clear(uint16_t colour)
{
    (void)colour;
    for (unsigned r = 0; r < DISPLAY_ROWS; r++)
        memset(screen[r], ' ', DISPLAY_COLS);
}

/* The car */
static struct {
    uint8_t stored[24], pending[8]; /* two bytes for each code */
    unsigned stored_len, pending_len;
    unsigned count;        /* as PID 01 tells */
    bool light;
    bool quiet_if_none;    /* does not answer when there are no codes */
    bool no_pending;       /* refuses service 07 */
    unsigned lose;         /* codes messages to leave out */
    unsigned rpm;
    unsigned seen[256];    /* requests per service */
} car;

static void send_codes(uint64_t t, uint8_t service, const uint8_t *codes, unsigned len)
{
    if (!len && car.quiet_if_none)
        return;
    for (unsigned i = 0; i == 0 || i < len; i += 6) { /* three in each message */
        uint8_t r[7] = {(uint8_t)(service | 0x40)};
        memcpy(r + 1, codes + i, len - i < 6 ? len - i : 6);
        if (i / 6 >= car.lose)
            t = ecu_send(t, r, sizeof r) + 30 * MS;
    }
}

static void answer(uint64_t t, const uint8_t *d, unsigned n)
{
    car.seen[d[0]]++;
    if (d[0] == 3) {
        CHECK(n == 1, "service 03 with %u bytes", n);
        send_codes(t, 3, car.stored, car.stored_len);
    } else if (d[0] == 7 && car.no_pending) {
        ecu_send(t, (uint8_t[]){0x7F, 7, 0x11}, 3);
    } else if (d[0] == 7) {
        send_codes(t, 7, car.pending, car.pending_len);
    } else if (d[0] == 1) {
        uint8_t r[6] = {0x41, d[1]};
        unsigned len = 3;
        CHECK(n == 2, "service 01 with %u bytes", n);
        switch (d[1]) {
        case 0x00: memcpy(r + 2, "\xBE\x3E\xB8\x11", 4); len = 6; break;
        case 0x20: memcpy(r + 2, "\x80\x00\x00\x01", 4); len = 6; break;
        case 0x40: memcpy(r + 2, "\x40\x00\x00\x00", 4); len = 6; break;
        case 0x01: r[2] = (uint8_t)(car.light << 7 | car.count); len = 6; break;
        case 0x04: r[2] = 255; break;
        case 0x05: r[2] = 10; break;  /* -30 C */
        case 0x06: r[2] = 125; break; /* -2.3 % */
        case 0x07: r[2] = 128; break; /* 0.0 % */
        case 0x0C: r[2] = (uint8_t)(car.rpm * 4 >> 8); r[3] = (uint8_t)(car.rpm * 4); len = 4; break;
        case 0x0E: r[2] = 148; break; /* 10.0 deg */
        case 0x14: r[2] = 1; r[3] = 0xFF; len = 4; break; /* 0.005 V */
        case 0x42: r[2] = 0x36; r[3] = 0xB0; len = 4; break; /* 14.00 V */
        default: r[2] = 50; break;
        }
        ecu_send(t, r, len);
    } else {
        CHECK(0, "service %02X must not be used", d[0]);
    }
}

/* The test */
static bool verbose;

static void poll(void)
{
    drawn_now = 0;
    reader_poll();
    reader_draw();
    CHECK(drawn_now <= 1, "%u characters at once", drawn_now);
}

static void run_ms(unsigned ms)
{
    for (uint64_t end = now + ms * MS; now < end;)
        step(poll);
}

static void show(const char *title)
{
    if (!verbose)
        return;
    printf("--- %s\n", title);
    for (unsigned r = 0; r < DISPLAY_ROWS; r++)
        printf("|%s|\n", screen[r]);
}

/* Row must hold the text, whatever the spaces */
static void row_is(int line, unsigned row, const char *want)
{
    char got[DISPLAY_COLS + 1], *q = got;
    for (const char *p = screen[row]; *p; p++)
        if (*p != ' ' || (q > got && q[-1] != ' '))
            *q++ = *p;
    while (q > got && q[-1] == ' ')
        q--;
    *q = 0;
    if (strcmp(got, want)) {
        failures++;
        printf("FAILED line %d: row %u is \"%s\", not \"%s\"\n", line, row, got, want);
    }
}
#define ROW(row, want) row_is(__LINE__, row, want)

static void plug_in(enum ecu_kind kind, uint8_t k1, uint8_t k2)
{
    run_ms(6000);
    ecu_plug_in(kind, k1, k2);
    ecu.answer = answer;
    memset(&car, 0, sizeof car);
    car.rpm = 850;
}

static void test_codes(void)
{
    static const uint8_t codes[] = {0x01, 0x71, 0x41, 0x23, 0x9A, 0xBC, 0xE0, 0x73};
    plug_in(KWP_FAST, 0xE9, 0x8F);
    memcpy(car.stored, codes, 8);
    car.stored_len = 8;
    car.count = 4;
    car.light = true;
    memcpy(car.pending, codes, 2);
    car.pending_len = 2;
    reader_start();
    run_ms(4000);
    show("codes");
    ROW(0, "Trouble codes 1/3");
    ROW(1, "Warning light on, 4 codes");
    ROW(3, "Stored 4");
    ROW(4, "P0171 C0123 B1ABC U2073");
    ROW(8, "Pending 1");
    ROW(9, "P0171");
    CHECK(ecu.inits == 1 && car.seen[3] == 1 && car.seen[7] == 1, "read once: %u inits", ecu.inits);

    /* The codes stay until ENTER, but the light is followed */
    car.stored_len = car.pending_len = car.count = 0;
    car.light = false;
    run_ms(2000);
    ROW(1, "Warning light off, 0 codes");
    ROW(3, "Stored 4");
    reader_press(true);
    run_ms(2000);
    show("no codes");
    ROW(3, "Stored none");
    ROW(4, "");
    ROW(8, "Pending none");

    /* Pressed at any moment of the reading */
    memcpy(car.stored, codes, 8);
    car.stored_len = 8;
    car.count = 4;
    for (unsigned ms = 0; ms < 1000; ms += 13) {
        reader_press(true);
        run_ms(ms);
        reader_press(true);
        run_ms(1800);
        ROW(3, "Stored 4");
        ROW(4, "P0171 C0123 B1ABC U2073");
    }

    car.lose = 1;
    reader_press(true);
    run_ms(2000);
    show("a message was lost");
    ROW(3, "Stored 1 incomplete");
    car.lose = 0;
    ecu.pending = 1; /* "response pending" first */
    reader_press(true);
    run_ms(25000);
    ROW(3, "Stored 4");
    ecu.pending = 0;

    /* No answer: means no codes only if the count agrees */
    run_ms(3000);
    car.quiet_if_none = true;
    car.stored_len = 0;
    car.count = 0;
    reader_press(true);
    run_ms(4000);
    show("ECU does not answer without codes");
    ROW(3, "Stored none");
    ROW(8, "Pending no valid answer");
    car.count = 2;
    reader_press(true);
    run_ms(4000);
    ROW(3, "Stored no valid answer");
    car.no_pending = true;
    reader_press(true);
    run_ms(4000);
    ROW(8, "Pending not supported");

    /* More than fit */
    car.no_pending = car.quiet_if_none = false;
    car.stored_len = 24;
    memset(car.stored, 0x11, 24);
    car.count = 12;
    reader_press(true);
    run_ms(4000);
    ROW(3, "Stored 12");
    ROW(6, "P1111 P1111");
}

static void test_values(void)
{
    plug_in(ISO, 0x08, 0x08);
    reader_start();
    run_ms(9000);
    ROW(0, "Trouble codes 1/3");
    reader_press(false);
    run_ms(4000);
    show("values");
    ROW(0, "Live values 2/3");
    ROW(2, "Engine speed 850 rpm");
    ROW(4, "Coolant -30 C");
    ROW(6, "Engine load 100 %");
    ROW(9, "Ignition advance 10.0 deg");
    ROW(10, "Fuel trim 1 short -2.3 %");
    car.rpm = 6500;
    unsigned requests = car.seen[1];
    run_ms(4000);
    if (verbose)
        printf("%u requests in 4 s\n", car.seen[1] - requests);
    ROW(2, "Engine speed 6500 rpm");
    reader_press(false);
    run_ms(4000);
    show("more values");
    ROW(0, "Live values 3/3");
    ROW(2, "Fuel trim 1 long 0.0 %");
    ROW(3, "O2 sensor 1 0.005 V");
    ROW(5, "ECU voltage 14.00 V");
    ROW(6, "Since light on -- km"); /* the reply was too short */
    reader_press(false);
    run_ms(500);
    ROW(0, "Trouble codes 1/3");
    for (unsigned ms = 0; ms < 700; ms += 11) { /* leaving a page in mid-request */
        reader_press(false);
        run_ms(ms);
    }
    CHECK(ecu.inits == 1, "%u inits", ecu.inits);

    /* A covered part of the screen */
    run_ms(2000);
    char before[sizeof screen];
    memcpy(before, screen[0], sizeof screen);
    for (unsigned r = 2; r < 9; r++)
        for (unsigned c = 3; c < 29; c++) {
            screen[r][c] = '#';
            reader_restore(c, r);
        }
    run_ms(500);
    for (unsigned r = 0; r < DISPLAY_ROWS; r++)
        CHECK(!strchr(screen[r], '#'), "row %u restored", r);
}

static void test_connection(void)
{
    plug_in(KWP_SLOW, 0xE9, 0x8F);
    reader_start();
    run_ms(9000);
    ROW(3, "Stored none");

    ecu.silent = true; /* the ignition is switched off */
    ecu.session = false;
    run_ms(5000);
    show("ignition off");
    ROW(3, "No answer from the car");
    run_ms(10000);
    ROW(3, "No answer from the car");
    ecu.silent = false;
    run_ms(15000);
    ROW(0, "Trouble codes 1/3");
    CHECK(ecu.inits >= 2, "connected again");

    interrupting = true;
    supply_port.IDR = 0;
    run_ms(500);
    show("unplugged");
    ROW(3, "No 12 V");
    CHECK(!low, "line released");
    interrupting = false;
    ecu.session = false;
    run_ms(1000);
    supply_port.IDR = 1;
    run_ms(500);
    ROW(3, "Connecting...");
    run_ms(9000);
    ROW(3, "Stored none");

    ecu.corrupt = true;
    run_ms(3000);
    ROW(3, "No answer from the car");
}

int main(int argc, char **argv)
{
    verbose = argc > 1 && !strcmp(argv[1], "-v");
    now = 1000 * MS;
    ecu_plug_in(NONE, 0, 0);
    kline_init();
    reader_start();
    test_codes();
    test_values();
    test_connection();
    printf(failures ? "%d FAILED\n" : "Reader mode: all tests passed\n", failures);
    return failures != 0;
}

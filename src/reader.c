/* Sends its requests as text through ELM327 mode's code, which finds the protocol,
 * keeps the timing and checks the messages. */
#include "reader.h"
#include <string.h>
#include "board.h"
#include "display.h"
#include "elm.h"
#include "kline.h"

#define T_RETRY 2000  /* ms between attempts to connect */
#define T_STATUS 1000 /* between looks at the warning light */
#define TRIES 3       /* for one request; after that the car is gone */

#define BLACK RGB(0, 0, 0)
#define WHITE RGB(255, 255, 255)
#define GREY  RGB(150, 150, 150)
#define GREEN RGB(0, 230, 0)
#define AMBER RGB(255, 180, 0)
#define RED   RGB(255, 60, 40)

/* Live values */

static const struct param {
    uint8_t pid, bytes;
    const char *name, *unit;
    uint16_t mul, div; /* shown = raw * mul / div - offset, */
    uint16_t offset;
    uint8_t decimals;  /* with the last digits after the point */
} params[] = {
    {0x0C, 2, "Engine speed", "rpm", 1, 4, 0, 0},
    {0x0D, 1, "Speed", "km/h", 1, 1, 0, 0},
    {0x05, 1, "Coolant", "C", 1, 1, 40, 0},
    {0x0F, 1, "Intake air", "C", 1, 1, 40, 0},
    {0x04, 1, "Engine load", "%", 100, 255, 0, 0},
    {0x11, 1, "Throttle", "%", 100, 255, 0, 0},
    {0x0B, 1, "Intake pressure", "kPa", 1, 1, 0, 0},
    {0x10, 2, "Air flow", "g/s", 1, 1, 0, 2},
    {0x0E, 1, "Ignition advance", "deg", 5, 1, 640, 1},
    {0x06, 1, "Fuel trim 1 short", "%", 1000, 128, 1000, 1},
    {0x07, 1, "Fuel trim 1 long", "%", 1000, 128, 1000, 1},
    {0x08, 1, "Fuel trim 2 short", "%", 1000, 128, 1000, 1},
    {0x09, 1, "Fuel trim 2 long", "%", 1000, 128, 1000, 1},
    {0x0A, 1, "Fuel pressure", "kPa", 3, 1, 0, 0},
    {0x14, 1, "O2 sensor 1", "V", 5, 1, 0, 3},
    {0x15, 1, "O2 sensor 2", "V", 5, 1, 0, 3},
    {0x42, 2, "ECU voltage", "V", 1, 10, 0, 2},
    {0x2F, 1, "Fuel level", "%", 100, 255, 0, 0},
    {0x46, 1, "Outside air", "C", 1, 1, 40, 0},
    {0x5C, 1, "Oil", "C", 1, 1, 40, 0},
    {0x33, 1, "Air pressure", "kPa", 1, 1, 0, 0},
    {0x1F, 2, "Running time", "s", 1, 1, 0, 0},
    {0x21, 2, "Since light on", "km", 1, 1, 0, 0},
    {0x31, 2, "Since clearing", "km", 1, 1, 0, 0},
};
#define PARAMS (sizeof params / sizeof *params)
#define PER_PAGE 9u
#define VALUE_LEN 8 /* "-1234.5" */

static uint8_t shown[PARAMS]; /* the ones this car has */
static unsigned shown_count;
static char value[PER_PAGE][VALUE_LEN]; /* on this page; empty = not known */
static unsigned page; /* 0: trouble codes */
static unsigned next_value;

/* Trouble codes */

#define CODES_MAX 15
#define PER_ROW 5u
enum list_state { WAITING, COMPLETE, INCOMPLETE, NO_ANSWER, NOT_SUPPORTED };
static struct list {
    enum list_state state;
    unsigned count; /* may be more than fit in here */
    uint16_t code[CODES_MAX];
} stored, pending;

static struct { bool known, light; unsigned codes; } status, new_status;

/* The conversation */

static enum { NO_SUPPLY, CONNECTING, CONNECTED, NO_CAR } state;
static enum { IDLE, SETUP, SUPPORT, STATUS, STORED, PENDING, LIVE } step;
static unsigned part;      /* of SETUP and SUPPORT */
static bool ask_status;    /* now, not when T_STATUS is over */
static bool read_codes;    /* stored and pending codes are still to be read */
static bool again;         /* ENTER was pressed: read all codes again */
static bool no_answer;     /* the last attempt to connect failed */
static uint32_t t_state, t_status;
static uint32_t supported[3]; /* from PIDs 00, 20 and 40; bit 31 is the first */

static bool busy, prompt;
static char command[8];
static unsigned command_pos;
static uint8_t service, pid;
static unsigned tries;
static unsigned request_page; /* the page when a value was asked for */

static char line[120]; /* of the reply */
static unsigned line_len;
static bool answered, refused, damaged, failed;
static uint32_t raw; /* the value in the answer */

/* The screen: what it should show and what it does. High byte: colour, low byte:
 * character. 0 in drawn[]: not known. */
enum { C_WHITE, C_GREY, C_GREEN, C_AMBER, C_RED };
static const uint16_t colours[] = {WHITE, GREY, GREEN, AMBER, RED};
#define CELLS (DISPLAY_COLS * DISPLAY_ROWS)
static uint16_t want[CELLS], drawn[CELLS];
static unsigned cursor; /* next cell to check */
static bool dirty;      /* want[] must be made again */

static void text(unsigned col, unsigned row, const char *s, unsigned colour)
{
    while (*s && col < DISPLAY_COLS)
        want[row * DISPLAY_COLS + col++] = (uint16_t)(colour << 8 | (uint8_t)*s++);
}

/* Decimal, with a point before the last digits. Returns b. */
static char *number(char b[12], int32_t v, unsigned decimals)
{
    char r[12];
    unsigned n = 0, out = 0;
    uint32_t u = v < 0 ? 0u - (uint32_t)v : (uint32_t)v;
    do {
        if (n && n == decimals)
            r[n++] = '.', decimals = 0;
        r[n++] = (char)('0' + u % 10);
        u /= 10;
    } while (u || decimals >= n);
    if (v < 0)
        r[n++] = '-';
    while (n)
        b[out++] = r[--n];
    b[out] = 0;
    return b;
}

static void show_list(unsigned row, unsigned rows, const char *name, const struct list *l)
{
    static const char *const notes[] = {
        [WAITING] = "reading...", [INCOMPLETE] = "incomplete",
        [NO_ANSWER] = "no valid answer", [NOT_SUPPORTED] = "not supported",
    };
    char b[12];
    unsigned fit = rows * PER_ROW;
    text(1, row, name, C_GREY);
    if (l->state == COMPLETE || l->state == INCOMPLETE)
        text(10, row, l->count ? number(b, (int32_t)l->count, 0) : "none",
             l->count ? C_AMBER : l->state == COMPLETE ? C_GREEN : C_WHITE);
    if (l->state != COMPLETE)
        text(l->state == INCOMPLETE ? 15 : 10, row, notes[l->state], C_GREY);
    else if (l->count > fit)
        text(15, row, "(too many)", C_GREY);
    for (unsigned i = 0; i < l->count && i < fit; i++) {
        uint16_t c = l->code[i];
        const char code[] = {"PCBU"[c >> 14], (char)('0' + (c >> 12 & 3)),
                             "0123456789ABCDEF"[c >> 8 & 15], "0123456789ABCDEF"[c >> 4 & 15],
                             "0123456789ABCDEF"[c & 15], 0};
        text(1 + i % PER_ROW * 6, row + 1 + i / PER_ROW, code, C_WHITE);
    }
}

static unsigned pages(void) { return 1 + (shown_count + PER_PAGE - 1) / PER_PAGE; }

static void compose(void)
{
    char b[12];
    for (unsigned i = 0; i < CELLS; i++)
        want[i] = ' ';
    if (state != CONNECTED) {
        text(1, 0, "OBD reader", C_WHITE);
        if (state == NO_SUPPLY) {
            text(1, 3, "No 12 V", C_AMBER);
            text(1, 5, "Plug the T49 into the car.", C_GREY);
        } else if (!no_answer) {
            text(1, 3, "Connecting...", C_WHITE);
        } else {
            text(1, 3, "No answer from the car", C_AMBER);
            text(1, 5, "Is the ignition on?", C_GREY);
            text(1, 6, "Trying again...", C_GREY);
        }
        return;
    }
    text(1, 0, page ? "Live values" : "Trouble codes", C_WHITE);
    text(27, 0, number(b, (int32_t)page + 1, 0), C_GREY);
    text(28, 0, "/", C_GREY);
    text(29, 0, number(b, (int32_t)pages(), 0), C_GREY);
    text(1, 11, page ? "SCROLL: page  ENTER: codes" : "SCROLL: page  ENTER: re-read", C_GREY);
    if (page) {
        for (unsigned i = 0; i < PER_PAGE; i++) {
            unsigned n = (page - 1) * PER_PAGE + i;
            if (n >= shown_count)
                break;
            const struct param *p = &params[shown[n]];
            const char *v = value[i][0] ? value[i] : "--";
            text(1, 2 + i, p->name, C_GREY);
            text(26 - strlen(v), 2 + i, v, C_WHITE);
            text(27, 2 + i, p->unit, C_GREY);
        }
        return;
    }
    text(1, 1, "Warning light", C_GREY);
    if (status.known) {
        text(15, 1, status.light ? "on," : "off,", status.light ? C_RED : C_GREEN);
        text(20, 1, number(b, (int32_t)status.codes, 0), C_WHITE);
        text(21 + strlen(b), 1, status.codes == 1 ? "code" : "codes", C_WHITE);
    } else {
        text(15, 1, "--", C_WHITE);
    }
    show_list(3, 3, "Stored", &stored);
    show_list(8, 2, "Pending", &pending);
}

void reader_draw(void)
{
    if (dirty) {
        dirty = false;
        cursor = 0;
        compose();
        return;
    }
    for (; cursor < CELLS; cursor++) {
        uint16_t c = want[cursor];
        if (c != drawn[cursor]) {
            drawn[cursor] = c;
            display_char(cursor % DISPLAY_COLS, cursor / DISPLAY_COLS, (char)c, colours[c >> 8], BLACK);
            cursor++;
            return;
        }
    }
}

void reader_restore(unsigned col, unsigned row)
{
    drawn[row * DISPLAY_COLS + col] = 0; /* reader_draw() draws it */
    cursor = 0;
}

/* Replies. The ELM327 code calls these from elm_poll(). */

static int hex(char c)
{
    return c >= '0' && c <= '9' ? c - '0' : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
}

static void add_codes(struct list *l, const uint8_t *d, unsigned n)
{
    for (; n >= 2; d += 2, n -= 2) {
        uint16_t c = (uint16_t)(d[0] << 8 | d[1]);
        if (!c)
            continue; /* padding */
        if (l->count < CODES_MAX)
            l->code[l->count] = c;
        l->count++;
    }
}

static void on_message(const uint8_t *d, unsigned n)
{
    if (n >= 3 && d[0] == 0x7F && d[1] == service) {
        if (d[2] != 0x78) /* 78: the answer comes later */
            refused = true;
        return;
    }
    if (d[0] != (service | 0x40))
        return;
    d++, n--;
    if (service != 1) {
        add_codes(service == 3 ? &stored : &pending, d, n);
        answered = true;
        return;
    }
    if (!n || d[0] != pid)
        return;
    d++, n--;
    if (step == LIVE) {
        unsigned bytes = params[shown[next_value]].bytes;
        if (n < bytes)
            return;
        raw = bytes == 2 ? (uint32_t)(d[0] << 8 | d[1]) : d[0];
    } else if (n < 4) {
        return;
    } else if (step == SUPPORT) { /* several ECUs may answer */
        supported[part] |= (uint32_t)d[0] << 24 | (uint32_t)d[1] << 16 | (uint32_t)d[2] << 8 | d[3];
    } else {
        new_status.light |= d[0] >> 7;
        new_status.codes += d[0] & 0x7F;
    }
    answered = true;
}

static void on_line(void)
{
    uint8_t d[sizeof line / 2];
    line[line_len] = 0;
    if (strchr(line, '<')) {
        damaged = true;
        return;
    }
    if (!strcmp(line, "UNABLE TO CONNECT")) {
        failed = true;
        return;
    }
    if (!line_len || line_len % 2)
        return;
    for (unsigned i = 0; i < line_len; i += 2) {
        int hi = hex(line[i]), lo = hex(line[i + 1]);
        if (hi < 0 || lo < 0)
            return; /* some other text */
        d[i / 2] = (uint8_t)(hi << 4 | lo);
    }
    on_message(d, line_len / 2);
}

static void elm_write(const uint8_t *s, uint32_t len)
{
    for (; len--; s++) {
        if (*s == '>') {
            prompt = true;
        } else if (*s == '\r') {
            on_line();
            line_len = 0;
        } else if (line_len < sizeof line - 1) {
            line[line_len++] = (char)*s;
        } else { /* too long for anything we ask */
            damaged = true;
        }
    }
}

static bool elm_read(uint8_t *c)
{
    if (!command[command_pos])
        return false;
    *c = (uint8_t)command[command_pos++];
    return true;
}

static uint32_t elm_room(void) { return 1024; }
static const struct elm_io elm_client = {elm_read, elm_write, elm_room};

/* Requests */

static void send(const char *s)
{
    strcpy(command, s);
    strcat(command, "\r");
    command_pos = line_len = 0;
    busy = true;
    prompt = answered = refused = damaged = failed = false;
}

/* `one`: do not wait for answers from more ECUs */
static void request(uint8_t s, int p, bool one)
{
    static const char digits[] = "0123456789ABCDEF";
    char b[6], *q = b;
    *q++ = '0';
    *q++ = digits[s];
    if (p >= 0) {
        *q++ = digits[p >> 4 & 15];
        *q++ = digits[p & 15];
    }
    if (one)
        *q++ = '1';
    *q = 0;
    service = s;
    pid = (uint8_t)p;
    send(b);
}

static void send_step(void)
{
    /* Try fast init first. Automatic, so 5-baud init follows if that fails. */
    static const char *const setup[] = {"ATE0", "ATS0", "ATSPA5"};
    switch (step) {
    case IDLE:
        break;
    case SETUP:
        send(setup[part]);
        break;
    case SUPPORT:
        supported[part] = 0;
        request(1, (int)part * 0x20, false);
        break;
    case STATUS:
        memset(&new_status, 0, sizeof new_status);
        request(1, 1, false);
        break;
    case STORED:
        stored.count = 0;
        request(3, -1, false);
        break;
    case PENDING:
        pending.count = 0;
        request(7, -1, false);
        break;
    case LIVE:
        request_page = page;
        request(1, params[shown[next_value]].pid, true);
        break;
    }
}

static void go(int to)
{
    step = to;
    tries = 0;
}

static void set_state(int to)
{
    state = to;
    t_state = board_ms;
    dirty = true;
}

static void forget_codes(void)
{
    status.known = false;
    stored.state = pending.state = WAITING;
    stored.count = pending.count = 0;
    ask_status = read_codes = true;
    again = false;
    dirty = true;
}

static void connect(void)
{
    kline_abort();
    elm_start(&elm_client, false);
    busy = false;
    part = shown_count = page = 0;
    memset(supported, 0, sizeof supported);
    forget_codes();
    go(SETUP);
    set_state(CONNECTING);
}

static bool is_supported(unsigned p)
{
    return supported[(p - 1) / 32] >> (31 - (p - 1) % 32) & 1;
}

static void find_params(void)
{
    for (unsigned i = 0; i < PARAMS; i++)
        if (is_supported(params[i].pid))
            shown[shown_count++] = (uint8_t)i;
}

/* What to ask next, once connected */
static void choose(void)
{
    go(IDLE);
    if (ask_status || board_ms - t_status >= T_STATUS) {
        go(STATUS);
    } else if (read_codes) {
        go(STORED);
    } else if (page) {
        unsigned first = (page - 1) * PER_PAGE;
        if (++next_value < first || next_value >= first + PER_PAGE || next_value >= shown_count)
            next_value = first;
        go(LIVE);
    }
}

static void set_value(bool ok)
{
    const struct param *p = &params[shown[next_value]];
    char b[12], *v = value[next_value % PER_PAGE];
    if (page != request_page)
        return; /* it has been left */
    v[0] = 0;
    if (ok)
        strcpy(v, number(b, (int32_t)((raw * p->mul + p->div / 2) / p->div) - p->offset, p->decimals));
    dirty = true;
}

static enum list_state outcome(void)
{
    return answered ? damaged ? INCOMPLETE : COMPLETE : refused ? NOT_SUPPORTED : NO_ANSWER;
}

static void lost(void)
{
    no_answer = true;
    set_state(NO_CAR);
}

/* The reply to the last request is complete. */
static void finish(void)
{
    if (step == SETUP) {
        part++;
        if (part == 3) {
            part = 0;
            go(SUPPORT);
        }
        return;
    }
    if (failed) {
        lost();
        return;
    }
    if (again) {
        forget_codes();
        choose();
        return;
    }
    bool good = (answered || refused) && !damaged;
    if (!good && ++tries < TRIES && step != LIVE)
        return; /* once more */
    switch (step) {
    case SUPPORT:
        if (!answered && !part) {
            lost();
            return;
        }
        if (supported[part] & 1 && part < 2) {
            part++;
            go(SUPPORT);
            return;
        }
        find_params();
        no_answer = false;
        set_state(CONNECTED);
        break;
    case STATUS:
        if (!good) {
            lost();
            return;
        }
        status = new_status;
        status.known = answered;
        ask_status = false;
        t_status = board_ms;
        break;
    case STORED:
        stored.state = outcome();
        /* An ECU without codes need not answer. Its count tells the difference. */
        if (stored.state == NO_ANSWER && !damaged && status.known && !status.codes)
            stored.state = COMPLETE;
        else if (stored.state == COMPLETE && status.known && stored.count < status.codes)
            stored.state = INCOMPLETE; /* a whole message was lost */
        dirty = true;
        go(PENDING);
        return;
    case PENDING:
        pending.state = outcome();
        read_codes = false;
        break;
    case LIVE:
        set_value(answered);
        break;
    default:
        break;
    }
    dirty = true;
    choose();
}

void reader_start(void)
{
    display_clear(BLACK);
    memset(drawn, 0, sizeof drawn);
    no_answer = false;
    connect();
}

void reader_press(bool enter)
{
    if (state == NO_CAR && enter) {
        no_answer = false;
        connect();
    } else if (state == CONNECTED && enter) {
        page = 0;
        again = true;
    } else if (state == CONNECTED) {
        page = (page + 1) % pages();
        memset(value, 0, sizeof value);
    }
    dirty = true;
}

void reader_poll(void)
{
    if (!(SUPPLY_DETECT_PORT->IDR >> SUPPLY_DETECT_PIN & 1)) {
        if (state != NO_SUPPLY) {
            kline_abort();
            no_answer = false;
            set_state(NO_SUPPLY);
        }
        return;
    }
    if (state == NO_SUPPLY || (state == NO_CAR && board_ms - t_state >= T_RETRY))
        connect();
    if (state == NO_CAR)
        return;

    if (!busy) {
        if (step == IDLE) {
            if (again)
                forget_codes();
            choose();
        }
        send_step();
    }
    elm_poll();
    if (busy && prompt) {
        busy = false;
        finish();
    }
}

/* Follows the ELM327 data sheet, as far as the K-line goes. Times are in ms and
 * the names P2, P3, W1.. are those of ISO 9141-2 and ISO 14230-2. */
#include "elm.h"
#include <string.h>
#include "board.h"
#include "kline.h"
#include "usb_cdc.h"

#define VERSION "ELM327 v1.4b" /* the newest one whose K-line commands we have */

/* The two silences are counted from the start of our own last byte, which takes 1 ms. */
#define T_IDLE 301     /* before an init: at least 300 */
#define T_BIT 200      /* 5 baud */
#define T_SYNC 400     /* W1 is at most 300 */
#define T_KEY 50       /* W2 and W3 are at most 20 */
#define T_KEY_ACK 30   /* W4: 25 to 50 */
#define T_ADDR_ACK 150 /* the ECU's W4, with margin */
#define T_REQUEST 56   /* before a request: P3min is 55 */
#define T_GAP 23       /* ends a message: above P1max (20), below P2min (25) */
#define T_MORE 60      /* adaptive timing: for more replies; P2max is 50 */
#define T_OWN 200      /* for replies to messages of our own */
#define T_PENDING 5000 /* after "response pending" */
#define T_LINE 20000   /* for the rest of an unfinished command */

#define DATA_MAX 7       /* bytes in a request */
#define DATA_MAX_LONG 32 /* the same with AT AL */
#define ISO_MAX 11       /* bytes in an ISO 9141-2 message */
#define REPLY_MAX 96     /* no command prints more than this, OBD replies aside */

enum { P_AUTO, P_ISO = 3, P_KWP_SLOW, P_KWP_FAST, PROTOCOLS = 13 };
static const char *const protocol_names[PROTOCOLS] = {
    "AUTO", "SAE J1850 PWM", "SAE J1850 VPW", "ISO 9141-2", "ISO 14230-4 (KWP 5BAUD)",
    "ISO 14230-4 (KWP FAST)", "ISO 15765-4 (CAN 11/500)", "ISO 15765-4 (CAN 29/500)",
    "ISO 15765-4 (CAN 11/250)", "ISO 15765-4 (CAN 29/250)", "SAE J1939 (CAN 29/250)",
    "USER1 (CAN 11/125)", "USER2 (CAN 11/50)",
};

static const struct elm_io *io;

/* What AT D resets */
static struct {
    bool echo, linefeeds, headers, spaces, responses, long_data, key_check;
    uint8_t adaptive, timeout /* x4 ms */, wake /* x20 ms */, init_address, tester;
    bool header_set, filter_set;
    uint8_t header[3], filter;
    uint8_t wake_msg[6], wake_len; /* 0 = the default message */
} cfg;

static uint8_t protocol;  /* as selected; with `automatic` the one to try first */
static bool automatic;
static uint8_t active;    /* the one in use, or used last; 0 = none found yet */
static bool connected;
static bool keys_known;
static uint8_t keys[2];
static uint8_t wake_header[3]; /* the header at the time of the init */

static enum {
    IDLE, QUIET, PULSE, ADDRESS, SYNC, KEY1, KEY2, KEY_ACK, ADDR_ACK, SEND, RECEIVE
} state;
static enum { REQUEST, START, WAKE } purpose; /* of the message in tx */
static bool init_only;          /* AT FI or AT SI: no request to follow */
static bool searching;
static uint8_t plan[2], planned, tried; /* protocols to try */
static unsigned bit;            /* of the 5-baud address */
static uint32_t t_state;        /* when the current wait started */
static uint32_t t_line;         /* last activity on the line */
static uint32_t limit;          /* how long to wait for a message */

static char cmd[80];            /* kept after use: an empty line repeats it */
static uint32_t cmd_len;
static bool cmd_open, cmd_bad;  /* being typed; too long */
static uint32_t t_char;

static uint8_t data[DATA_MAX_LONG], data_len; /* the request */
static uint8_t expected, received;            /* number of replies; 0 = unknown */
static bool heard;                            /* anything at all */
static uint8_t tx[4 + DATA_MAX_LONG + 1], tx_len, tx_pos;
static uint8_t rx[4 + 255 + 1];
static uint32_t rx_len;

/* Output */

static void put(const char *s) { io->write((const uint8_t *)s, strlen(s)); }
static void put_char(char c) { io->write((const uint8_t *)&c, 1); }
static void end_line(void) { put(cfg.linefeeds ? "\r\n" : "\r"); }
static char digit(unsigned v) { return "0123456789ABCDEF"[v & 15]; }

static void put_hex(uint8_t b)
{
    put_char(digit(b >> 4));
    put_char(digit(b));
}

/* Ends every command. Without a text, only the prompt. */
static void done(const char *text)
{
    if (text) {
        put(text);
        end_line();
    }
    end_line();
    put_char('>');
    state = IDLE;
}

/* Messages */

static bool is_kwp(void) { return active != P_ISO; }

static void get_header(uint8_t h[3])
{
    if (cfg.header_set) {
        memcpy(h, cfg.header, 3);
    } else {
        h[0] = is_kwp() ? 0xC0 : 0x68;
        h[1] = is_kwp() ? 0x33 : 0x6A;
        h[2] = cfg.tester;
    }
}

static void send(int why)
{
    uint8_t sum = 0;
    for (unsigned i = 0; i < tx_len; i++)
        sum += tx[i];
    tx[tx_len++] = sum;
    tx_pos = 0;
    received = 0;
    heard = false;
    purpose = why;
    state = SEND;
}

static void build(const uint8_t h[3], const uint8_t *d, unsigned n, bool length_byte)
{
    memcpy(tx, h, 3);
    tx_len = 3;
    if (is_kwp()) { /* the length goes into the first byte, or into a fourth one */
        if (length_byte)
            tx[tx_len++] = (uint8_t)n;
        else
            tx[0] = (uint8_t)((h[0] & 0xC0) | n);
    }
    memcpy(tx + tx_len, d, n);
    tx_len = (uint8_t)(tx_len + n);
}

static void send_request(void)
{
    uint8_t h[3];
    get_header(h);
    build(h, data, data_len, cfg.header_set && !(h[0] & 0x3F));
    send(REQUEST);
}

static void send_wake(void)
{
    static const uint8_t pid0[] = {0x01, 0x00}, present[] = {0x3E};
    if (cfg.wake_len) {
        memcpy(tx, cfg.wake_msg, cfg.wake_len);
        tx_len = cfg.wake_len;
    } else if (is_kwp()) {
        build(wake_header, present, 1, false);
    } else {
        build(wake_header, pid0, 2, false);
    }
    send(WAKE);
}

/* Connecting */

static void next_protocol(void)
{
    if (tried == planned) {
        if (automatic)
            active = 0;
        if (searching)
            end_line();
        done(searching ? "UNABLE TO CONNECT" : "ERROR");
        return;
    }
    active = plan[tried++];
    state = QUIET;
}

static void connect(void)
{
    connected = keys_known = false;
    purpose = REQUEST;
    searching = automatic && !init_only;
    tried = 0;
    planned = 1;
    if (searching) {
        uint8_t first = active ? active : protocol;
        if (first < P_ISO || first > P_KWP_FAST)
            first = P_ISO;
        plan[0] = first;
        plan[1] = first == P_KWP_FAST ? P_ISO : P_KWP_FAST;
        planned = 2; /* a 5-baud init finds both of its protocols */
        put("SEARCHING...");
    } else {
        plan[0] = active;
        put(active == P_KWP_FAST ? "BUS INIT: " : "BUS INIT: ...");
    }
    next_protocol();
}

static void opened(void)
{
    connected = true;
    get_header(wake_header);
}

static void init_ok(void)
{
    opened();
    if (searching)
        end_line();
    else
        put("OK"), end_line();
    if (init_only)
        done(0);
    else
        send_request();
}

static void send_start(void)
{
    static const uint8_t start[] = {0x81}; /* StartCommunication */
    uint8_t h[3];
    get_header(h);
    if (searching && !protocol) { /* a search uses the standard header */
        h[0] = 0xC0;
        h[1] = 0x33;
        h[2] = cfg.tester;
    }
    build(h, start, 1, false);
    send(START);
}

/* The key bytes tell which of the two 5-baud protocols the ECU speaks. */
static bool check_keys(void)
{
    bool kwp = keys[1] == 0x8F;
    bool iso = keys[0] == keys[1] && (keys[0] == 0x08 || keys[0] == 0x94);
    keys_known = true;
    if (searching)
        active = kwp ? P_KWP_SLOW : P_ISO;
    return !cfg.key_check || (active == P_ISO ? iso : kwp);
}

/* One byte during a 5-baud init */
static void init_byte(uint8_t b)
{
    const uint8_t ack = (uint8_t)~cfg.init_address;
    bool ok = true;
    switch (state) {
    case SYNC:
        ok = b == 0x55 || !cfg.key_check;
        state = KEY1;
        break;
    case KEY1:
        keys[0] = b;
        state = KEY2;
        break;
    case KEY2:
        keys[1] = b;
        ok = check_keys();
        state = KEY_ACK;
        break;
    case ADDR_ACK:
        if (b == ack || !cfg.key_check) {
            init_ok();
            return;
        }
        ok = false;
        break;
    default:
        return; /* QUIET, PULSE and ADDRESS: not for us */
    }
    t_state = board_ms;
    if (!ok)
        next_protocol();
}

static void address_poll(void)
{
    if (board_ms - t_state < T_BIT)
        return;
    t_state += T_BIT;
    if (++bit <= 8) { /* start bit, 8 data bits, stop bit */
        kline_low(!(cfg.init_address >> (bit - 1) & 1));
    } else if (bit == 9) {
        kline_low(false);
    } else {
        state = SYNC;
        t_state = board_ms;
    }
}

/* Receiving */

static void print_message(const uint8_t *p, uint32_t n, bool ok)
{
    while (n--) {
        put_hex(*p++);
        if (cfg.spaces)
            put_char(' ');
    }
    if (!ok)
        put("<DATA ERROR");
    end_line();
}

/* Header length and total length, as far as known yet; 0 = not known */
static uint32_t message_size(uint32_t *head)
{
    if (!is_kwp()) {
        *head = 3;
        return cfg.long_data ? 0 : ISO_MAX;
    }
    uint32_t n = rx[0] & 0x3F;
    *head = rx[0] & 0xC0 ? 3 : 1; /* with or without addresses */
    if (!n) {
        if (rx_len <= *head)
            return 0;
        n = rx[(*head)++];
    }
    return *head + n + 1;
}

static uint32_t reply_timeout(void) { return cfg.timeout * 4u; }

static void receive_done(void)
{
    switch (purpose) {
    case START:
        next_protocol();
        break;
    case WAKE:
        /* No answer: the ECU is gone, so the next request starts with an init.
         * A message set by the user may be one that gets no answer. */
        if (!heard && !cfg.wake_len)
            connected = false;
        state = IDLE;
        break;
    case REQUEST:
        done(heard ? 0 : "NO DATA");
        break;
    }
}

static void message_done(void)
{
    uint32_t head, size = message_size(&head), n = rx_len;
    uint8_t sum = 0;
    for (uint32_t i = 0; i + 1 < n; i++)
        sum += rx[i];
    bool ok = n >= head + 2 && sum == rx[n - 1] && (!is_kwp() || n == size);
    rx_len = 0;
    if (cfg.filter_set && purpose == REQUEST && head >= 3 && n >= 2 && rx[1] != cfg.filter)
        return;

    const uint8_t *d = rx + head;
    uint32_t len = ok ? n - head - 1 : 0;
    if (purpose == START) {
        if (len >= 3 && d[0] == 0xC1) {
            keys[0] = d[1];
            keys[1] = d[2];
            keys_known = true;
            init_ok();
        }
        return;
    }
    if (purpose == REQUEST) {
        if (cfg.headers || !ok)
            print_message(rx, n, ok);
        else
            print_message(d, len, true);
    }
    heard = true;
    received += received < 255;
    limit = reply_timeout();
    if (is_kwp() && len == 3 && d[0] == 0x7F && d[2] == 0x78) {
        limit = T_PENDING;
        if (expected)
            received--; /* the real reply is still to come */
    } else if (cfg.adaptive && limit > T_MORE) {
        limit = T_MORE;
    }
    if (purpose == REQUEST && expected && received >= expected)
        receive_done();
}

static void receive_byte(uint8_t b)
{
    uint32_t head;
    rx[rx_len++] = b;
    t_state = board_ms;
    if (rx_len == message_size(&head) || rx_len == sizeof rx)
        message_done();
}

static void receive_poll(void)
{
    uint32_t t = board_ms - t_state;
    if (rx_len && t > T_GAP)
        message_done();
    else if (!rx_len && t > limit)
        receive_done();
}

static void send_poll(void)
{
    /* The first byte after a fast init must follow at once. */
    if (!tx_pos && purpose != START && board_ms - t_line <= T_REQUEST)
        return;
    kline_send(tx[tx_pos++]);
    t_line = board_ms;
    if (tx_pos < tx_len)
        return;
    if (purpose == REQUEST && !cfg.responses) {
        done(0);
        return;
    }
    /* An ECU with key bytes 94 94 may answer at once, so listen from here on. */
    state = RECEIVE;
    t_state = board_ms;
    rx_len = 0;
    limit = purpose == REQUEST ? reply_timeout() : T_OWN;
}

/* Commands */

static int hex(char c)
{
    return c >= '0' && c <= '9' ? c - '0' : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
}

/* All of s as hex bytes. Returns how many, or -1. */
static int get_bytes(const char *s, uint8_t *dst, uint32_t max)
{
    uint32_t n = strlen(s);
    if (n % 2 || n / 2 > max)
        return -1;
    for (uint32_t i = 0; i < n; i++)
        if (hex(s[i]) < 0)
            return -1;
    for (uint32_t i = 0; i < n / 2; i++)
        dst[i] = (uint8_t)(hex(s[2 * i]) << 4 | hex(s[2 * i + 1]));
    return (int)(n / 2);
}

static void defaults(void)
{
    memset(&cfg, 0, sizeof cfg);
    cfg.echo = cfg.spaces = cfg.responses = cfg.key_check = true;
    cfg.adaptive = 1;
    cfg.timeout = 0x32;
    cfg.wake = 0x92;
    cfg.init_address = 0x33;
    cfg.tester = 0xF1;
}

static void reset(void)
{
    defaults();
    protocol = active = P_AUTO;
    automatic = true;
    connected = keys_known = false;
    end_line();
    end_line();
    done(VERSION);
}

/* h, Ah, hA or 00 */
static bool set_protocol(const char *s)
{
    uint32_t n = strlen(s);
    bool any = false;
    if (n == 2 && !strcmp(s, "00")) {
        s++;
    } else if (n == 2 && (s[0] == 'A' || s[1] == 'A')) {
        any = true;
        s += s[0] == 'A';
    } else if (n != 1) {
        return false;
    }
    int p = hex(s[0]);
    if (p < 0 || p >= PROTOCOLS)
        return false;
    protocol = (uint8_t)p;
    automatic = any || !p;
    active = automatic ? 0 : protocol;
    connected = false;
    return true;
}

static void manual_init(bool fast)
{
    if (fast ? active != P_KWP_FAST : active != P_ISO && active != P_KWP_SLOW) {
        done("?");
        return;
    }
    init_only = true;
    connect();
}

static void show_keys(void)
{
    for (unsigned i = 0; i < 2; i++) {
        put(i ? " 2:" : "1:");
        if (keys_known)
            put_hex(keys[i]);
        else
            put("--");
    }
    end_line();
    done(0);
}

static bool set_flag(const char *s)
{
    static const struct { const char *name; bool *flag; } flags[] = {
        {"E", &cfg.echo}, {"L", &cfg.linefeeds}, {"H", &cfg.headers}, {"S", &cfg.spaces},
        {"R", &cfg.responses}, {"KW", &cfg.key_check},
        {"M", 0}, {"CAF", 0}, {"CFC", 0}, /* no memory, no CAN: nothing to change */
    };
    uint32_t n = strlen(s) - 1;
    if (s[n] != '0' && s[n] != '1')
        return false;
    for (unsigned i = 0; i < sizeof flags / sizeof *flags; i++) {
        if (strlen(flags[i].name) == n && !memcmp(s, flags[i].name, n)) {
            if (flags[i].flag)
                *flags[i].flag = s[n] == '1';
            return true;
        }
    }
    return false;
}

/* Commands that take hex bytes, or none. Returns false for the others. */
static bool set_value(const char *s)
{
    uint8_t v[6];
    int n;
    if (!strcmp(s, "AL") || !strcmp(s, "NL")) {
        cfg.long_data = s[0] == 'A';
    } else if (!strcmp(s, "AR")) {
        cfg.filter_set = false;
    } else if (!strcmp(s, "AT0") || !strcmp(s, "AT1") || !strcmp(s, "AT2")) {
        cfg.adaptive = (uint8_t)(s[2] - '0');
    } else if (!strcmp(s, "IB10") || !strcmp(s, "SS")) {
        /* the only speed and search order we have */
    } else if (!strncmp(s, "IIA", 3) && get_bytes(s + 3, v, 1) == 1) {
        cfg.init_address = v[0];
    } else if (!strncmp(s, "WM", 2) && (n = get_bytes(s + 2, v, 6)) > 0) {
        memcpy(cfg.wake_msg, v, (uint32_t)n);
        cfg.wake_len = (uint8_t)n;
    } else if (!strncmp(s, "SH", 2) && get_bytes(s + 2, v, 3) == 3) {
        memcpy(cfg.header, v, 3);
        cfg.header_set = true;
    } else if (!strncmp(s, "SP", 2) || !strncmp(s, "TP", 2)) {
        return set_protocol(s + 2);
    } else if (strlen(s) == 4 && get_bytes(s + 2, v, 1) == 1) {
        if (!strncmp(s, "ST", 2)) {
            cfg.timeout = v[0] ? v[0] : 0x32;
        } else if (!strncmp(s, "SW", 2)) {
            cfg.wake = v[0];
        } else if (!strncmp(s, "TA", 2)) {
            cfg.tester = v[0];
        } else if (!strncmp(s, "SR", 2) || !strncmp(s, "RA", 2)) {
            cfg.filter = v[0];
            cfg.filter_set = true;
        } else {
            return false;
        }
    } else {
        return false;
    }
    return true;
}

static void at_command(const char *s)
{
    if (!*s) {
        done("?");
    } else if (!strcmp(s, "Z") || !strcmp(s, "WS")) {
        reset();
    } else if (!strcmp(s, "D")) {
        defaults();
        done("OK");
    } else if (!strcmp(s, "I")) {
        done(VERSION);
    } else if (!strcmp(s, "@1")) {
        done("T49 OBD bridge");
    } else if (!strcmp(s, "RV")) {
        /* The T49 can only tell whether there is a supply. Programs give up
         * without a number here, so give them a nominal one. */
        done(SUPPLY_DETECT_PORT->IDR >> SUPPLY_DETECT_PIN & 1 ? "12.0V" : "0.0V");
    } else if (!strcmp(s, "DP")) {
        if (automatic && (active || protocol))
            put("AUTO, ");
        done(protocol_names[active ? active : protocol]);
    } else if (!strcmp(s, "DPN")) {
        if (automatic)
            put_char('A');
        put_char(digit(active ? active : protocol));
        end_line();
        done(0);
    } else if (!strcmp(s, "KW")) {
        show_keys();
    } else if (!strcmp(s, "PC")) {
        connected = false;
        done("OK");
    } else if (!strcmp(s, "BI") && active >= P_ISO && active <= P_KWP_FAST) {
        opened();
        done("OK");
    } else if (!strcmp(s, "FI") || !strcmp(s, "SI")) {
        manual_init(s[0] == 'F');
    } else {
        done(set_flag(s) || set_value(s) ? "OK" : "?");
    }
}

static void obd_request(void)
{
    uint32_t n = strlen(cmd);
    char last = cmd[n - 1];
    expected = 0;
    if (n % 2) { /* a single last digit is the number of replies */
        if (hex(last) < 0) {
            done("?");
            return;
        }
        expected = (uint8_t)hex(last);
        cmd[n - 1] = 0;
    }
    int got = get_bytes(cmd, data, cfg.long_data ? DATA_MAX_LONG : DATA_MAX);
    cmd[n - 1] = last; /* an empty line may repeat it */
    if (got <= 0) {
        done("?");
        return;
    }
    data_len = (uint8_t)got;
    init_only = false;
    if (connected)
        send_request();
    else if (!automatic && (active < P_ISO || active > P_KWP_FAST))
        done("UNABLE TO CONNECT"); /* J1850 or CAN */
    else
        connect();
}

static void run(void)
{
    if (cmd_bad)
        done("?");
    else if (!cmd[0])
        done(0); /* nothing to repeat yet */
    else if (cmd[0] == 'A' && cmd[1] == 'T')
        at_command(cmd + 2);
    else
        obd_request();
}

static void on_char(char c)
{
    if (cfg.echo && c != '\n' && c) {
        put_char(c);
        if (c == '\r' && cfg.linefeeds)
            put_char('\n');
    }
    if (c == '\r') {
        cmd_open = false;
        run();
        return;
    }
    if ((unsigned char)c <= ' ')
        return;
    if (!cmd_open) {
        cmd_open = true;
        cmd_bad = false;
        cmd_len = 0;
    }
    if (cmd_len == sizeof cmd - 1) {
        cmd_bad = true;
        return;
    }
    cmd[cmd_len++] = c >= 'a' && c <= 'z' ? (char)(c - 'a' + 'A') : c;
    cmd[cmd_len] = 0;
}

static void input_poll(void)
{
    uint8_t c;
    if (state != IDLE && purpose == WAKE)
        return; /* the user does not know about these; it is over soon */
    if (io->room() < REPLY_MAX)
        return;
    if (!io->read(&c)) {
        if (state == IDLE && cmd_open && board_ms - t_char > T_LINE) {
            cmd_open = false;
            cmd[0] = 0;
            done("?");
        }
        return;
    }
    t_char = board_ms;
    if (state == IDLE) {
        on_char((char)c);
    } else if (c && c != '\n') { /* some programs end their lines with \r\n */
        kline_abort();
        t_line = board_ms;
        if (automatic && !connected)
            active = 0; /* it was only being tried */
        end_line();
        done("STOPPED");
    }
}

static bool from_usb(uint8_t *c) { return usb_read(USB_BRIDGE, c, 1); }
static void to_usb(const uint8_t *s, uint32_t len) { usb_write(USB_BRIDGE, s, len); }
static uint32_t usb_space(void) { return usb_room(USB_BRIDGE); }
const struct elm_io elm_usb = {from_usb, to_usb, usb_space};

void elm_start(const struct elm_io *client, bool greet)
{
    io = client;
    state = IDLE;
    cmd[0] = 0;
    cmd_open = cmd_bad = false;
    t_line = board_ms;
    if (greet) {
        reset();
    } else {
        defaults();
        protocol = active = P_AUTO;
        automatic = true;
        connected = keys_known = false;
    }
}

void elm_poll(void)
{
    uint8_t b;
    bool ready = kline_ready();
    usb_take_break(); /* means nothing to an ELM327 */

    while (kline_read(&b)) {
        t_line = board_ms;
        if (state == RECEIVE)
            receive_byte(b);
        else
            init_byte(b);
    }

    uint32_t t = board_ms - t_state;
    switch (state) {
    case IDLE:
        if (connected && cfg.wake && board_ms - t_line > cfg.wake * 20u)
            send_wake();
        break;
    case QUIET:
        if (board_ms - t_line <= T_IDLE)
            break;
        t_state = t_line = board_ms;
        if (active == P_KWP_FAST) {
            kline_fast_init();
            state = PULSE;
        } else {
            kline_stats.inits++;
            kline_low(true);
            bit = 0;
            state = ADDRESS;
        }
        break;
    case PULSE:
        if (ready) {
            send_start();
            send_poll();
        }
        break;
    case ADDRESS:
        t_line = board_ms;
        address_poll();
        break;
    case SYNC:
        if (t > T_SYNC)
            next_protocol();
        break;
    case KEY1:
    case KEY2:
        if (t > T_KEY)
            next_protocol();
        break;
    case KEY_ACK:
        if (t > T_KEY_ACK && ready) {
            kline_send((uint8_t)~keys[1]);
            t_state = t_line = board_ms;
            state = ADDR_ACK;
        }
        break;
    case ADDR_ACK:
        if (t > T_ADDR_ACK)
            next_protocol();
        break;
    case SEND:
        if (ready)
            send_poll();
        break;
    case RECEIVE:
        receive_poll();
        break;
    }
    input_poll();
}

#include "usb_cdc.h"
#include <string.h>
#include "mm32f103.h"

/* There are only four endpoints besides EP0, each with one buffer, so a number
 * serves one direction. The notification endpoints, which drivers insist on, get
 * the numbers of the OUT endpoints: we never send on them, so the hardware
 * always answers NAK and leaves the buffer alone. */
#define EP_IN(port) (1 + (port))
#define EP_OUT(port) (3 + (port))
#define MPS 64

/* pid.codes test ID: fine for development, not for released firmware. */
#define USB_VID 0x1209
#define USB_PID 0x0001

#define LE16(x) (uint8_t)(x), (uint8_t)((x) >> 8)

#define DEV_DESC(class, sub, proto) { \
    18, 1, LE16(0x0200), class, sub, proto, MPS, LE16(USB_VID), LE16(USB_PID), LE16(0x0002), 1, 2, 3, 1}
/* Two ports: a composite device, which Windows wants spelled out */
static const uint8_t dev_desc[2][18] = {DEV_DESC(2, 0, 0), DEV_DESC(0xEF, 2, 1)};

#define CFG_HEAD(len, ports) \
    9, 2, LE16(len), 2 * (ports), 1, 0, 0x80, 250   /* bus powered, 500 mA */
/* Protocol 0, not 1 ("AT commands"): with 1, Linux's ModemManager takes this for a
 * modem and sends "AT", which would end up on the K-line. */
#define IAD(port) 8, 11, 2 * (port), 2, 2, 2, 0, 4 + (port)
#define CDC_PORT(port) \
    9, 4, 2 * (port), 0, 1, 2, 2, 0, 4 + (port),    /* CDC control interface */ \
    5, 0x24, 0, LE16(0x0110),                       /* header */ \
    5, 0x24, 1, 0, 2 * (port) + 1,                  /* call management */ \
    4, 0x24, 2, 6,                                  /* ACM: line coding, break */ \
    5, 0x24, 6, 2 * (port), 2 * (port) + 1,         /* union */ \
    7, 5, 0x80 | EP_OUT(port), 3, LE16(8), 255,     /* notifications, never sent */ \
    9, 4, 2 * (port) + 1, 0, 2, 0x0A, 0, 0, 0,      /* CDC data interface */ \
    7, 5, 0x80 | EP_IN(port), 2, LE16(MPS), 0, \
    7, 5, EP_OUT(port), 2, LE16(MPS), 0
static const uint8_t cfg_one[67] = {CFG_HEAD(67, 1), CDC_PORT(0)};
static const uint8_t cfg_two[141] = {CFG_HEAD(141, 2), IAD(0), CDC_PORT(0), IAD(1), CDC_PORT(1)};

__attribute__((weak)) const uint8_t usb_ports = USB_PORTS;
__attribute__((weak)) const char usb_product[] = "T49 OBD bridge"; /* t49.py looks for it */
static const char *const strings[] = {0, "t49 project", usb_product, 0, "OBD bridge", "Debug shell"};

/* Single producer, single consumer. Sizes are powers of two. */
typedef struct {
    uint8_t *d;
    uint32_t size;
    volatile uint32_t w, r;
} ring_t;
#define USED(q) ((q).w - (q).r)
#define ROOM(q) ((q).size - USED(q))
#define AT(q, i) ((q).d[(i) & ((q).size - 1)])

static uint8_t rx0[512], tx0[1024], rx1[128], tx1[1024];
static struct {
    ring_t rx, tx;
    bool tx_zlp; /* last packet was full: end the transfer with an empty one */
    volatile bool open; /* DTR */
    uint8_t line_coding[7];
} ports[USB_PORTS] = {
    {.rx = {rx0, sizeof rx0, 0, 0}, .tx = {tx0, sizeof tx0, 0, 0},
     .line_coding = {LE16(0xC200), 1, 0, 0, 0, 8}}, /* 115200 8N1 */
    {.rx = {rx1, sizeof rx1, 0, 0}, .tx = {tx1, sizeof tx1, 0, 0},
     .line_coding = {LE16(0xC200), 1, 0, 0, 0, 8}},
};

volatile struct usb_stats usb_stats;

static volatile uint8_t config;
static volatile bool break_req, boot_req;

static struct {
    const uint8_t *in;
    uint32_t in_left;
    bool in_busy, in_zlp;
    uint32_t out_left; /* bytes of SET_LINE_CODING still to come */
    unsigned port;     /* and the port they are for */
    uint8_t buf[66];
} ctl;

static void ep_send(unsigned ep, const uint8_t *p, uint32_t n)
{
    for (uint32_t i = 0; i < n; i++)
        USB->FIFO[ep] = p[i];
    USB->CTRL[ep] = USB_CTRL_SEND | n;
}

static void ctl_next(void)
{
    uint32_t n = ctl.in_left < MPS ? ctl.in_left : MPS;
    if (!n && !ctl.in_zlp) {
        ctl.in_busy = false;
        return;
    }
    if (n < MPS)
        ctl.in_zlp = false;
    ep_send(0, ctl.in, n);
    ctl.in += n;
    ctl.in_left -= n;
}

static void ctl_reply(const void *p, uint32_t len, uint32_t wanted)
{
    ctl.in = p;
    ctl.in_left = len < wanted ? len : wanted;
    /* Also covers the zero-length status stage (len == 0). */
    ctl.in_zlp = len == 0 || (len < wanted && len % MPS == 0);
    ctl.in_busy = true;
    ctl_next();
}

static void string_desc(unsigned idx, uint32_t wanted)
{
    uint8_t *b = ctl.buf;
    uint32_t n = 2;
    if (idx == 0) {
        b[n++] = 0x09; /* English (US) */
        b[n++] = 0x04;
    } else if (idx == 3) {
        const volatile uint8_t *uid = (const volatile uint8_t *)UID_BASE;
        for (unsigned i = 0; i < 24; i++) {
            b[n++] = (uint8_t)"0123456789ABCDEF"[uid[i / 2] >> (i & 1 ? 0 : 4) & 15];
            b[n++] = 0;
        }
    } else {
        for (const char *s = strings[idx]; *s && n < sizeof ctl.buf; s++) {
            b[n++] = (uint8_t)*s;
            b[n++] = 0;
        }
    }
    b[0] = (uint8_t)n;
    b[1] = 3;
    ctl_reply(b, n, wanted);
}

static void on_setup(void)
{
    uint8_t s[8];
    for (int i = 0; i < 8; i++)
        s[i] = (uint8_t)USB->SETUP[i];
    uint32_t len = s[6] | (uint32_t)s[7] << 8;
    unsigned port = s[4] / 2; /* class requests: two interfaces per port */

    usb_stats.setup++;
    usb_stats.last_req = s[0] | (uint32_t)s[1] << 8 | (uint32_t)s[2] << 16 | (uint32_t)s[3] << 24;
    USB->HALT &= ~1u;
    ctl.in_busy = false;
    ctl.out_left = 0;

    if ((s[0] & 0x7F) == 0x21 && port >= usb_ports)
        goto stall;
    switch (s[0] << 8 | s[1]) {
    case 0x8006: /* GET_DESCRIPTOR */
        if (s[3] == 1) { ctl_reply(dev_desc[usb_ports - 1], sizeof dev_desc[0], len); return; }
        if (s[3] == 2 && s[2] == 0) {
            const uint8_t *cfg = usb_ports == 1 ? cfg_one : cfg_two;
            ctl_reply(cfg, cfg[2], len);
            return;
        }
        if (s[3] == 3 && s[2] <= 5) { string_desc(s[2], len); return; }
        break;
    case 0x0005: /* SET_ADDRESS: the hardware picks up the address itself */
    case 0x010B: /* SET_INTERFACE */
        ctl_reply(0, 0, 0);
        return;
    case 0x2122: /* SET_CONTROL_LINE_STATE */
        ports[port].open = s[2] & 1;
        if (port == USB_SHELL) /* leave nothing for the next program */
            ports[port].tx.r = ports[port].tx.w;
        ctl_reply(0, 0, 0);
        return;
    case 0x2123: /* SEND_BREAK: FFFF starts, 0 ends, others are a time in ms */
        if (port == USB_BRIDGE && (s[2] | s[3]))
            break_req = true;
        ctl_reply(0, 0, 0);
        return;
    case 0x0009: /* SET_CONFIGURATION */
        if (s[2] > 1)
            break;
        config = s[2];
        ctl_reply(0, 0, 0);
        return;
    case 0x8008: /* GET_CONFIGURATION */
        ctl.buf[0] = config;
        ctl_reply(ctl.buf, 1, len);
        return;
    case 0x8000: case 0x8100: case 0x8200: /* GET_STATUS */
        ctl.buf[0] = s[0] == 0x82 ? USB->HALT >> (s[4] & 7) & 1 : 0;
        ctl.buf[1] = 0;
        ctl_reply(ctl.buf, 2, len);
        return;
    case 0x810A: /* GET_INTERFACE */
        ctl.buf[0] = 0;
        ctl_reply(ctl.buf, 1, len);
        return;
    case 0x0201: /* CLEAR_FEATURE(ENDPOINT_HALT) */
    case 0x0203: /* SET_FEATURE(ENDPOINT_HALT) */
        if (s[1] == 1)
            USB->HALT &= ~(1u << (s[4] & 7));
        else if (s[4] & 7)
            USB->HALT |= 1u << (s[4] & 7);
        ctl_reply(0, 0, 0);
        return;
    case 0xA121: /* GET_LINE_CODING */
        ctl_reply(ports[port].line_coding, sizeof ports[port].line_coding, len);
        return;
    case 0x2120: /* SET_LINE_CODING */
        if (len != sizeof ports[port].line_coding)
            break;
        ctl.port = port;
        ctl.out_left = len;
        return;
    }
stall:
    usb_stats.stall++;
    USB->HALT |= 1;
}

static void on_ctl_out(void)
{
    uint32_t n = USB->AVAIL[0] & 0x7F;
    while (n--) {
        uint8_t b = (uint8_t)USB->FIFO[0];
        if (ctl.out_left) {
            uint8_t *lc = ports[ctl.port].line_coding;
            lc[sizeof ports[0].line_coding - ctl.out_left] = b;
            if (--ctl.out_left == 0) {
                static const uint8_t boot[] = {LE16(1200), 0, 0, 2, 1, 7}; /* 7O2 */
                if (!memcmp(lc, boot, sizeof boot))
                    boot_req = true;
                ctl_reply(0, 0, 0);
            }
        }
    }
}

/* The remaining functions run in the interrupt or with it masked. */
static void tx_pump(unsigned port)
{
    ring_t *q = &ports[port].tx;
    unsigned ep = EP_IN(port);
    if (!config || USB->CTRL[ep] & USB_CTRL_SEND)
        return;
    uint32_t n = USED(*q);
    if (n > MPS)
        n = MPS;
    if (!n && !ports[port].tx_zlp)
        return;
    for (uint32_t i = 0; i < n; i++)
        USB->FIFO[ep] = AT(*q, q->r + i);
    USB->CTRL[ep] = USB_CTRL_SEND | n;
    q->r += n;
    ports[port].tx_zlp = n == MPS;
}

static void rx_pump(unsigned port)
{
    /* An unread packet makes the hardware NAK, which is our flow control. */
    ring_t *q = &ports[port].rx;
    uint32_t n = USB->AVAIL[EP_OUT(port)] & 0x7F;
    if (n > ROOM(*q))
        return;
    for (uint32_t i = 0; i < n; i++)
        AT(*q, q->w + i) = (uint8_t)USB->FIFO[EP_OUT(port)];
    __asm volatile("dmb" ::: "memory");
    q->w += n;
}

static void core_setup(void)
{
    config = 0;
    break_req = false;
    ctl.in_busy = false;
    ctl.out_left = 0;
    for (int i = 0; i < 5; i++)
        USB->CTRL[i] = 0;
    USB->HALT = 0;
    USB->INT_EN = USB_INT_RESET | USB_INT_EP;
    USB->EP0_INT_EN = USB_EP_SETUP | USB_EP_INACK | USB_EP_OUTACK;
    uint32_t eps = 1;
    for (unsigned p = 0; p < usb_ports; p++) {
        ports[p].tx_zlp = false;
        ports[p].open = false;
        ports[p].tx.r = ports[p].tx.w;
        USB->EPX_INT_EN[EP_IN(p) - 1] = USB_EP_INACK;
        USB->EPX_INT_EN[EP_OUT(p) - 1] = USB_EP_OUTACK;
        eps |= 1u << EP_IN(p) | 1u << EP_OUT(p);
    }
    USB->EP_INT_EN = eps;
    USB->EP_EN = eps;
}

void USB_IRQHandler(void)
{
    uint32_t st = USB->INT_STATE;
    USB->INT_STATE = st;
    usb_stats.irq++;

    if (st & USB_INT_RESET) {
        usb_stats.reset++;
        USB->TOP |= USB_TOP_RESET;
        USB->TOP &= ~USB_TOP_RESET;
        core_setup();
        return;
    }
    if (!(st & USB_INT_EP))
        return;

    uint32_t eps = USB->EP_INT_STATE;
    USB->EP_INT_STATE = eps;
    if (eps & 1) {
        uint32_t e = USB->EP0_INT_STATE;
        USB->EP0_INT_STATE = e;
        if (e & USB_EP_INACK && ctl.in_busy)
            ctl_next();
        if (e & USB_EP_SETUP)
            on_setup();
        if (e & USB_EP_OUTACK)
            on_ctl_out();
    }
    for (unsigned p = 0; p < usb_ports; p++) {
        unsigned in = EP_IN(p), out = EP_OUT(p);
        if (eps & 1u << in) {
            USB->EPX_INT_STATE[in - 1] = USB->EPX_INT_STATE[in - 1];
            usb_stats.in++;
            tx_pump(p);
        }
        if (eps & 1u << out) {
            USB->EPX_INT_STATE[out - 1] = USB->EPX_INT_STATE[out - 1];
            usb_stats.out++;
            rx_pump(p);
        }
    }
}

void usb_detach(void)
{
    RCC->APB1ENR &= ~RCC_APB1ENR_USB; /* or the USB block may own the pins */
    GPIOA->BRR = 1u << 11 | 1u << 12;
    gpio_mode(GPIOA, 11, PIN_OUT_2M);
    gpio_mode(GPIOA, 12, PIN_OUT_2M);
}

void usb_init(void)
{
    gpio_mode(GPIOA, 11, PIN_IN_FLOAT);
    gpio_mode(GPIOA, 12, PIN_IN_FLOAT);
    RCC->CFGR &= ~RCC_CFGR_USBPRE_MASK;
    RCC->APB1ENR |= RCC_APB1ENR_USB;
    RCC->APB1RSTR |= RCC_APB1RSTR_USB;
    RCC->APB1RSTR &= ~RCC_APB1RSTR_USB;

    USB->TOP = USB_TOP_RESET;
    USB->TOP = 0; /* full speed, disconnected */
    core_setup();
    USB->ADDR = 0;
    USB->POWER = USB_POWER_RUN;
    NVIC_ISER0 = 1u << USB_IRQ_A | 1u << USB_IRQ_B;
    USB->TOP = USB_TOP_CONNECT;
}

bool usb_ready(void) { return config != 0; }

bool usb_take_break(void)
{
    if (!break_req)
        return false;
    break_req = false;
    return true;
}

bool usb_take_boot_request(void)
{
    bool yes = boot_req;
    boot_req = false;
    return yes;
}

static uint32_t irq_off(void)
{
    uint32_t m;
    __asm volatile("mrs %0, primask\n cpsid i" : "=r"(m)::"memory");
    return m;
}
static void irq_restore(uint32_t m) { __asm volatile("msr primask, %0" ::"r"(m) : "memory"); }

bool usb_open(unsigned port) { return config && ports[port].open; }

uint32_t usb_room(unsigned port) { return ROOM(ports[port].tx); }

uint32_t usb_read(unsigned port, uint8_t *dst, uint32_t max)
{
    ring_t *q = &ports[port].rx;
    uint32_t n = USED(*q);
    if (n > max)
        n = max;
    for (uint32_t i = 0; i < n; i++)
        dst[i] = AT(*q, q->r + i);
    if (n) {
        uint32_t m = irq_off();
        q->r += n;
        rx_pump(port); /* a packet may have been waiting for room */
        irq_restore(m);
    }
    return n;
}

void usb_flush_rx(unsigned port)
{
    uint8_t junk[16];
    while (usb_read(port, junk, sizeof junk)) {}
}

uint32_t usb_write(unsigned port, const uint8_t *src, uint32_t len)
{
    ring_t *q = &ports[port].tx;
    if (!config)
        return 0;
    uint32_t m = irq_off();
    uint32_t n = ROOM(*q);
    if (n > len)
        n = len;
    for (uint32_t i = 0; i < n; i++)
        AT(*q, q->w + i) = src[i];
    q->w += n;
    tx_pump(port);
    irq_restore(m);
    return n;
}

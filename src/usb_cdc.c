#include "usb_cdc.h"
#include <string.h>
#include "mm32f103.h"

#define EP_DATA_IN 1
#define EP_NOTIFY 2
#define EP_DATA_OUT 3
#define MPS 64

/* pid.codes test ID: fine for development, not for released firmware. */
#define USB_VID 0x1209
#define USB_PID 0x0001

#define LE16(x) (uint8_t)(x), (uint8_t)((x) >> 8)

static const uint8_t dev_desc[18] = {
    18, 1, LE16(0x0200), 2, 0, 0, MPS, LE16(USB_VID), LE16(USB_PID), LE16(0x0001), 1, 2, 3, 1,
};

#define CFG_LEN 67
static const uint8_t cfg_desc[CFG_LEN] = {
    9, 2, LE16(CFG_LEN), 2, 1, 0, 0x80, 250,       /* bus powered, 500 mA */
    9, 4, 0, 0, 1, 2, 2, 1, 0,                     /* CDC control interface */
    5, 0x24, 0, LE16(0x0110),                      /* header */
    5, 0x24, 1, 0, 1,                              /* call management */
    4, 0x24, 2, 6,                                 /* ACM: line coding, break */
    5, 0x24, 6, 0, 1,                              /* union */
    7, 5, 0x80 | EP_NOTIFY, 3, LE16(8), 255,
    9, 4, 1, 0, 2, 0x0A, 0, 0, 0,                  /* CDC data interface */
    7, 5, 0x80 | EP_DATA_IN, 2, LE16(MPS), 0,
    7, 5, EP_DATA_OUT, 2, LE16(MPS), 0,
};

__attribute__((weak)) const char usb_product[] = "T49 OBD bridge"; /* t49.py looks for it */
static const char *const strings[] = {0, "t49 project", usb_product};

/* Single producer, single consumer. Sizes are powers of two. */
#define RING(n) struct { uint8_t d[n]; volatile uint32_t w, r; }
static RING(512) rx;
static RING(1024) tx;
#define USED(q) ((q).w - (q).r)
#define ROOM(q) (sizeof (q).d - USED(q))
#define AT(q, i) ((q).d[(i) & (sizeof (q).d - 1)])

volatile struct usb_stats usb_stats;

static volatile uint8_t config;
static volatile bool break_req, boot_req;
static bool tx_zlp; /* last packet was full: end the transfer with an empty one */
static uint8_t line_coding[7] = {LE16(0xC200), 1, 0, 0, 0, 8}; /* 115200 8N1 */

static struct {
    const uint8_t *in;
    uint32_t in_left;
    bool in_busy, in_zlp;
    uint32_t out_left; /* bytes of SET_LINE_CODING still to come */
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

    usb_stats.setup++;
    usb_stats.last_req = s[0] | (uint32_t)s[1] << 8 | (uint32_t)s[2] << 16 | (uint32_t)s[3] << 24;
    USB->HALT &= ~1u;
    ctl.in_busy = false;
    ctl.out_left = 0;

    switch (s[0] << 8 | s[1]) {
    case 0x8006: /* GET_DESCRIPTOR */
        if (s[3] == 1) { ctl_reply(dev_desc, sizeof dev_desc, len); return; }
        if (s[3] == 2 && s[2] == 0) { ctl_reply(cfg_desc, sizeof cfg_desc, len); return; }
        if (s[3] == 3 && s[2] <= 3) { string_desc(s[2], len); return; }
        break;
    case 0x0005: /* SET_ADDRESS: the hardware picks up the address itself */
    case 0x010B: /* SET_INTERFACE */
    case 0x2122: /* SET_CONTROL_LINE_STATE */
        ctl_reply(0, 0, 0);
        return;
    case 0x2123: /* SEND_BREAK: FFFF starts, 0 ends, others are a time in ms */
        if (s[2] | s[3])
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
        ctl_reply(line_coding, sizeof line_coding, len);
        return;
    case 0x2120: /* SET_LINE_CODING */
        if (len != sizeof line_coding)
            break;
        ctl.out_left = len;
        return;
    }
    usb_stats.stall++;
    USB->HALT |= 1;
}

static void on_ctl_out(void)
{
    uint32_t n = USB->AVAIL[0] & 0x7F;
    while (n--) {
        uint8_t b = (uint8_t)USB->FIFO[0];
        if (ctl.out_left) {
            line_coding[sizeof line_coding - ctl.out_left] = b;
            if (--ctl.out_left == 0) {
                static const uint8_t boot[] = {LE16(1200), 0, 0, 2, 1, 7}; /* 7O2 */
                boot_req = !memcmp(line_coding, boot, sizeof boot);
                ctl_reply(0, 0, 0);
            }
        }
    }
}

/* The remaining functions run in the interrupt or with it masked. */
static void tx_pump(void)
{
    if (!config || USB->CTRL[EP_DATA_IN] & USB_CTRL_SEND)
        return;
    uint32_t n = USED(tx);
    if (n > MPS)
        n = MPS;
    if (!n && !tx_zlp)
        return;
    for (uint32_t i = 0; i < n; i++)
        USB->FIFO[EP_DATA_IN] = AT(tx, tx.r + i);
    USB->CTRL[EP_DATA_IN] = USB_CTRL_SEND | n;
    tx.r += n;
    tx_zlp = n == MPS;
}

static void rx_pump(void)
{
    /* An unread packet makes the hardware NAK, which is our flow control. */
    uint32_t n = USB->AVAIL[EP_DATA_OUT] & 0x7F;
    if (n > ROOM(rx))
        return;
    for (uint32_t i = 0; i < n; i++)
        AT(rx, rx.w + i) = (uint8_t)USB->FIFO[EP_DATA_OUT];
    __asm volatile("dmb" ::: "memory");
    rx.w += n;
}

static void core_setup(void)
{
    config = 0;
    break_req = false;
    tx_zlp = false;
    tx.r = tx.w;
    ctl.in_busy = false;
    ctl.out_left = 0;
    for (int i = 0; i < 5; i++)
        USB->CTRL[i] = 0;
    USB->HALT = 0;
    USB->INT_EN = USB_INT_RESET | USB_INT_EP;
    USB->EP0_INT_EN = USB_EP_SETUP | USB_EP_INACK | USB_EP_OUTACK;
    USB->EPX_INT_EN[EP_DATA_IN - 1] = USB_EP_INACK;
    USB->EPX_INT_EN[EP_DATA_OUT - 1] = USB_EP_OUTACK;
    USB->EP_INT_EN = 1u | 1u << EP_DATA_IN | 1u << EP_DATA_OUT;
    USB->EP_EN = 1u | 1u << EP_DATA_IN | 1u << EP_NOTIFY | 1u << EP_DATA_OUT;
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
    if (eps & 1u << EP_DATA_IN) {
        USB->EPX_INT_STATE[EP_DATA_IN - 1] = USB->EPX_INT_STATE[EP_DATA_IN - 1];
        usb_stats.in++;
        tx_pump();
    }
    if (eps & 1u << EP_DATA_OUT) {
        USB->EPX_INT_STATE[EP_DATA_OUT - 1] = USB->EPX_INT_STATE[EP_DATA_OUT - 1];
        usb_stats.out++;
        rx_pump();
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

uint32_t usb_read(uint8_t *dst, uint32_t max)
{
    uint32_t n = USED(rx);
    if (n > max)
        n = max;
    for (uint32_t i = 0; i < n; i++)
        dst[i] = AT(rx, rx.r + i);
    if (n) {
        uint32_t m = irq_off();
        rx.r += n;
        rx_pump(); /* a packet may have been waiting for room */
        irq_restore(m);
    }
    return n;
}

uint32_t usb_write(const uint8_t *src, uint32_t len)
{
    if (!config)
        return 0;
    uint32_t m = irq_off();
    uint32_t n = ROOM(tx);
    if (n > len)
        n = len;
    for (uint32_t i = 0; i < n; i++)
        AT(tx, tx.w + i) = src[i];
    tx.w += n;
    tx_pump();
    irq_restore(m);
    return n;
}

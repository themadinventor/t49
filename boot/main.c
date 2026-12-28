/* USB bootloader. Starts the firmware unless asked not to, or unless its CRC
 * is wrong, e.g. after an interrupted update. tools/update.py is the PC side.
 *
 * Protocol, all little-endian 32-bit words. Request: MAGIC, command, argument,
 * for DATA one page of data, CRC-32 of all that. Reply: MAGIC, command |
 * status << 8, the argument again, a value. Damaged requests get no reply.
 * Every request may be repeated, so the PC can simply retry. */
#include <string.h>
#include "board.h"
#include "clock.h"
#include "crc32.h"
#include "flash.h"
#include "image.h"
#include "screen.h"
#include "usb_cdc.h"

const char usb_product[] = "T49 bootloader";
const uint8_t usb_ports = 1;

#define MAGIC 0x21393454u /* "T49!" */
#define PROTOCOL 1u
enum {
    CMD_INFO = 1,  /* reply value: PROTOCOL << 24 | most bytes that fit */
    CMD_START = 2, /* argument: file size */
    CMD_DATA = 3,  /* argument: offset, a multiple of FLASH_PAGE */
    CMD_END = 4,   /* check everything, then start the firmware */
};
enum { ST_OK, ST_BAD_ARG, ST_FLASH, ST_BAD_IMAGE };

#define FRAME_TIMEOUT 1000 /* ms; drops the start of a request that never ended */
#define IDLE_TIMEOUT 30000 /* ms; back to the firmware if no PC shows up */
#define DONE_TIME 500      /* ms to deliver the last reply and show the result */

static union {
    uint8_t b[12 + FLASH_PAGE + 4];
    uint32_t w[(12 + FLASH_PAGE + 4) / 4];
} req;
static uint32_t have;    /* bytes in req */
static uint32_t t_byte;  /* when the last of them came */
static uint32_t t_req;   /* last good request */
static uint32_t total;   /* size of the update; 0 = none started */
static bool done;

static bool app_valid(void)
{
    const image_header_t *h = (const image_header_t *)(APP_BASE + IMAGE_HEADER_OFFSET);
    uint32_t size = (uint32_t)h->size;
    if (h->magic != IMAGE_MAGIC || size % 4 || size < IMAGE_HEADER_OFFSET || size > APP_MAX - 4)
        return false;
    return crc32((const void *)APP_BASE, size) == REG32(APP_BASE + size);
}

/* Interrupts have not been used yet, so there is nothing to undo first. */
__attribute__((noreturn)) static void app_start(void)
{
    const uint32_t *v = (const uint32_t *)APP_BASE;
    SCB_VTOR = APP_BASE;
    __asm volatile("msr msp, %0\n bx %1" :: "r"(v[0]), "r"(v[1]));
    __builtin_unreachable();
}

static void reply(uint32_t status, uint32_t value)
{
    uint32_t r[4] = {MAGIC, req.w[1] | status << 8, req.w[2], value};
    usb_write(USB_BRIDGE, (const uint8_t *)r, sizeof r);
}

static void fail(uint32_t status)
{
    total = 0;
    screen_state(SCREEN_FAILED);
    reply(status, 0);
}

static void handle(void)
{
    uint32_t arg = req.w[2];
    t_req = board_ms;
    if (done) { /* about to restart: only repeat the answer to END */
        if (req.w[1] == CMD_END)
            reply(ST_OK, 0);
        return;
    }
    switch (req.w[1]) {
    case CMD_INFO:
        reply(ST_OK, PROTOCOL << 24 | APP_MAX);
        return;
    case CMD_START:
        if (!arg || arg > APP_MAX) {
            fail(ST_BAD_ARG);
            return;
        }
        total = arg;
        screen_state(SCREEN_BUSY);
        reply(ST_OK, 0);
        return;
    case CMD_DATA:
        if (arg >= total || arg % FLASH_PAGE) { /* also: no START */
            fail(ST_BAD_ARG);
        } else if (!flash_write_page(arg, req.b + 12, FLASH_PAGE)) {
            fail(ST_FLASH);
        } else {
            screen_progress(arg + FLASH_PAGE, total);
            reply(ST_OK, 0);
        }
        return;
    case CMD_END:
        if (!total || !app_valid()) {
            fail(ST_BAD_IMAGE);
            return;
        }
        done = true;
        reply(ST_OK, 0);
        screen_state(SCREEN_DONE);
        return;
    default:
        reply(ST_BAD_ARG, 0);
    }
}

static void poll_requests(void)
{
    uint32_t len = have >= 8 && req.w[1] == CMD_DATA ? sizeof req.b : 16;
    uint32_t want = have < 8 ? 8 : len; /* the command decides the length */
    uint32_t n = usb_read(USB_BRIDGE, req.b + have, want - have);
    if (n) {
        have += n;
        t_byte = board_ms;
    } else if (have && board_ms - t_byte > FRAME_TIMEOUT) {
        have = 0;
    }

    /* Something else on the PC may probe the port: skip to the next MAGIC. */
    while (have >= 4 && req.w[0] != MAGIC)
        memmove(req.b, req.b + 1, --have);

    if (have < 8 || have < (req.w[1] == CMD_DATA ? sizeof req.b : 16))
        return;
    uint32_t body = have - 4;
    have = 0;
    if (crc32(req.b, body) == req.w[body / 4])
        handle();
}

int main(void)
{
    board_pins(); /* first of all: floating pins pull on the OBD lines */
    bool requested = boot_requested();
    bool button = !(BTN_FN_PORT->IDR >> BTN_FN_PIN & 1);
    clock_init(); /* makes the CRC check fast */
    bool valid = app_valid();
    if (valid && !requested && !button)
        app_start();

    bool hse = board_init();
    screen_init(hse && valid ? SCREEN_WAITING : SCREEN_FAILED);
    t_req = board_ms;
    for (;;) {
        board_poll();
        poll_requests();
        if (done && board_ms - t_req > DONE_TIME)
            system_reset();
        /* With the button, wait for as long as it takes. */
        if (requested && !button && board_ms - t_req > IDLE_TIMEOUT) {
            if (app_valid())
                system_reset();
            t_req = board_ms;
        }
    }
}

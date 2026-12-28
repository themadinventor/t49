/* USB serial ports that echo, for `t49.py usbtest`. */
#include "board.h"
#include "usb_cdc.h"

int main(void)
{
    static struct { uint8_t buf[64]; uint32_t len, off; } p[USB_PORTS];

    board_init();
    for (;;) {
        board_poll();
        for (unsigned i = 0; i < USB_PORTS; i++) {
            if (p[i].off == p[i].len) {
                p[i].len = usb_read(i, p[i].buf, sizeof p[i].buf);
                p[i].off = 0;
            }
            p[i].off += usb_write(i, p[i].buf + p[i].off, p[i].len - p[i].off);
        }
    }
}

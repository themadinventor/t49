/* USB serial port that echoes, for `t49.py usbtest`. */
#include "board.h"
#include "usb_cdc.h"

int main(void)
{
    static uint8_t buf[64];
    uint32_t len = 0, off = 0;

    board_init();
    for (;;) {
        board_poll();
        if (off == len) {
            len = usb_read(buf, sizeof buf);
            off = 0;
        }
        off += usb_write(buf + off, len - off);
    }
}

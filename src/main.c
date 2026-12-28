#include "board.h"
#include "display.h"
#include "image.h"
#include "kline.h"
#include "status.h"
#include "usb_cdc.h"

/* Lets the PC finish its request before the port disappears. */
static void enter_bootloader(void)
{
    uint32_t t0 = board_ms;
    while (board_ms - t0 < 50) {}
    boot_enter();
}

int main(void)
{
    board_init();
    display_init();
    status_init();
    kline_init();
    for (;;) {
        board_poll();
        kline_poll();
        status_poll();
        if (usb_take_boot_request())
            enter_bootloader();
    }
}

#include "board.h"
#include "display.h"
#include "image.h"
#include "kline.h"
#include "shell.h"
#include "status.h"
#include "usb_cdc.h"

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
        shell_poll();
        if (usb_take_boot_request()) {
            board_wait_usb();
            boot_enter();
        }
    }
}

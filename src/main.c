#include "board.h"
#include "display.h"
#include "image.h"
#include "kline.h"
#include "menu.h"
#include "mode.h"
#include "shell.h"
#include "status.h"
#include "usb_cdc.h"

int main(void)
{
    board_init();
    display_init();
    status_init();
    kline_init();
    mode_init();
    for (;;) {
        board_poll();
        mode_poll();
        if (!menu_poll()) /* the popup covers part of the status screen */
            status_poll();
        shell_poll();
        if (usb_take_boot_request()) {
            board_wait_usb();
            boot_enter();
        }
    }
}

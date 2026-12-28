#include "board.h"
#include "display.h"
#include "kline.h"
#include "status.h"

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
    }
}

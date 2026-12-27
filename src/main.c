#include "board.h"
#include "kline.h"

int main(void)
{
    board_init();
    kline_init();
    for (;;) {
        board_poll();
        kline_poll();
    }
}

#include "bridge.h"
#include "kline.h"
#include "usb_cdc.h"

void bridge_poll(void)
{
    uint8_t b;
    if (usb_take_break()) {
        usb_flush_rx(USB_BRIDGE); /* left over from before */
        kline_fast_init();
    }
    while (kline_read(&b))
        usb_write(USB_BRIDGE, &b, 1);
    if (kline_ready() && usb_read(USB_BRIDGE, &b, 1))
        kline_send(b);
}

/* USB CDC-ACM (virtual serial port) device. */
#ifndef USB_CDC_H
#define USB_CDC_H
#include <stdbool.h>
#include <stdint.h>

/* D+ has a fixed pull-up, so the host can't tell when the MCU restarts. Hold
 * the bus low for a while before usb_init() to look unplugged. */
void usb_detach(void);
void usb_init(void); /* needs the 48 MHz crystal clock */
bool usb_ready(void); /* configured by the host */
/* Both return how many bytes were moved, and never block. */
uint32_t usb_read(uint8_t *dst, uint32_t max);
uint32_t usb_write(const uint8_t *src, uint32_t len);

/* True once per "send break" (start) request from the host. */
bool usb_take_break(void);

/* True once after the host sets the port to 1200 baud, 7 data bits, odd parity,
 * 2 stop bits: the request to start the bootloader. */
bool usb_take_boot_request(void);

/* Product name shown to the host. An image may define its own. */
extern const char usb_product[];

/* Event counters, for debugging over SWD */
extern volatile struct usb_stats {
    uint32_t irq, reset, setup, stall, in, out, last_req;
} usb_stats;
#endif

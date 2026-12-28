/* USB device with two CDC-ACM ports (virtual serial ports). */
#ifndef USB_CDC_H
#define USB_CDC_H
#include <stdbool.h>
#include <stdint.h>

enum { USB_BRIDGE, USB_SHELL, USB_PORTS };
/* How many of them to offer: both, unless an image defines this as 1. */
extern const uint8_t usb_ports;

/* D+ has a fixed pull-up, so the host can't tell when the MCU restarts. Hold
 * the bus low for a while before usb_init() to look unplugged. */
void usb_detach(void);
void usb_init(void); /* needs the 48 MHz crystal clock */
bool usb_ready(void); /* configured by the host */
/* usb_read() and usb_write() return how many bytes were moved, and never block. */
uint32_t usb_read(unsigned port, uint8_t *dst, uint32_t max);
void usb_flush_rx(unsigned port); /* forget what has been received */
uint32_t usb_write(unsigned port, const uint8_t *src, uint32_t len);
uint32_t usb_room(unsigned port); /* how much usb_write() would take */
bool usb_open(unsigned port);     /* a program on the host has it open (DTR) */

/* True once per "send break" (start) request on the bridge port. */
bool usb_take_break(void);

/* True once after the host sets either port to 1200 baud, 7 data bits, odd parity,
 * 2 stop bits: the request to start the bootloader. */
bool usb_take_boot_request(void);

/* Product name shown to the host. An image may define its own. */
extern const char usb_product[];

/* Event counters, for debugging over SWD */
extern volatile struct usb_stats {
    uint32_t irq, reset, setup, stall, in, out, last_req;
} usb_stats;
#endif

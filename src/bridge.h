/* Raw mode: USB serial port <-> K-line. A serial break makes a fast init. */
#ifndef BRIDGE_H
#define BRIDGE_H
void bridge_poll(void); /* call from the main loop */
#endif

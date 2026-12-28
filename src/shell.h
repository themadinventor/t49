/* Text shell on the second USB serial port, for debugging and control. */
#ifndef SHELL_H
#define SHELL_H
void shell_poll(void); /* call from the main loop; does a little at a time */
#endif

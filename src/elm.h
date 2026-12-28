/* ELM327 mode: AT commands and OBD requests in text, for software that expects
 * an ELM327. K-line only: ISO 9141-2 and ISO 14230-4 (KWP2000). */
#ifndef ELM_H
#define ELM_H
#include <stdbool.h>
#include <stdint.h>

/* Whoever sends the commands: a program on the PC, or reader mode. */
struct elm_io {
    bool (*read)(uint8_t *c);                      /* next character of a command */
    void (*write)(const uint8_t *s, uint32_t len); /* reply text */
    uint32_t (*room)(void);                        /* how much write() can take */
};
extern const struct elm_io elm_usb; /* the first USB serial port */

/* As after power-on. The version and prompt are only sent if `greet` is set. */
void elm_start(const struct elm_io *client, bool greet);
void elm_poll(void);  /* call from the main loop */
#endif

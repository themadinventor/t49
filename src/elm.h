/* ELM327 mode: AT commands and OBD requests in text, for software that expects
 * an ELM327. K-line only: ISO 9141-2 and ISO 14230-4 (KWP2000). */
#ifndef ELM_H
#define ELM_H
void elm_start(void); /* as after power-on */
void elm_poll(void);  /* call from the main loop */
#endif

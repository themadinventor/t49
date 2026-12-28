/* A simulated ECU that insists on the timing of ISO 9141-2 and ISO 14230-2, and
 * the clock. For the tests that run the firmware's code on the PC. */
#ifndef ECU_H
#define ECU_H
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

#define MS 1000ull

extern uint64_t now; /* us */
extern int failures;
#define CHECK(c, ...) \
    do { if (!(c)) { failures++; printf("FAILED %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); puts(""); } } while (0)

enum ecu_kind { NONE, ISO, KWP_SLOW, KWP_FAST };
extern struct ecu {
    enum ecu_kind kind;
    bool session;
    bool silent;          /* answers inits only */
    bool corrupt;         /* wrong checksums */
    unsigned pending;     /* "response pending" messages before the reply */
    unsigned p2;          /* ms */
    void (*answer)(uint64_t t, const uint8_t *d, unsigned n); /* in place of the usual replies */
    uint8_t keys[2];
    unsigned inits, requests, wakes;
    uint8_t last[64];     /* the last message, checksum included */
    unsigned last_len;
} ecu;

extern bool low;          /* the T49 holds the line low */
extern bool interrupting; /* the test cuts messages and pulses short */

void ecu_plug_in(enum ecu_kind kind, uint8_t k1, uint8_t k2); /* the line must be quiet */
uint64_t ecu_send(uint64_t t, const uint8_t *d, unsigned n); /* returns when it ends */
void ecu_forget_init(void); /* the T49 gave up in the middle of one */
void step(void (*poll)(void)); /* one pass of the main loop */
#endif

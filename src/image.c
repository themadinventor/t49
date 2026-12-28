#include "image.h"
#include "mm32f103.h"

extern volatile uint32_t _boot_flag[4]; /* from ld/sections.ld */
#define FLAG0 0x544F4F42u /* "BOOT" */
#define FLAG1 (~FLAG0)

void system_reset(void)
{
    __asm volatile("dsb" ::: "memory");
    SCB_AIRCR = SCB_AIRCR_SYSRESETREQ;
    for (;;) {}
}

void boot_enter(void)
{
    __asm volatile("cpsid i");
    _boot_flag[0] = FLAG0;
    _boot_flag[1] = FLAG1;
    /* The chip buffers the latest write to RAM and a reset discards it (measured;
     * reading back does not help). So let that be one that does not matter. */
    _boot_flag[2] = 0;
    system_reset();
}

bool boot_requested(void)
{
    bool yes = _boot_flag[0] == FLAG0 && _boot_flag[1] == FLAG1;
    _boot_flag[0] = _boot_flag[1] = 0;
    return yes;
}

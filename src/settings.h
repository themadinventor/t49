/* The mode, remembered in the last page of the MCU's flash. */
#ifndef SETTINGS_H
#define SETTINGS_H
#include <stdbool.h>
#include <stdint.h>

#define SETTINGS_NONE (~0u)
uint32_t settings_load(void); /* SETTINGS_NONE if nothing valid is stored */
bool settings_save(uint32_t mode); /* stalls the CPU for some 20-40 ms */
#endif

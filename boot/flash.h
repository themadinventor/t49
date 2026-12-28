/* Writes the MCU's own flash, firmware area only. */
#ifndef FLASH_H
#define FLASH_H
#include <stdbool.h>
#include <stdint.h>

/* Erase one page of the firmware area, write it and check it. `offset` is from
 * APP_BASE and a multiple of FLASH_PAGE. */
bool flash_write_page(uint32_t offset, const uint8_t *data);
#endif

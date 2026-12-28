/* Writes the MCU's own flash, but not the bootloader. */
#ifndef FLASH_H
#define FLASH_H
#include <stdbool.h>
#include <stdint.h>

/* Erase one page, write `len` bytes (even, at most FLASH_PAGE) to its start and
 * check them. `offset` is from APP_BASE and a multiple of FLASH_PAGE. Stalls the
 * CPU for some 20-40 ms. */
bool flash_write_page(uint32_t offset, const void *data, uint32_t len);
#endif

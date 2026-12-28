/* The SPI flash would have room too, but it still holds the vendor's data. If
 * power fails while saving, the CRC is wrong and the default applies. */
#include "settings.h"
#include "crc32.h"
#include "flash.h"
#include "image.h"

#define MAGIC 0x53393454u /* "T49S" */
struct record { uint32_t magic, mode, crc; };

uint32_t settings_load(void)
{
    const volatile struct record *p = (const volatile struct record *)(APP_BASE + SETTINGS_OFFSET);
    struct record r = {p->magic, p->mode, p->crc};
    return r.magic == MAGIC && r.crc == crc32(&r, 8) ? r.mode : SETTINGS_NONE;
}

bool settings_save(uint32_t mode)
{
    struct record r = {MAGIC, mode, 0};
    r.crc = crc32(&r, 8);
    return flash_write_page(SETTINGS_OFFSET, &r, sizeof r);
}

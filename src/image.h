/* Flash layout and the contract between the bootloader and the firmware. */
#ifndef IMAGE_H
#define IMAGE_H
#include <stdbool.h>
#include <stdint.h>

#define APP_BASE 0x08002000u /* also in ld/flash.ld */
#define APP_MAX  0x1E000u    /* 120K, CRC included */
#define FLASH_PAGE 1024u
/* The last page holds the settings. ld/flash.ld keeps the firmware out of it, so
 * updates leave it alone. */
#define SETTINGS_OFFSET (APP_MAX - FLASH_PAGE)

/* Follows the vector table. A CRC-32 of the first `size` bytes comes right
 * after them; tools/addcrc.py appends it to the .bin file. */
#define IMAGE_MAGIC 0x41393454u /* "T49A" */
#define IMAGE_HEADER_OFFSET 0x150u
typedef struct {
    uint32_t magic;
    const void *size; /* a linker symbol, hence the type */
} image_header_t;

/* Restart into the bootloader. The request is kept in 16 bytes at the end of
 * RAM that no image uses; RAM survives a reset. */
__attribute__((noreturn)) void boot_enter(void);
/* For the bootloader: was it boot_enter()? Forgets the request. */
bool boot_requested(void);
__attribute__((noreturn)) void system_reset(void);
#endif

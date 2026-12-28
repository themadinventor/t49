/* The flash controller works like the STM32F103's: 1K pages, written 16 bits
 * at a time. The internal oscillator must be running, so don't switch it off.
 * This code runs from the same flash; the CPU simply stalls meanwhile. */
#include "flash.h"
#include "image.h"
#include "mm32f103.h"

static void wait(void)
{
    while (FLASH_SR & FLASH_SR_BSY) {}
}

bool flash_write_page(uint32_t offset, const void *src, uint32_t len)
{
    const uint8_t *data = src;
    if (offset % FLASH_PAGE || offset >= APP_MAX || len > FLASH_PAGE || len % 2)
        return false;
    volatile uint16_t *dst = (volatile uint16_t *)(APP_BASE + offset);

    if (FLASH_CR & FLASH_CR_LOCK) {
        FLASH_KEYR = 0x45670123;
        FLASH_KEYR = 0xCDEF89AB;
    }
    wait();
    FLASH_SR = FLASH_SR_FLAGS;
    FLASH_CR = FLASH_CR_PER;
    FLASH_AR = (uint32_t)dst;
    FLASH_CR = FLASH_CR_PER | FLASH_CR_STRT;
    wait();
    FLASH_CR = FLASH_CR_PG;
    for (uint32_t i = 0; i < len; i += 2) {
        dst[i / 2] = (uint16_t)(data[i] | data[i + 1] << 8);
        wait();
    }
    FLASH_CR = FLASH_CR_LOCK;

    for (uint32_t i = 0; i < len; i += 2)
        if (dst[i / 2] != (uint16_t)(data[i] | data[i + 1] << 8))
            return false;
    return true;
}

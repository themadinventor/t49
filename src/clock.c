#include "clock.h"
#include "mm32f103.h"

static bool wait_set(uint32_t mask)
{
    for (uint32_t i = 0; i < 200000; i++)
        if (RCC->CR & mask)
            return true;
    return false;
}

bool clock_init(void)
{
    if ((RCC->CFGR & RCC_CFGR_SWS_MASK) == RCC_CFGR_SWS_PLL)
        return true;

    RCC->CR |= RCC_CR_HSEON;
    if (!wait_set(RCC_CR_HSERDY))
        return false;

    FLASH_ACR = (FLASH_ACR & ~7u) | 1u; /* one wait state */

    RCC->CR &= ~RCC_CR_PLLON;
    RCC->CR = (RCC->CR & ~RCC_CR_PLL_MASK) | RCC_CR_PLLDN(5) | RCC_CR_PLLDM(0);
    RCC->CFGR = (RCC->CFGR & ~RCC_CFGR_PLLXTPRE) | RCC_CFGR_PLLSRC_HSE | RCC_CFGR_PPRE1_DIV2;
    RCC->CR |= RCC_CR_PLLON;
    if (!wait_set(RCC_CR_PLLRDY))
        return false;

    RCC->CFGR = (RCC->CFGR & ~RCC_CFGR_SW_MASK) | RCC_CFGR_SW_PLL;
    while ((RCC->CFGR & RCC_CFGR_SWS_MASK) != RCC_CFGR_SWS_PLL) {}
    return true;
}

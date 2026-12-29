/**
 * @file main.c
 * @brief Bootloader (16 KB). All decisions are made in OTA/boot_core.c, which
 *        is tested on the host. This file only provides flash access and the jump.
 */
#include <stdbool.h>
#include <string.h>
#include "board.h"
#include "boot_core.h"
#include "tcu_port.h"

bool boot_app_erase(void) { return board_flash_erase(FLASH_APP_ADDR, APP_MAX_SIZE); }
bool boot_app_write(uint32_t off, const uint8_t *buf, uint32_t len) { return board_flash_write(FLASH_APP_ADDR + off, buf, len); }
void boot_app_read(uint32_t off, uint8_t *buf, uint32_t len) { memcpy(buf, (const void *)(FLASH_APP_ADDR + off), len); }

void SysTick_Handler(void) { HAL_IncTick(); }

static bool vectors_ok(void)
{
    uint32_t sp = *(const uint32_t *)FLASH_APP_ADDR;
    uint32_t pc = *(const uint32_t *)(FLASH_APP_ADDR + 4u);
    return (sp > 0x20000000u) && (sp <= 0x20008000u) && (pc > FLASH_APP_ADDR) && (pc < (FLASH_APP_ADDR + APP_MAX_SIZE));
}

static void start_app(void)
{
    uint32_t sp = *(const uint32_t *)FLASH_APP_ADDR;
    uint32_t pc = *(const uint32_t *)(FLASH_APP_ADDR + 4u);
    (void)HAL_RCC_DeInit();
    (void)HAL_DeInit();
    SysTick->CTRL = 0u; SysTick->LOAD = 0u; SysTick->VAL = 0u;
    __disable_irq();
    SCB->VTOR = FLASH_APP_ADDR;
    __DSB(); __ISB();
    /* no C code may run between the stack switch and the jump */
    __ASM volatile ("msr msp, %0 \n bx %1" : : "r" (sp), "r" (pc) : );
}

int main(void)
{
    HAL_Init();
    board_clock_init();
    board_iwdg_start();     /* a hanging update or trial image ends in a reset */
    board_xflash_init();
    if (boot_run() && vectors_ok()) { start_app(); }
    for (;;) { }            /* watchdog reset, then the update logic runs again */
}

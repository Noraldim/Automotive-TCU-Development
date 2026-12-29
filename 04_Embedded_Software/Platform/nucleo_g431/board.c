/** @file board.c  Functions shared by application and bootloader. */
#include <stdbool.h>
#include <string.h>
#include "board.h"
#include "tcu_port.h"

static SPI_HandleTypeDef s_spi;

void board_clock_init(void)
{
    RCC_OscInitTypeDef osc = {0};
    RCC_ClkInitTypeDef clk = {0};
    __HAL_RCC_PWR_CLK_ENABLE();
    (void)HAL_PWREx_ControlVoltageScaling(PWR_REGULATOR_VOLTAGE_SCALE1_BOOST);
    osc.OscillatorType = RCC_OSCILLATORTYPE_HSE | RCC_OSCILLATORTYPE_LSI;
    osc.HSEState = RCC_HSE_ON;
    osc.LSIState = RCC_LSI_ON;
    osc.PLL.PLLState = RCC_PLL_ON;
    osc.PLL.PLLSource = RCC_PLLSOURCE_HSE;
    osc.PLL.PLLM = RCC_PLLM_DIV6;       /* 24 / 6 * 80 / 2 = 160 MHz */
    osc.PLL.PLLN = 80;
    osc.PLL.PLLP = RCC_PLLP_DIV2;
    osc.PLL.PLLQ = RCC_PLLQ_DIV2;
    osc.PLL.PLLR = RCC_PLLR_DIV2;
    if (HAL_RCC_OscConfig(&osc) != HAL_OK) { NVIC_SystemReset(); }
    clk.ClockType = RCC_CLOCKTYPE_SYSCLK | RCC_CLOCKTYPE_HCLK | RCC_CLOCKTYPE_PCLK1 | RCC_CLOCKTYPE_PCLK2;
    clk.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK;
    clk.AHBCLKDivider = RCC_SYSCLK_DIV1;
    clk.APB1CLKDivider = RCC_HCLK_DIV1;
    clk.APB2CLKDivider = RCC_HCLK_DIV1;
    if (HAL_RCC_ClockConfig(&clk, FLASH_LATENCY_4) != HAL_OK) { NVIC_SystemReset(); }
}

void board_iwdg_start(void)
{
    IWDG->KR = 0xCCCCu;
    IWDG->KR = 0x5555u;
    IWDG->PR = 4u;                      /* LSI 32 kHz / 64 = 500 Hz */
    IWDG->RLR = 4000u;                  /* 8 s: longer than the 4 s RTC wake-up in STOP mode */
    while (IWDG->SR != 0u) { }
    IWDG->KR = 0xAAAAu;
}
void port_wdg_kick(void) { IWDG->KR = 0xAAAAu; }

/* ---------------------------------------------------------- internal flash */

bool board_flash_erase(uint32_t addr, uint32_t len)
{
    FLASH_EraseInitTypeDef e = {0};
    uint32_t bad;
    e.TypeErase = FLASH_TYPEERASE_PAGES;
    e.Banks = FLASH_BANK_1;
    e.NbPages = 1u;
    bool ok = (HAL_FLASH_Unlock() == HAL_OK);
    for (uint32_t a = addr; ok && (a < (addr + len)); a += FLASH_PAGE_SIZE) {
        e.Page = (a - FLASH_BASE) / FLASH_PAGE_SIZE;
        ok = (HAL_FLASHEx_Erase(&e, &bad) == HAL_OK);
        port_wdg_kick();
    }
    (void)HAL_FLASH_Lock();
    return ok;
}

bool board_flash_write(uint32_t addr, const void *buf, uint32_t len)
{
    const uint8_t *p = (const uint8_t *)buf;
    bool ok = (HAL_FLASH_Unlock() == HAL_OK);
    for (uint32_t i = 0u; ok && (i < len); i += 8u) {
        uint64_t dw;
        memcpy(&dw, &p[i], 8u);
        ok = (HAL_FLASH_Program(FLASH_TYPEPROGRAM_DOUBLEWORD, addr + i, dw) == HAL_OK);
    }
    (void)HAL_FLASH_Lock();
    return ok && (memcmp((const void *)addr, buf, len) == 0);
}

/* ------------------------------------------------- W25Q16 external flash */

static void cs(bool on) { HAL_GPIO_WritePin(XF_CS_PORT, XF_CS_PIN, on ? GPIO_PIN_RESET : GPIO_PIN_SET); }
static bool tx(const uint8_t *d, uint16_t n) { return HAL_SPI_Transmit(&s_spi, (uint8_t *)d, n, 50u) == HAL_OK; }

void board_xflash_init(void)
{
    GPIO_InitTypeDef g = {0};
    __HAL_RCC_GPIOB_CLK_ENABLE();
    __HAL_RCC_SPI2_CLK_ENABLE();
    cs(false);
    g.Pin = XF_CS_PIN; g.Mode = GPIO_MODE_OUTPUT_PP; g.Speed = GPIO_SPEED_FREQ_HIGH;
    HAL_GPIO_Init(XF_CS_PORT, &g);
    g.Pin = GPIO_PIN_13 | GPIO_PIN_14 | GPIO_PIN_15; g.Mode = GPIO_MODE_AF_PP; g.Alternate = GPIO_AF5_SPI2;
    HAL_GPIO_Init(GPIOB, &g);
    s_spi.Instance = SPI2;
    s_spi.Init.Mode = SPI_MODE_MASTER;
    s_spi.Init.Direction = SPI_DIRECTION_2LINES;
    s_spi.Init.DataSize = SPI_DATASIZE_8BIT;
    s_spi.Init.CLKPolarity = SPI_POLARITY_LOW;
    s_spi.Init.CLKPhase = SPI_PHASE_1EDGE;
    s_spi.Init.NSS = SPI_NSS_SOFT;
    s_spi.Init.BaudRatePrescaler = SPI_BAUDRATEPRESCALER_8;     /* 20 MHz */
    s_spi.Init.FirstBit = SPI_FIRSTBIT_MSB;
    s_spi.Init.NSSPMode = SPI_NSS_PULSE_DISABLE;
    (void)HAL_SPI_Init(&s_spi);
    uint8_t wake = 0xABu;               /* release from deep power-down */
    cs(true); (void)tx(&wake, 1u); cs(false);
    HAL_Delay(1u);
}

static bool xf_wait(uint32_t timeout_ms)
{
    uint32_t t0 = HAL_GetTick();
    uint8_t c = 0x05u;
    uint8_t st = 1u;
    do {
        cs(true);
        bool ok = tx(&c, 1u) && (HAL_SPI_Receive(&s_spi, &st, 1u, 10u) == HAL_OK);
        cs(false);
        if (!ok) { return false; }
        if ((st & 1u) == 0u) { return true; }
        port_wdg_kick();
    } while ((HAL_GetTick() - t0) < timeout_ms);
    return false;
}

static bool xf_cmd(uint8_t op, uint32_t addr, const uint8_t *d, uint16_t n)
{
    uint8_t we = 0x06u;
    uint8_t h[4] = { op, (uint8_t)(addr >> 16), (uint8_t)(addr >> 8), (uint8_t)addr };
    cs(true); bool ok = tx(&we, 1u); cs(false);
    cs(true); ok = ok && tx(h, 4u) && ((n == 0u) || tx(d, n)); cs(false);
    return ok;
}

bool port_xflash_erase(uint32_t addr) { return xf_cmd(0x20u, addr, NULL, 0u) && xf_wait(500u); }

bool port_xflash_write(uint32_t addr, const uint8_t *buf, size_t len)
{
    while (len > 0u) {
        uint32_t n = 256u - (addr & 0xFFu);     /* stay inside one page */
        if (n > len) { n = len; }
        if (!xf_cmd(0x02u, addr, buf, (uint16_t)n) || !xf_wait(10u)) { return false; }
        addr += n; buf += n; len -= n;
    }
    return true;
}

bool port_xflash_read(uint32_t addr, uint8_t *buf, size_t len)
{
    uint8_t h[4] = { 0x03u, (uint8_t)(addr >> 16), (uint8_t)(addr >> 8), (uint8_t)addr };
    cs(true);
    bool ok = tx(h, 4u) && (HAL_SPI_Receive(&s_spi, buf, (uint16_t)len, 100u) == HAL_OK);
    cs(false);
    return ok;
}

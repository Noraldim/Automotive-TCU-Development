/**
 * @file board.h
 * @brief Pin assignment, identical on the Nucleo-G431RB and on the custom PCB.
 *
 * PB8 is avoided on purpose: it doubles as BOOT0, and an idle (high) CAN RX
 * line there would start the ROM bootloader after every reset.
 */
#ifndef BOARD_H
#define BOARD_H
#include "stm32g4xx_hal.h"

/* PA11/PA12 FDCAN1 (AF9), PA8 transceiver standby (high = standby) */
#define CAN_STBY_PORT   GPIOA
#define CAN_STBY_PIN    GPIO_PIN_8
/* PA9/PA10 USART1 (AF7) to SIM7600; PB10/PB11 USART3 (AF7) to GNSS;
 * PA2/PA3 LPUART1 (AF12) console, on the Nucleo routed to the ST-LINK */
/* PB13/PB14/PB15 SPI2 (AF5) to W25Q16, PB12 chip select */
#define XF_CS_PORT      GPIOB
#define XF_CS_PIN       GPIO_PIN_12
/* PA0 ADC1_IN1 supply divider 100k/10k; PA1 ADC1_IN2 NTC 10k B3435 to GND, 10k pull-up */
#define VBAT_DIV_NUM    11
#define VBAT_DIODE_MV   20      /* drop of the ideal-diode MOSFET, sense point is behind it */
/* modem rail enable (active high) and PWRKEY transistor (high = pressed) */
#define MDM_EN_PORT     GPIOC
#define MDM_EN_PIN      GPIO_PIN_6
#define MDM_KEY_PORT    GPIOC
#define MDM_KEY_PIN     GPIO_PIN_7
/* GNSS supply switch on the custom PCB (active high, off in sleep; unused on the Nucleo) */
#define GNSS_EN_PORT    GPIOC
#define GNSS_EN_PIN     GPIO_PIN_3
/* LEDs, active high */
#define LED_PORT        GPIOC
#define LED_STATUS_PIN  GPIO_PIN_0
#define LED_LINK_PIN    GPIO_PIN_1
#define LED_FAULT_PIN   GPIO_PIN_2

/* internal flash map (128 KB, 2 KB pages) */
#define FLASH_APP_ADDR  0x08004000u     /* 104 KB application */
#define FLASH_NVM_ADDR  0x0801F000u     /* 2 pages, one per slot */

void board_clock_init(void);            /* HSE 24 MHz -> 160 MHz */
void board_xflash_init(void);
void board_iwdg_start(void);            /* 8 s */
bool board_flash_erase(uint32_t addr, uint32_t len);
bool board_flash_write(uint32_t addr, const void *buf, uint32_t len);   /* len multiple of 8 */
#endif

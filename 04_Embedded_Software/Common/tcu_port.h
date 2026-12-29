/**
 * @file tcu_port.h
 * @brief Hardware abstraction. The application only touches hardware through
 *        these functions, so the same source runs on STM32G431, on the Wokwi
 *        Blue Pill and as a host library (software-in-the-loop).
 *
 * All functions are non-blocking unless stated otherwise.
 */
#ifndef TCU_PORT_H
#define TCU_PORT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "can_types.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum { PORT_UART_LTE = 0, PORT_UART_GNSS = 1 } port_uart_t;
typedef enum { PORT_LED_STATUS = 0, PORT_LED_LINK, PORT_LED_FAULT } port_led_t;
typedef enum { PORT_CAN_ACTIVE = 0, PORT_CAN_PASSIVE, PORT_CAN_BUS_OFF } port_can_state_t;
typedef enum { PORT_RST_POWER = 0, PORT_RST_SOFTWARE, PORT_RST_WATCHDOG } port_reset_t;

/* time, reset, watchdog */
uint32_t         port_millis(void);
void             port_wdg_kick(void);
port_reset_t     port_reset_reason(void);
void             port_reset(void);              /* may return in simulation */
void             port_sleep(bool enter);        /* low-power hint, CAN wakes */

/* CAN */
bool             port_can_send(const can_frame_t *f);
bool             port_can_recv(can_frame_t *f);
port_can_state_t port_can_state(void);
void             port_can_restart(void);

/* UARTs */
size_t           port_uart_read(port_uart_t u, uint8_t *buf, size_t max);
size_t           port_uart_write(port_uart_t u, const uint8_t *buf, size_t len);

/* analogue and discrete I/O */
int32_t          port_vbat_mv(void);            /* at the 12 V input */
int32_t          port_temp_dc(void);            /* board temperature, 0.1 degC */
void             port_led(port_led_t led, bool on);
void             port_modem_power(bool on);     /* load switch of the modem rail */
void             port_modem_pwrkey(bool pressed);

/* non-volatile configuration: two independent slots, blocking (<30 ms) */
#define PORT_NVM_SLOT_SIZE  512u
bool             port_nvm_read(uint8_t slot, void *buf, size_t len);
bool             port_nvm_write(uint8_t slot, const void *buf, size_t len);

/* external SPI flash used for OTA staging, blocking per call */
#define PORT_XFLASH_SECTOR  4096u
bool             port_xflash_erase(uint32_t addr);              /* one sector */
bool             port_xflash_write(uint32_t addr, const uint8_t *buf, size_t len);
bool             port_xflash_read(uint32_t addr, uint8_t *buf, size_t len);

void             port_log(const char *line);    /* newline is added by port */

#ifdef __cplusplus
}
#endif
#endif /* TCU_PORT_H */

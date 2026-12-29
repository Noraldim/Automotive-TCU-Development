/**
 * @file mcp2515.h
 * @brief Driver for the MCP2515 SPI CAN controller. Used where the MCU has no
 *        CAN peripheral or, as in Wokwi, where it is not simulated.
 */
#ifndef MCP2515_H
#define MCP2515_H
#include <stdbool.h>
#include <stdint.h>
#include "can_types.h"
#ifdef __cplusplus
extern "C" {
#endif

/* provided by the board: chip select and one full-duplex byte */
void    mcp_port_select(bool on);
uint8_t mcp_port_xfer(uint8_t out);

/** Reset, bit timing 500 kbit/s from a 16 MHz crystal, filters, normal mode. */
bool    mcp2515_init(const uint16_t *ids, uint8_t count);
bool    mcp2515_send(const can_frame_t *f);
bool    mcp2515_recv(can_frame_t *f);
/** EFLG: bit5 bus-off, bits 4..3 error-passive, bits 7..6 receive overflow */
uint8_t mcp2515_errors(void);
#ifdef __cplusplus
}
#endif
#endif

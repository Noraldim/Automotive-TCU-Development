/** @file can_manager.h  Frame dispatch, status transmission and bus-off recovery. */
#ifndef CAN_MANAGER_H
#define CAN_MANAGER_H
#include <stdbool.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
void canm_init(uint32_t now);
void canm_task(uint32_t now);
bool canm_bus_off(void);
/** Content of the TCU_STATUS frame. */
void canm_set_status(uint8_t link_state, uint8_t gnss_fix, uint8_t dtc_count, uint8_t mode);
void canm_uds_reply(const uint8_t *data, uint16_t len, uint32_t now);
void canm_set_silent(bool silent);      /* no periodic frames while asleep */
#ifdef __cplusplus
}
#endif
#endif

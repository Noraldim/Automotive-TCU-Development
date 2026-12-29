/** @file isotp.h  ISO 15765-2 transport, one half-duplex channel, normal addressing. */
#ifndef ISOTP_H
#define ISOTP_H
#include <stdbool.h>
#include <stdint.h>
#include "can_types.h"
#include "tcu_config.h"
#ifdef __cplusplus
extern "C" {
#endif

typedef bool (*isotp_tx_fn)(const can_frame_t *f);
typedef void (*isotp_rx_fn)(const uint8_t *data, uint16_t len, bool functional);

typedef struct {
    uint32_t    tx_id;
    isotp_tx_fn send;
    isotp_rx_fn on_message;
    /* reception */
    uint8_t  rx_buf[TCU_ISOTP_BUF];
    uint16_t rx_len, rx_pos;
    uint8_t  rx_sn;
    bool     rx_active;
    uint32_t rx_t;
    /* transmission */
    uint8_t  tx_buf[TCU_ISOTP_BUF];
    uint16_t tx_len, tx_pos;
    uint8_t  tx_sn, tx_bs, tx_bs_cnt, tx_wait_cnt;
    uint8_t  tx_state;
    uint32_t tx_stmin, tx_t;
} isotp_t;

void isotp_init(isotp_t *c, uint32_t tx_id, isotp_tx_fn send, isotp_rx_fn on_message);
void isotp_on_frame(isotp_t *c, const can_frame_t *f, bool functional, uint32_t now);
bool isotp_send(isotp_t *c, const uint8_t *data, uint16_t len, uint32_t now);
void isotp_task(isotp_t *c, uint32_t now);
bool isotp_tx_busy(const isotp_t *c);
#ifdef __cplusplus
}
#endif
#endif

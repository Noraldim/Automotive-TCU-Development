/** @file isotp.c */
#include "isotp.h"
#include <string.h>

enum { TX_IDLE = 0, TX_WAIT_FC, TX_SENDING };
#define N_BS_MS     1000u   /* wait for flow control */
#define N_CR_MS     1000u   /* wait for consecutive frame */
#define STMIN_OWN   2u
#define WAIT_MAX    10u
#define PAD         0xCCu

static bool tx_frame(const isotp_t *c, const uint8_t *data, uint8_t len)
{
    can_frame_t f;
    f.id = c->tx_id;
    f.dlc = 8u;
    memset(f.data, PAD, 8u);
    memcpy(f.data, data, len);
    return c->send(&f);
}

static void send_fc(const isotp_t *c, uint8_t status)
{
    uint8_t fc[3];
    fc[0] = (uint8_t)(0x30u | status); fc[1] = 0u; fc[2] = STMIN_OWN;
    (void)tx_frame(c, fc, 3u);
}

void isotp_init(isotp_t *c, uint32_t tx_id, isotp_tx_fn send, isotp_rx_fn on_message)
{
    memset(c, 0, sizeof *c);
    c->tx_id = tx_id; c->send = send; c->on_message = on_message;
}

bool isotp_tx_busy(const isotp_t *c) { return c->tx_state != (uint8_t)TX_IDLE; }

bool isotp_send(isotp_t *c, const uint8_t *data, uint16_t len, uint32_t now)
{
    uint8_t p[8];
    if (isotp_tx_busy(c) || (len == 0u) || (len > TCU_ISOTP_BUF)) { return false; }
    if (len <= 7u) {
        p[0] = (uint8_t)len;
        memcpy(&p[1], data, len);
        return tx_frame(c, p, (uint8_t)(len + 1u));
    }
    memcpy(c->tx_buf, data, len);
    c->tx_len = len; c->tx_pos = 6u; c->tx_sn = 1u; c->tx_wait_cnt = 0u;
    p[0] = (uint8_t)(0x10u | (len >> 8)); p[1] = (uint8_t)len;
    memcpy(&p[2], data, 6u);
    if (!tx_frame(c, p, 8u)) { return false; }
    c->tx_state = TX_WAIT_FC; c->tx_t = now;
    return true;
}

static void on_flow_control(isotp_t *c, const uint8_t *d, uint32_t now)
{
    if (c->tx_state != (uint8_t)TX_WAIT_FC) { return; }
    switch (d[0] & 0x0Fu) {
    case 0u:
        c->tx_bs = d[1]; c->tx_bs_cnt = 0u;
        /* 0x00..0x7F ms; 0xF1..0xF9 are 100..900 us, rounded up to 1 ms */
        c->tx_stmin = (d[2] <= 0x7Fu) ? d[2] : (((d[2] >= 0xF1u) && (d[2] <= 0xF9u)) ? 1u : 0x7Fu);
        c->tx_state = TX_SENDING;
        c->tx_t = now - c->tx_stmin;            /* first CF may go immediately */
        break;
    case 1u:
        c->tx_t = now;
        if (++c->tx_wait_cnt > WAIT_MAX) { c->tx_state = TX_IDLE; }
        break;
    default:                                    /* overflow or reserved */
        c->tx_state = TX_IDLE;
        break;
    }
}

void isotp_on_frame(isotp_t *c, const can_frame_t *f, bool functional, uint32_t now)
{
    const uint8_t *d = f->data;
    if (f->dlc < 1u) { return; }
    switch (d[0] >> 4) {
    case 0u: {
        uint8_t len = d[0] & 0x0Fu;
        if ((len == 0u) || (len > 7u) || (f->dlc <= len)) { return; }
        c->rx_active = false;
        c->on_message(&d[1], len, functional);
        break; }
    case 1u:
        if (functional || (f->dlc != 8u)) { return; }
        c->rx_len = (uint16_t)(((uint16_t)(d[0] & 0x0Fu) << 8) | d[1]);
        if (c->rx_len < 8u) { return; }
        if (c->rx_len > TCU_ISOTP_BUF) { send_fc(c, 2u); return; }
        memcpy(c->rx_buf, &d[2], 6u);
        c->rx_pos = 6u; c->rx_sn = 1u; c->rx_active = true; c->rx_t = now;
        send_fc(c, 0u);
        break;
    case 2u: {
        uint16_t left;
        if (!c->rx_active || functional) { return; }
        if ((d[0] & 0x0Fu) != c->rx_sn) { c->rx_active = false; return; }
        left = (uint16_t)(c->rx_len - c->rx_pos);
        if (left > 7u) { left = 7u; }
        if (f->dlc <= left) { c->rx_active = false; return; }
        memcpy(&c->rx_buf[c->rx_pos], &d[1], left);
        c->rx_pos = (uint16_t)(c->rx_pos + left);
        c->rx_sn = (uint8_t)((c->rx_sn + 1u) & 0x0Fu);
        c->rx_t = now;
        if (c->rx_pos >= c->rx_len) { c->rx_active = false; c->on_message(c->rx_buf, c->rx_len, false); }
        break; }
    case 3u:
        if (f->dlc >= 3u) { on_flow_control(c, d, now); }
        break;
    default:
        break;
    }
}

void isotp_task(isotp_t *c, uint32_t now)
{
    if (c->rx_active && ((now - c->rx_t) > N_CR_MS)) { c->rx_active = false; }
    if (c->tx_state == (uint8_t)TX_WAIT_FC) {
        if ((now - c->tx_t) > N_BS_MS) { c->tx_state = TX_IDLE; }
    } else if ((c->tx_state == (uint8_t)TX_SENDING) && ((now - c->tx_t) >= c->tx_stmin)) {
        uint8_t p[8];
        uint16_t n = (uint16_t)(c->tx_len - c->tx_pos);
        if (n > 7u) { n = 7u; }
        p[0] = (uint8_t)(0x20u | c->tx_sn);
        memcpy(&p[1], &c->tx_buf[c->tx_pos], n);
        if (!tx_frame(c, p, (uint8_t)(n + 1u))) { return; }     /* mailbox full: retry */
        c->tx_pos = (uint16_t)(c->tx_pos + n);
        c->tx_sn = (uint8_t)((c->tx_sn + 1u) & 0x0Fu);
        c->tx_t = now;
        if (c->tx_pos >= c->tx_len) { c->tx_state = TX_IDLE; }
        else if ((c->tx_bs != 0u) && (++c->tx_bs_cnt >= c->tx_bs)) { c->tx_state = TX_WAIT_FC; }
        else { /* continue */ }
    } else { /* idle */ }
}

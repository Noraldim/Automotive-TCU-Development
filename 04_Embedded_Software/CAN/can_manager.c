/** @file can_manager.c */
#include "can_manager.h"
#include <string.h>
#include "isotp.h"
#include "strbuf.h"
#include "tcu_config.h"
#include "tcu_port.h"
#include "uds.h"
#include "vehicle_can.h"
#include "crc.h"

#define RX_BUDGET           32u     /* frames per call, bounds execution time */
#define RECOVER_FAST_MS     100u
#define RECOVER_SLOW_MS     1000u
#define RECOVER_FAST_TRIES  5u
#define RECOVER_STABLE_MS   2000u

static isotp_t  s_tp;
static uint8_t  s_status[4];
static uint8_t  s_counter;
static uint32_t s_t_status, s_t_recover, s_t_active;
static uint8_t  s_tries;
static bool     s_bus_off, s_silent;

static void on_uds(const uint8_t *d, uint16_t len, bool functional) { uds_request(d, len, functional, UDS_SRC_CAN); }

void canm_init(uint32_t now)
{
    isotp_init(&s_tp, CAN_ID_DIAG_RESP, port_can_send, on_uds);
    memset(s_status, 0, sizeof s_status);
    s_counter = 0u; s_t_status = now; s_t_recover = now; s_t_active = now;
    s_tries = 0u; s_bus_off = false; s_silent = false;
}

bool canm_bus_off(void) { return s_bus_off; }
void canm_set_silent(bool silent) { s_silent = silent; }

void canm_set_status(uint8_t link_state, uint8_t gnss_fix, uint8_t dtc_count, uint8_t mode)
{
    s_status[0] = link_state; s_status[1] = gnss_fix; s_status[2] = dtc_count; s_status[3] = mode;
}

void canm_uds_reply(const uint8_t *data, uint16_t len, uint32_t now) { (void)isotp_send(&s_tp, data, len, now); }

static void supervise(uint32_t now)
{
    if (port_can_state() == PORT_CAN_BUS_OFF) {
        uint32_t wait = (s_tries < RECOVER_FAST_TRIES) ? RECOVER_FAST_MS : RECOVER_SLOW_MS;
        if (!s_bus_off) { s_bus_off = true; s_t_recover = now; log_msg("CAN", "bus-off"); }
        s_t_active = now;
        if ((now - s_t_recover) >= wait) {
            s_t_recover = now;
            if (s_tries < 255u) { s_tries++; }
            port_can_restart();
        }
    } else {
        if (s_bus_off) { s_bus_off = false; s_t_active = now; log_val("CAN", "recovered, tries", s_tries); }
        if ((now - s_t_active) >= RECOVER_STABLE_MS) { s_tries = 0u; }
    }
}

static void send_status(uint32_t now)
{
    can_frame_t f;
    uint8_t tmp[8];
    if (s_silent || s_bus_off || ((now - s_t_status) < TCU_STATUS_TX_MS)) { return; }
    s_t_status = now;
    f.id = CAN_ID_TCU_STATUS; f.dlc = 8u;
    memcpy(f.data, s_status, 4u);
    f.data[4] = 0u; f.data[5] = 0u;
    f.data[6] = s_counter;
    s_counter = (uint8_t)((s_counter + 1u) & 0x0Fu);
    tmp[0] = (uint8_t)f.id;
    memcpy(&tmp[1], f.data, 7u);
    f.data[7] = crc8_j1850(tmp, 8u);
    (void)port_can_send(&f);
}

void canm_task(uint32_t now)
{
    can_frame_t f;
    for (uint8_t i = 0u; (i < RX_BUDGET) && port_can_recv(&f); i++) {
        if (vcan_on_frame(&f, now)) { continue; }
        if (f.id == CAN_ID_DIAG_REQ) { isotp_on_frame(&s_tp, &f, false, now); }
        else if (f.id == CAN_ID_DIAG_FUNC) { isotp_on_frame(&s_tp, &f, true, now); }
        else { /* not for us */ }
    }
    supervise(now);
    isotp_task(&s_tp, now);
    send_status(now);
}

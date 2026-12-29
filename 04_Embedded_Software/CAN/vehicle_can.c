/** @file vehicle_can.c */
#include "vehicle_can.h"
#include <string.h>
#include "crc.h"

#define E2E_FAIL_LIMIT  3u

static const struct { uint16_t id; uint16_t timeout_ms; } MSG[VMSG_COUNT] = {
    [VMSG_ENGINE] = { CAN_ID_ENGINE_1, 500u  },
    [VMSG_SPEED]  = { CAN_ID_SPEED_1,  500u  },
    [VMSG_BODY]   = { CAN_ID_BODY_1,   1000u },
    [VMSG_ODO]    = { CAN_ID_ODO_1,    1000u },
};

static struct { uint32_t last_ok; uint8_t counter; uint8_t bad; bool seen; } s_rx[VMSG_COUNT];
static vehicle_t s_v;
static uint32_t  s_last_any;
static bool      s_any;

void vcan_init(uint32_t now)
{
    memset(&s_v, 0, sizeof s_v);
    memset(s_rx, 0, sizeof s_rx);
    for (uint8_t i = 0u; i < (uint8_t)VMSG_COUNT; i++) { s_rx[i].last_ok = now; }
    s_last_any = now;
    s_any = false;
}

/** Byte 6 low nibble: alive counter. Byte 7: CRC-8 over ID low byte + bytes 0..6. */
static bool e2e_check(vmsg_t m, const can_frame_t *f)
{
    uint8_t tmp[8];
    uint8_t cnt = f->data[6] & 0x0Fu;
    tmp[0] = (uint8_t)f->id;
    memcpy(&tmp[1], f->data, 7u);
    bool ok = (crc8_j1850(tmp, 8u) == f->data[7]);
    if (ok) {
        uint8_t delta = (uint8_t)((cnt - s_rx[m].counter) & 0x0Fu);
        /* after a stale period or an error burst any counter re-synchronises */
        ok = !s_rx[m].seen || (delta != 0u);
        s_rx[m].counter = cnt;
        s_rx[m].seen = true;
    }
    if (ok) { s_rx[m].bad = 0u; }
    else if (s_rx[m].bad < 255u) { s_rx[m].bad++; }
    else { /* saturated */ }
    return ok;
}

static uint16_t u16le(const uint8_t *p) { return (uint16_t)(p[0] | ((uint16_t)p[1] << 8)); }

static uint8_t clamp100(uint32_t v) { return (uint8_t)((v > 100u) ? 100u : v); }

bool vcan_on_frame(const can_frame_t *f, uint32_t now)
{
    uint8_t m;
    const uint8_t *d = f->data;
    for (m = 0u; m < (uint8_t)VMSG_COUNT; m++) { if (MSG[m].id == f->id) { break; } }
    if (m == (uint8_t)VMSG_COUNT) { return false; }
    s_last_any = now;
    s_any = true;
    if ((f->dlc != 8u) || !e2e_check((vmsg_t)m, f)) {
        if ((f->dlc != 8u) && (s_rx[m].bad < 255u)) { s_rx[m].bad++; }
        return true;
    }
    s_rx[m].last_ok = now;
    switch ((vmsg_t)m) {
    case VMSG_ENGINE:
        s_v.rpm = (uint16_t)(u16le(d) / 4u);
        s_v.coolant_c = (int16_t)((int16_t)d[2] - 40);
        s_v.throttle_pct = clamp100(((uint32_t)d[3] * 2u) / 5u);
        break;
    case VMSG_SPEED:
        s_v.speed_x100 = u16le(d);
        s_v.brake = (d[2] & 1u) != 0u;
        break;
    case VMSG_BODY:
        s_v.ignition = d[0] & 3u;
        s_v.doors = (uint8_t)((d[0] >> 2) & 0x1Fu);
        s_v.locked = (d[0] & 0x80u) != 0u;
        s_v.fuel_pct = clamp100((uint32_t)d[1] / 2u);
        break;
    default:
        s_v.odo_x10 = (uint32_t)u16le(d) | ((uint32_t)u16le(&d[2]) << 16);
        break;
    }
    return true;
}

const vehicle_t *vcan_data(void) { return &s_v; }
bool vcan_timeout(vmsg_t m, uint32_t now) { return (now - s_rx[m].last_ok) > MSG[m].timeout_ms; }
bool vcan_e2e_failing(vmsg_t m) { return s_rx[m].bad >= E2E_FAIL_LIMIT; }
bool vcan_valid(vmsg_t m, uint32_t now) { return s_rx[m].seen && !vcan_timeout(m, now) && !vcan_e2e_failing(m); }
uint32_t vcan_last_rx(void) { return s_last_any; }
bool vcan_any_rx(void) { return s_any; }

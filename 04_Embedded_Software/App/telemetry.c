/** @file telemetry.c */
#include "telemetry.h"
#include "strbuf.h"
#include "tcu_config.h"

static sample_t s_ring[TCU_STORE_DEPTH];
static uint16_t s_tail, s_count;
static uint32_t s_dropped;

void store_init(void) { s_tail = 0u; s_count = 0u; s_dropped = 0u; }

void store_push(const sample_t *s)
{
    if (s_count == TCU_STORE_DEPTH) { store_pop(); s_dropped++; }
    s_ring[(s_tail + s_count) % TCU_STORE_DEPTH] = *s;
    s_count++;
}

const sample_t *store_peek(void) { return (s_count > 0u) ? &s_ring[s_tail] : NULL; }

void store_pop(void)
{
    if (s_count > 0u) { s_tail = (uint16_t)((s_tail + 1u) % TCU_STORE_DEPTH); s_count--; }
}

uint16_t store_count(void) { return s_count; }
uint32_t store_dropped(void) { return s_dropped; }

void store_mark_offline(void)
{
    for (uint16_t i = 0u; i < s_count; i++) { s_ring[(s_tail + i) % TCU_STORE_DEPTH].flags |= TS_OFFLINE; }
}

static void key(sb_t *s, const char *k) { sb_str(s, ",\""); sb_str(s, k); sb_str(s, "\":"); }
static void flag(sb_t *s, const char *k, bool v) { key(s, k); sb_str(s, v ? "true" : "false"); }

bool telemetry_json(const sample_t *t, char *buf, size_t cap)
{
    sb_t s;
    sb_init(&s, buf, cap);
    sb_str(&s, "{\"v\":1,\"seq\":"); sb_u32(&s, t->seq);
    key(&s, "ts"); sb_u32(&s, t->epoch);
    if ((t->flags & TS_FIX) != 0u) {
        key(&s, "lat"); sb_fix(&s, t->lat_e7, 7u);
        key(&s, "lon"); sb_fix(&s, t->lon_e7, 7u);
        key(&s, "alt"); sb_i32(&s, t->alt_m);
        key(&s, "hdg"); sb_fix(&s, (int32_t)t->course_x10, 1u);
    }
    key(&s, "sats"); sb_u32(&s, t->sats);
    /* signals whose message is missing or invalid are left out, never faked */
    if ((t->flags & TS_SPEED) != 0u) {
        key(&s, "spd"); sb_fix(&s, (int32_t)t->speed_x100, 2u);
        flag(&s, "brk", (t->flags & TS_BRAKE) != 0u);
    }
    if ((t->flags & TS_ENGINE) != 0u) {
        key(&s, "rpm"); sb_u32(&s, t->rpm);
        key(&s, "clt"); sb_i32(&s, t->coolant_c);
        key(&s, "thr"); sb_u32(&s, t->throttle);
    }
    if ((t->flags & TS_BODY) != 0u) {
        key(&s, "ign"); sb_u32(&s, t->ignition);
        key(&s, "fuel"); sb_u32(&s, t->fuel);
        key(&s, "door"); sb_u32(&s, t->doors);
        flag(&s, "lock", (t->flags & TS_LOCKED) != 0u);
    }
    if ((t->flags & TS_ODO) != 0u) { key(&s, "odo"); sb_fix(&s, (int32_t)t->odo_x10, 1u); }
    key(&s, "vbat"); sb_fix(&s, (int32_t)t->vbat_mv, 3u);
    key(&s, "tmp"); sb_fix(&s, t->temp_dc, 1u);
    key(&s, "csq"); sb_u32(&s, t->csq);
    key(&s, "dtc"); sb_u32(&s, t->dtcs);
    if ((t->flags & TS_OFFLINE) != 0u) { flag(&s, "buf", true); }
    sb_ch(&s, '}');
    return !s.overflow;
}

/** @file uds.c */
#include "uds.h"
#include <string.h>
#include "can_manager.h"
#include "dtc.h"
#include "gnss.h"
#include "modem.h"
#include "nvm.h"
#include "tcu_config.h"
#include "tcu_port.h"
#include "vehicle_can.h"

#define NRC_SERVICE      0x11u
#define NRC_SUBFUNC      0x12u
#define NRC_LENGTH       0x13u
#define NRC_TOO_LONG     0x14u
#define NRC_CONDITIONS   0x22u
#define NRC_SEQUENCE     0x24u
#define NRC_RANGE        0x31u
#define NRC_DENIED       0x33u
#define NRC_KEY          0x35u
#define NRC_ATTEMPTS     0x36u
#define NRC_DELAY        0x37u
#define NRC_SVC_SESSION  0x7Fu

#define S3_MS            5000u
#define LOCKOUT_MS       10000u
#define SESSION_DEFAULT  1u
#define SESSION_EXTENDED 3u

static uint8_t  s_session, s_attempts;
static bool     s_unlocked, s_seed_sent, s_reset, s_locked_out;
static uint32_t s_t_s3, s_t_reset, s_t_lock, s_seed, s_now;

void uds_init(uint32_t now)
{
    s_session = SESSION_DEFAULT; s_attempts = 0u; s_unlocked = false; s_seed_sent = false;
    s_reset = false; s_locked_out = false; s_t_s3 = now; s_now = now; s_seed = 0x5A17C3E9u;
}

uint8_t uds_session(void) { return s_session; }

void uds_task(uint32_t now)
{
    s_now = now;
    if ((s_session != SESSION_DEFAULT) && ((now - s_t_s3) > S3_MS)) { s_session = SESSION_DEFAULT; s_unlocked = false; }
    if (s_locked_out && ((now - s_t_lock) > LOCKOUT_MS)) { s_locked_out = false; s_attempts = 0u; }
    if (s_reset && ((now - s_t_reset) > 50u)) {     /* let the response leave first */
        s_reset = false;
        (void)nvm_flush();
        port_reset();
    }
}

/** Demo algorithm. A series ECU uses an OEM-specific, HSM-backed one. */
static uint32_t key_from_seed(uint32_t seed)
{
    uint32_t k = seed ^ 0x54435544u;
    for (uint8_t i = 0u; i < 8u; i++) { k = ((k << 5) | (k >> 27)) + 0x9E3779B9u; }
    return k;
}

static uint16_t neg(uint8_t *r, uint8_t sid, uint8_t nrc) { r[0] = 0x7Fu; r[1] = sid; r[2] = nrc; return 3u; }

static uint16_t put16(uint8_t *p, uint16_t v) { p[0] = (uint8_t)(v >> 8); p[1] = (uint8_t)v; return 2u; }
static uint16_t put32(uint8_t *p, uint32_t v) { (void)put16(p, (uint16_t)(v >> 16)); (void)put16(&p[2], (uint16_t)v); return 4u; }
static uint16_t putstr(uint8_t *p, const char *s) { uint16_t n = (uint16_t)strlen(s); memcpy(p, s, n); return n; }

/** Appends the value of a DID. Returns 0 when the DID is unknown. */
static uint16_t read_did(uint16_t did, uint8_t *p)
{
    const vehicle_t *v = vcan_data();
    switch (did) {
    case 0xF190u: return putstr(p, g_nvm.vin);
    case 0xF18Cu: return putstr(p, TCU_SERIAL_STR);
    case 0xF195u: return putstr(p, TCU_SW_VERSION_STR);
    case 0xF191u: return putstr(p, TCU_HW_VERSION_STR);
    case 0xF186u: p[0] = s_session; return 1u;
    case 0xD001u: return put16(p, (uint16_t)port_vbat_mv());
    case 0xD002u: {
        const nmea_data_t *g = gnss_data();
        p[0] = gnss_has_fix(s_now) ? 1u : 0u;
        (void)put32(&p[1], (uint32_t)g->lat_e7); (void)put32(&p[5], (uint32_t)g->lon_e7);
        p[9] = g->satellites;
        return 10u; }
    case 0xD003u: p[0] = (uint8_t)modem_link(); p[1] = modem_csq(); p[2] = (uint8_t)modem_fault(); return 3u;
    case 0xD004u: return (modem_imei()[0] != '\0') ? putstr(p, modem_imei()) : putstr(p, "000000000000000");
    case 0xD005u: (void)put16(p, v->speed_x100); (void)put16(&p[2], v->rpm); return 4u;
    case 0xD006u: return put16(p, (uint16_t)port_temp_dc());
    case 0xD007u: return put16(p, g_nvm.boot_count);
    default: return 0u;
    }
}

static uint16_t svc_read_did(const uint8_t *q, uint16_t len, uint8_t *r)
{
    uint16_t n = 1u;
    if ((len < 3u) || ((len & 1u) == 0u)) { return neg(r, 0x22u, NRC_LENGTH); }
    r[0] = 0x62u;
    for (uint16_t i = 1u; i < len; i += 2u) {
        uint16_t did = (uint16_t)(((uint16_t)q[i] << 8) | q[i + 1u]);
        if ((n + 2u + 24u) > UDS_RESP_MAX) { return neg(r, 0x22u, NRC_TOO_LONG); }
        uint16_t k = read_did(did, &r[n + 2u]);
        if (k == 0u) { continue; }              /* unsupported DIDs are skipped */
        r[n] = q[i]; r[n + 1u] = q[i + 1u];
        n = (uint16_t)(n + 2u + k);
    }
    return (n > 1u) ? n : neg(r, 0x22u, NRC_RANGE);
}

static uint16_t put_dtc(uint8_t *p, dtc_id_t id)
{
    uint32_t c = dtc_code(id);
    p[0] = (uint8_t)(c >> 16); p[1] = (uint8_t)(c >> 8); p[2] = (uint8_t)c;
    return 3u;
}

static uint16_t svc_read_dtc(const uint8_t *q, uint16_t len, uint8_t *r)
{
    uint8_t sub;
    uint16_t n;
    if (len < 2u) { return neg(r, 0x19u, NRC_LENGTH); }
    sub = q[1] & 0x7Fu;
    r[0] = 0x59u; r[1] = sub;
    switch (sub) {
    case 0x01u:
        if (len != 3u) { return neg(r, 0x19u, NRC_LENGTH); }
        r[2] = DTC_STATUS_MASK; r[3] = 0x01u;   /* ISO 14229-1 DTC format */
        (void)put16(&r[4], dtc_count(q[2] & DTC_STATUS_MASK));
        return 6u;
    case 0x02u:
    case 0x0Au: {
        uint8_t mask = (sub == 0x02u) ? ((len == 3u) ? (q[2] & DTC_STATUS_MASK) : 0u) : 0xFFu;
        if (len != ((sub == 0x02u) ? 3u : 2u)) { return neg(r, 0x19u, NRC_LENGTH); }
        r[2] = DTC_STATUS_MASK; n = 3u;
        for (uint8_t i = 0u; i < (uint8_t)DTC_COUNT; i++) {
            uint8_t st = dtc_status((dtc_id_t)i);
            if ((sub == 0x0Au) || ((st & mask) != 0u)) {
                n = (uint16_t)(n + put_dtc(&r[n], (dtc_id_t)i));
                r[n++] = st;
            }
        }
        return n; }
    case 0x04u:                                 /* snapshot record 1 */
        if (len != 6u) { return neg(r, 0x19u, NRC_LENGTH); }
        if ((q[5] != 0x01u) && (q[5] != 0xFFu)) { return neg(r, 0x19u, NRC_RANGE); }
        for (uint8_t i = 0u; i < (uint8_t)DTC_COUNT; i++) {
            uint32_t c = dtc_code((dtc_id_t)i);
            if ((q[2] == (uint8_t)(c >> 16)) && (q[3] == (uint8_t)(c >> 8)) && (q[4] == (uint8_t)c)) {
                const dtc_record_t *d = dtc_record((dtc_id_t)i);
                n = (uint16_t)(2u + put_dtc(&r[2], (dtc_id_t)i));
                r[n++] = d->status;
                if (d->occurrences == 0u) { return n; }     /* no snapshot stored */
                r[n++] = 0x01u; r[n++] = 3u;                /* record 1, 3 identifiers */
                n = (uint16_t)(n + put16(&r[n], 0xD001u)); n = (uint16_t)(n + put16(&r[n], d->vbat_mv));
                n = (uint16_t)(n + put16(&r[n], 0xD005u)); n = (uint16_t)(n + put16(&r[n], d->speed_x100));
                n = (uint16_t)(n + put16(&r[n], d->rpm));
                n = (uint16_t)(n + put16(&r[n], 0xD008u)); n = (uint16_t)(n + put32(&r[n], d->epoch));
                return n;
            }
        }
        return neg(r, 0x19u, NRC_RANGE);
    default:
        return neg(r, 0x19u, NRC_SUBFUNC);
    }
}

static uint16_t svc_security(const uint8_t *q, uint16_t len, uint8_t *r)
{
    if (s_session != SESSION_EXTENDED) { return neg(r, 0x27u, NRC_SVC_SESSION); }
    if (len < 2u) { return neg(r, 0x27u, NRC_LENGTH); }
    if (q[1] == 0x01u) {
        if (len != 2u) { return neg(r, 0x27u, NRC_LENGTH); }
        if (s_locked_out) { return neg(r, 0x27u, NRC_DELAY); }
        /* xorshift stirred with the request time */
        s_seed ^= s_now; s_seed ^= s_seed << 13; s_seed ^= s_seed >> 17; s_seed ^= s_seed << 5;
        if (s_seed == 0u) { s_seed = 1u; }
        s_seed_sent = !s_unlocked;
        r[0] = 0x67u; r[1] = 0x01u;
        (void)put32(&r[2], s_unlocked ? 0u : s_seed);
        return 6u;
    }
    if (q[1] == 0x02u) {
        if (len != 6u) { return neg(r, 0x27u, NRC_LENGTH); }
        if (!s_seed_sent) { return neg(r, 0x27u, NRC_SEQUENCE); }
        uint32_t k = ((uint32_t)q[2] << 24) | ((uint32_t)q[3] << 16) | ((uint32_t)q[4] << 8) | q[5];
        s_seed_sent = false;
        if (k != key_from_seed(s_seed)) {
            if (++s_attempts >= 3u) { s_locked_out = true; s_t_lock = s_now; return neg(r, 0x27u, NRC_ATTEMPTS); }
            return neg(r, 0x27u, NRC_KEY);
        }
        s_unlocked = true; s_attempts = 0u;
        r[0] = 0x67u; r[1] = 0x02u;
        return 2u;
    }
    return neg(r, 0x27u, NRC_SUBFUNC);
}

static uint16_t svc_write_did(const uint8_t *q, uint16_t len, uint8_t *r)
{
    if (s_session != SESSION_EXTENDED) { return neg(r, 0x2Eu, NRC_SVC_SESSION); }
    if (len < 4u) { return neg(r, 0x2Eu, NRC_LENGTH); }
    if ((q[1] != 0xF1u) || (q[2] != 0x90u)) { return neg(r, 0x2Eu, NRC_RANGE); }
    if (!s_unlocked) { return neg(r, 0x2Eu, NRC_DENIED); }
    if (len != 20u) { return neg(r, 0x2Eu, NRC_LENGTH); }
    for (uint8_t i = 3u; i < 20u; i++) {
        bool ok = ((q[i] >= '0') && (q[i] <= '9')) ||
                  ((q[i] >= 'A') && (q[i] <= 'Z') && (q[i] != 'I') && (q[i] != 'O') && (q[i] != 'Q'));
        if (!ok) { return neg(r, 0x2Eu, NRC_RANGE); }
    }
    memcpy(g_nvm.vin, &q[3], 17u);
    nvm_mark_dirty();
    r[0] = 0x6Eu; r[1] = 0xF1u; r[2] = 0x90u;
    return 3u;
}

static uint16_t dispatch(const uint8_t *q, uint16_t len, uds_src_t src, uint8_t *r)
{
    uint8_t sid = q[0];
    if (src == UDS_SRC_CLOUD) {                 /* remote channel is read-mostly */
        bool allowed = (sid == 0x14u) || (sid == 0x19u) || (sid == 0x22u) || (sid == 0x3Eu);
        if (!allowed) { return neg(r, sid, NRC_CONDITIONS); }
    }
    switch (sid) {
    case 0x10u: {
        uint8_t s;
        if (len != 2u) { return neg(r, sid, NRC_LENGTH); }
        s = q[1] & 0x7Fu;
        if ((s != SESSION_DEFAULT) && (s != SESSION_EXTENDED)) { return neg(r, sid, NRC_SUBFUNC); }
        s_session = s; s_unlocked = false; s_seed_sent = false;
        r[0] = 0x50u; r[1] = s;
        (void)put16(&r[2], 50u); (void)put16(&r[4], 500u);      /* P2 = 50 ms, P2* = 5 s */
        return 6u; }
    case 0x11u:
        if (len != 2u) { return neg(r, sid, NRC_LENGTH); }
        if ((q[1] & 0x7Fu) != 0x01u) { return neg(r, sid, NRC_SUBFUNC); }
        if (s_session != SESSION_EXTENDED) { return neg(r, sid, NRC_SVC_SESSION); }
        s_reset = true; s_t_reset = s_now;
        r[0] = 0x51u; r[1] = 0x01u;
        return 2u;
    case 0x14u:
        if (len != 4u) { return neg(r, sid, NRC_LENGTH); }
        if ((q[1] != 0xFFu) || (q[2] != 0xFFu) || (q[3] != 0xFFu)) { return neg(r, sid, NRC_RANGE); }
        dtc_clear_all();
        r[0] = 0x54u;
        return 1u;
    case 0x19u: return svc_read_dtc(q, len, r);
    case 0x22u: return svc_read_did(q, len, r);
    case 0x27u: return svc_security(q, len, r);
    case 0x2Eu: return svc_write_did(q, len, r);
    case 0x3Eu:
        if (len != 2u) { return neg(r, sid, NRC_LENGTH); }
        if ((q[1] & 0x7Fu) != 0u) { return neg(r, sid, NRC_SUBFUNC); }
        r[0] = 0x7Eu; r[1] = 0u;
        return 2u;
    default: return neg(r, sid, NRC_SERVICE);
    }
}

uint16_t uds_process(const uint8_t *req, uint16_t len, bool functional, uds_src_t src, uint8_t *resp)
{
    uint16_t n;
    if (len == 0u) { return 0u; }
    if (src == UDS_SRC_CAN) { s_t_s3 = s_now; }
    n = dispatch(req, len, src, resp);
    if (resp[0] == 0x7Fu) {
        /* functional requests stay silent for "not supported" answers */
        uint8_t c = resp[2];
        if (functional && ((c == NRC_SERVICE) || (c == NRC_SUBFUNC) || (c == NRC_RANGE) || (c == NRC_SVC_SESSION))) { return 0u; }
    } else if ((len >= 2u) && ((req[1] & 0x80u) != 0u) &&
               ((req[0] == 0x10u) || (req[0] == 0x11u) || (req[0] == 0x3Eu))) {
        return 0u;                              /* suppressPosRspMsgIndicationBit */
    } else { /* normal positive response */ }
    return n;
}

void uds_request(const uint8_t *req, uint16_t len, bool functional, uds_src_t src)
{
    static uint8_t resp[UDS_RESP_MAX];
    uint16_t n = uds_process(req, len, functional, src, resp);
    if (n > 0u) { canm_uds_reply(resp, n, s_now); }
}

/**
 * @file tcu_app.c
 * @brief Cooperative scheduler, operating modes, fault detection, cloud traffic.
 */
#include "tcu_app.h"
#include <string.h>
#include "can_manager.h"
#include "dtc.h"
#include "gnss.h"
#include "modem.h"
#include "nvm.h"
#include "ota.h"
#include "strbuf.h"
#include "tcu_config.h"
#include "tcu_port.h"
#include "telemetry.h"
#include "uds.h"
#include "vehicle_can.h"

typedef enum { P_NONE = 0, P_STATUS, P_DTC, P_RESP, P_TELEMETRY } pub_kind_t;

static tcu_mode_t s_mode;
static uint32_t s_t_diag, s_t_sample, s_t_ign_on, s_t_led, s_seq;
static pub_kind_t s_pub;
static uint32_t s_pub_seq;
static bool     s_was_online, s_need_status, s_need_dtc, s_going_down;
static uint16_t s_dtc_rev;
static char     s_msg[TCU_PAYLOAD_MAX];
static char     s_resp[TCU_PAYLOAD_MAX];
static bool     s_resp_ready;
static ota_state_t s_ota_last;
static bool     s_led;
static bool     s_low, s_high;
static bool     s_asleep;

static dtc_env_t environment(uint32_t now)
{
    dtc_env_t e;
    const vehicle_t *v = vcan_data();
    e.epoch = gnss_epoch(now);
    e.vbat_mv = (uint16_t)port_vbat_mv();
    e.speed_x100 = v->speed_x100;
    e.rpm = v->rpm;
    return e;
}

/* ------------------------------------------------------- cloud commands */

static void resp_begin(sb_t *s, const char *id)
{
    sb_init(s, s_resp, sizeof s_resp);
    sb_str(s, "{\"id\":\""); sb_str(s, id); sb_str(s, "\",");
}

static void resp_end(sb_t *s)
{
    sb_ch(s, '}');
    s_resp_ready = !s->overflow;
}

static bool safe_id(const char *id)
{
    for (; *id != '\0'; id++) {
        bool ok = ((*id >= '0') && (*id <= '9')) || ((*id >= 'a') && (*id <= 'z')) ||
                  ((*id >= 'A') && (*id <= 'Z')) || (*id == '-') || (*id == '_');
        if (!ok) { return false; }
    }
    return true;
}

static void on_command(const char *js)
{
    char id[24];
    char cmd[12];
    sb_t s;
    if (!json_str(js, "cmd", cmd, sizeof cmd) || !json_str(js, "id", id, sizeof id) || !safe_id(id)) {
        log_msg("APP", "malformed command ignored");
        return;
    }
    resp_begin(&s, id);
    if (strcmp(cmd, "uds") == 0) {
        static uint8_t rsp[UDS_RESP_MAX];
        char hex[65];
        uint8_t req[32];
        int n = json_str(js, "req", hex, sizeof hex) ? hex_decode(hex, req, sizeof req) : -1;
        if (n > 0) {
            uint16_t k = uds_process(req, (uint16_t)n, false, UDS_SRC_CLOUD, rsp);
            sb_str(&s, "\"uds\":\""); sb_hex(&s, rsp, k); sb_ch(&s, '"');
        } else { sb_str(&s, "\"err\":\"bad request\""); }
    } else if (strcmp(cmd, "ota") == 0) {
        ota_error_t e = ota_start(js);
        sb_str(&s, "\"ota\":\""); sb_str(&s, (e == OTA_E_NONE) ? "accepted\"" : "rejected\"");
        sb_str(&s, ",\"code\":"); sb_u32(&s, (uint32_t)e);
        if ((e != OTA_E_NONE) && (e != OTA_E_BUSY)) { dtc_env_t env = environment(port_millis()); dtc_event(DTC_OTA_FAILED, true, &env); }
    } else if (strcmp(cmd, "ping") == 0) {
        sb_str(&s, "\"up\":"); sb_u32(&s, port_millis() / 1000u);
    } else {
        sb_str(&s, "\"err\":\"unknown command\"");
    }
    resp_end(&s);
}

/* ------------------------------------------------------- fault detection */

static void supply_monitor(const dtc_env_t *e)
{
    int32_t mv = port_vbat_mv();
    if (mv < TCU_VBAT_LOW_MV) { s_low = true; } else if (mv > TCU_VBAT_LOW_CLR_MV) { s_low = false; } else { /* hysteresis */ }
    if (mv > TCU_VBAT_HIGH_MV) { s_high = true; } else if (mv < TCU_VBAT_HIGH_CLR_MV) { s_high = false; } else { /* hysteresis */ }
    /* cranking pulls the battery down: not a fault */
    if (vcan_data()->ignition != (uint8_t)IGN_CRANK) { dtc_report(DTC_VBAT_LOW, s_low, e); }
    dtc_report(DTC_VBAT_HIGH, s_high, e);
}

static void diagnostics(uint32_t now)
{
    dtc_env_t e = environment(now);
    bool bus_off = canm_bus_off();
    modem_fault_t mf = modem_fault();
    dtc_report(DTC_CAN_BUS_OFF, bus_off, &e);
    supply_monitor(&e);
    dtc_report(DTC_OVERTEMP, port_temp_dc() > TCU_TEMP_MAX_DC, &e);

    /* Timeouts are only judged while the bus works and the ignition is on:
     * neighbours are allowed to be silent otherwise. */
    if (!bus_off && (s_t_ign_on != 0u) && ((now - s_t_ign_on) > 1500u)) {
        dtc_report(DTC_LOST_ECM, vcan_timeout(VMSG_ENGINE, now), &e);
        dtc_report(DTC_LOST_ABS, vcan_timeout(VMSG_SPEED, now), &e);
        dtc_report(DTC_LOST_IPC, vcan_timeout(VMSG_ODO, now), &e);
        dtc_report(DTC_INVALID_ECM, vcan_e2e_failing(VMSG_ENGINE), &e);
        dtc_report(DTC_INVALID_ABS, vcan_e2e_failing(VMSG_SPEED), &e);
    }
    if (!bus_off && vcan_any_rx() && ((now - vcan_last_rx()) < 1000u)) { dtc_report(DTC_LOST_BCM, vcan_timeout(VMSG_BODY, now), &e); }

    dtc_report(DTC_GNSS_NO_DATA, gnss_no_data(now), &e);
    dtc_report(DTC_GNSS_NO_FIX, gnss_fix_overdue(now), &e);

    dtc_report(DTC_LTE_NO_RESPONSE, mf == MF_NO_RESPONSE, &e);
    dtc_report(DTC_LTE_SIM, mf == MF_SIM, &e);
    dtc_report(DTC_LTE_REGISTRATION, mf == MF_REGISTRATION, &e);
    dtc_report(DTC_CLOUD_LOST, mf == MF_CLOUD, &e);

    if (ota_state() != s_ota_last) {
        s_ota_last = ota_state();
        s_need_status = true;
        if (s_ota_last == OTA_FAILED) { dtc_event(DTC_OTA_FAILED, true, &e); }
        else if (s_ota_last == OTA_READY) { dtc_event(DTC_OTA_FAILED, false, &e); }
        else { /* in progress */ }
    }
    if (dtc_revision() != s_dtc_rev) { s_dtc_rev = dtc_revision(); s_need_dtc = true; }
}

/* ------------------------------------------------------------- messages */

static void take_sample(uint32_t now)
{
    sample_t t;
    const vehicle_t *v = vcan_data();
    const nmea_data_t *g = gnss_data();
    memset(&t, 0, sizeof t);
    t.seq = ++s_seq;
    t.epoch = gnss_epoch(now);
    if (gnss_has_fix(now)) {
        t.flags |= TS_FIX;
        t.lat_e7 = g->lat_e7; t.lon_e7 = g->lon_e7;
        t.alt_m = (int16_t)(g->alt_dm / 10); t.course_x10 = g->course_x10;
    }
    t.sats = g->satellites;
    if (vcan_valid(VMSG_SPEED, now)) { t.flags |= TS_SPEED; t.speed_x100 = v->speed_x100; if (v->brake) { t.flags |= TS_BRAKE; } }
    if (vcan_valid(VMSG_ENGINE, now)) { t.flags |= TS_ENGINE; t.rpm = v->rpm; t.coolant_c = v->coolant_c; t.throttle = v->throttle_pct; }
    if (vcan_valid(VMSG_BODY, now)) {
        t.flags |= TS_BODY; t.ignition = v->ignition; t.fuel = v->fuel_pct; t.doors = v->doors;
        if (v->locked) { t.flags |= TS_LOCKED; }
    }
    if (vcan_valid(VMSG_ODO, now)) { t.flags |= TS_ODO; t.odo_x10 = v->odo_x10; }
    t.vbat_mv = (uint16_t)port_vbat_mv();
    t.temp_dc = (int16_t)port_temp_dc();
    t.csq = modem_csq();
    t.dtcs = dtc_count(DTC_ST_TEST_FAILED);
    if (!modem_online()) { t.flags |= TS_OFFLINE; }
    store_push(&t);
}

static void build_status(void)
{
    static const char *const ota[] = { "idle", "download", "download", "verify", "ready", "failed" };
    static const char *const mode[] = { "init", "run", "degraded", "sleep" };
    sb_t s;
    sb_init(&s, s_msg, sizeof s_msg);
    sb_str(&s, "{\"state\":\""); sb_str(&s, s_going_down ? "sleep" : "online");
    sb_str(&s, "\",\"mode\":\""); sb_str(&s, mode[s_mode]);
    sb_str(&s, "\",\"sw\":\"" TCU_SW_VERSION_STR "\",\"hw\":\"" TCU_HW_VERSION_STR "\",\"sn\":\"" TCU_SERIAL_STR "\",\"imei\":\"");
    sb_str(&s, modem_imei());
    sb_str(&s, "\",\"boot\":"); sb_u32(&s, g_nvm.boot_count);
    sb_str(&s, ",\"drop\":"); sb_u32(&s, store_dropped());
    sb_str(&s, ",\"ota\":\""); sb_str(&s, ota[ota_state()]);
    sb_str(&s, "\",\"ota_err\":"); sb_u32(&s, (uint32_t)ota_error());
    sb_ch(&s, '}');
}

static void build_dtc(void)
{
    sb_t s;
    char name[9];
    bool first = true;
    sb_init(&s, s_msg, sizeof s_msg);
    sb_str(&s, "{\"dtc\":[");
    for (uint8_t i = 0u; i < (uint8_t)DTC_COUNT; i++) {
        const dtc_record_t *r = dtc_record((dtc_id_t)i);
        if ((r->status & DTC_ST_CONFIRMED) == 0u) { continue; }
        if ((s.len + 48u) >= sizeof s_msg) { break; }       /* newest state follows with the next report */
        dtc_name((dtc_id_t)i, name);
        if (!first) { sb_ch(&s, ','); }
        first = false;
        sb_str(&s, "{\"c\":\""); sb_str(&s, name); sb_str(&s, "\",\"s\":"); sb_u32(&s, r->status);
        sb_str(&s, ",\"n\":"); sb_u32(&s, r->occurrences); sb_str(&s, ",\"t\":"); sb_u32(&s, r->epoch); sb_ch(&s, '}');
    }
    sb_str(&s, "]}");
}

static void publish_task(void)
{
    pub_state_t p = modem_pub_state();
    bool online = modem_online();
    if (online && !s_was_online) { s_need_status = true; s_need_dtc = true; }
    if (!online && s_was_online) { store_mark_offline(); }
    s_was_online = online;

    if ((p == PUB_OK) || (p == PUB_FAIL)) {
        modem_pub_release();
        if (p == PUB_OK) {
            /* a sample leaves the store only after the broker acknowledged it */
            const sample_t *t = store_peek();
            if ((s_pub == P_TELEMETRY) && (t != NULL) && (t->seq == s_pub_seq)) { store_pop(); }
        } else {
            if (s_pub == P_STATUS) { s_need_status = true; }
            if (s_pub == P_DTC) { s_need_dtc = true; }
            if (s_pub == P_RESP) { s_resp_ready = true; }       /* s_resp is still the latest answer */
        }
        s_pub = P_NONE;
    }
    if (!online || (s_pub != P_NONE) || (p == PUB_BUSY)) { return; }

    if (s_need_status) {
        build_status();
        if (modem_publish("status", s_msg, true)) { s_need_status = false; s_pub = P_STATUS; }
    } else if (s_resp_ready) {
        /* released when handed over, not when acknowledged: a new command may
         * produce the next answer while this one is still in flight */
        if (modem_publish("resp", s_resp, false)) { s_resp_ready = false; s_pub = P_RESP; }
    } else if (s_need_dtc) {
        build_dtc();
        if (modem_publish("dtc", s_msg, true)) { s_need_dtc = false; s_pub = P_DTC; }
    } else {
        const sample_t *t = store_peek();
        if (t != NULL) {
            if (!telemetry_json(t, s_msg, sizeof s_msg)) { store_pop(); return; }
            s_pub_seq = t->seq;
            if (modem_publish("telemetry", s_msg, false)) { s_pub = P_TELEMETRY; }
        }
    }
}

/* ---------------------------------------------------------------- modes */

static void set_mode(tcu_mode_t m)
{
    if (m != s_mode) { s_mode = m; log_val("APP", "mode", (int32_t)m); if (m != MODE_INIT) { s_need_status = true; } }
}

static void mode_task(uint32_t now)
{
    bool ign = vcan_valid(VMSG_BODY, now) && (vcan_data()->ignition >= (uint8_t)IGN_ON);
    /* the running engine covers a missing BODY_1 */
    bool in_use = ign || (vcan_valid(VMSG_ENGINE, now) && (vcan_data()->rpm > 0u));
    static uint32_t t_last_ign;
    if (s_mode == MODE_INIT) { t_last_ign = now; s_t_ign_on = 0u; set_mode(MODE_RUN); return; }
    if (in_use) { t_last_ign = now; }
    if (ign) { if (s_t_ign_on == 0u) { s_t_ign_on = (now == 0u) ? 1u : now; } }
    /* A vanished BODY_1 is a fault, not "ignition off": wait for silence of the bus */
    else if (vcan_valid(VMSG_BODY, now) || ((now - vcan_last_rx()) > 5000u)) { s_t_ign_on = 0u; }
    else { /* keep supervising */ }

    if (s_mode == MODE_SLEEP) {
        /* stop the core only after the modem rail is really off */
        if (!s_asleep && (modem_link() == LINK_OFF)) { s_asleep = true; port_sleep(true); }
        /* Bus traffic wakes the core (port), but only a vehicle in use wakes the
         * TCU. Doors or network management must not drain the battery. */
        if (in_use) {
            port_sleep(false);
            canm_set_silent(false);
            modem_enable(true);
            s_going_down = false;
            t_last_ign = now;
            set_mode(MODE_RUN);
        }
        return;
    }
    bool ota_active = (ota_state() == OTA_OPEN) || (ota_state() == OTA_DOWNLOAD) || (ota_state() == OTA_VERIFY);
    if (!in_use && ((now - t_last_ign) >= TCU_SLEEP_DELAY_MS) && !ota_active) {
        if (!s_going_down) { s_going_down = true; s_need_status = true; return; }
        /* the farewell message gets 10 s, then the modem is switched off anyway */
        bool said = modem_online() && !s_need_status && (s_pub == P_NONE);
        if (said || ((now - t_last_ign) >= (TCU_SLEEP_DELAY_MS + 10000u))) {
            (void)nvm_flush();
            modem_enable(false);
            canm_set_silent(true);
            set_mode(MODE_SLEEP);
            s_asleep = false;
        }
        return;
    }
    s_going_down = false;
    set_mode((dtc_count(DTC_ST_TEST_FAILED) > 0u) ? MODE_DEGRADED : MODE_RUN);
}

static void leds(uint32_t now)
{
    uint32_t period = (s_mode == MODE_RUN) ? 500u : 150u;
    if (s_mode == MODE_SLEEP) { port_led(PORT_LED_STATUS, false); port_led(PORT_LED_LINK, false); port_led(PORT_LED_FAULT, false); return; }
    if ((now - s_t_led) >= period) { s_t_led = now; s_led = !s_led; port_led(PORT_LED_STATUS, s_led); }
    port_led(PORT_LED_LINK, modem_online());
    port_led(PORT_LED_FAULT, dtc_count(DTC_ST_TEST_FAILED) > 0u);
}

/* ----------------------------------------------------------------- main */

void tcu_init(void)
{
    uint32_t now = port_millis();
    nvm_result_t nv = nvm_init();
    dtc_env_t e;
    memset(&e, 0, sizeof e);
    s_mode = MODE_INIT; s_t_diag = now; s_t_sample = now; s_t_ign_on = 0u; s_t_led = now; s_seq = 0u;
    s_pub = P_NONE; s_was_online = false; s_need_status = true; s_need_dtc = false; s_going_down = false;
    s_resp_ready = false; s_low = false; s_high = false; s_led = false; s_asleep = false;
    log_msg("APP", "TCU firmware " TCU_SW_VERSION_STR);
    dtc_init();
    s_dtc_rev = dtc_revision();
    vcan_init(now);
    gnss_init(now);
    store_init();
    modem_init(on_command, ota_http_data, now);
    uds_init(now);
    canm_init(now);
    ota_init(now);
    s_ota_last = OTA_IDLE;
    if (nv == NVM_CORRUPT) { dtc_event(DTC_NVM_CORRUPT, true, &e); } else { dtc_event(DTC_NVM_CORRUPT, false, &e); }
    dtc_event(DTC_WATCHDOG, port_reset_reason() == PORT_RST_WATCHDOG, &e);
    g_nvm.boot_count++;
    nvm_mark_dirty();
    modem_enable(true);
}

void tcu_task(void)
{
    uint32_t now = port_millis();
    canm_task(now);
    uds_task(now);
    if (s_mode != MODE_SLEEP) { gnss_task(now); }
    modem_task(now);
    if ((now - s_t_diag) >= TCU_DIAG_PERIOD_MS) {
        s_t_diag = now;
        if (s_mode != MODE_SLEEP) { diagnostics(now); }
        mode_task(now);
        canm_set_status((uint8_t)modem_link(), gnss_has_fix(now) ? 1u : 0u,
                        dtc_count(DTC_ST_TEST_FAILED), (uint8_t)s_mode);
    }
    if (s_mode != MODE_SLEEP) {
        uint32_t period = (s_t_ign_on != 0u) ? TCU_TELEMETRY_ON_MS : TCU_TELEMETRY_OFF_MS;
        const vehicle_t *v = vcan_data();
        bool parked = (v->ignition == (uint8_t)IGN_OFF) && vcan_valid(VMSG_BODY, now) && (v->speed_x100 == 0u);
        if ((now - s_t_sample) >= period) { s_t_sample = now; take_sample(now); }
        ota_task(now, parked, modem_online());
        publish_task();
    }
    leds(now);
    nvm_task(now);
    port_wdg_kick();
}

tcu_mode_t tcu_mode(void) { return s_mode; }
uint16_t tcu_backlog(void) { return store_count(); }

/** @file console.c */
#include "console.h"
#include <string.h>
#include "dtc.h"
#include "gnss.h"
#include "modem.h"
#include "strbuf.h"
#include "tcu_app.h"
#include "tcu_port.h"
#include "uds.h"
#include "vehicle_can.h"

const uint16_t TCU_CAN_IDS[6] = { CAN_ID_DIAG_REQ, CAN_ID_DIAG_FUNC, CAN_ID_ENGINE_1, CAN_ID_SPEED_1, CAN_ID_BODY_1, CAN_ID_ODO_1 };

static void print_status(void)
{
    static const char *const link[] = { "OFF", "BOOT", "NO_SIM", "SEARCHING", "REGISTERED", "CONNECTING", "ONLINE", "BACKOFF" };
    static const char *const mode[] = { "INIT", "RUN", "DEGRADED", "SLEEP" };
    char b[160];
    sb_t s;
    uint32_t now = port_millis();
    const vehicle_t *v = vcan_data();
    const nmea_data_t *g = gnss_data();
    sb_init(&s, b, sizeof b);
    sb_str(&s, "[TCU] "); sb_str(&s, mode[tcu_mode()]); sb_str(&s, " | link "); sb_str(&s, link[modem_link()]);
    sb_str(&s, " csq "); sb_u32(&s, modem_csq());
    sb_str(&s, " | "); sb_fix(&s, (int32_t)v->speed_x100, 2u); sb_str(&s, " km/h "); sb_u32(&s, v->rpm); sb_str(&s, " rpm | ");
    if (gnss_has_fix(now)) { sb_fix(&s, g->lat_e7, 7u); sb_ch(&s, ' '); sb_fix(&s, g->lon_e7, 7u); } else { sb_str(&s, "no fix"); }
    sb_str(&s, " | "); sb_fix(&s, port_vbat_mv() / 100, 1u); sb_str(&s, " V | DTC "); sb_u32(&s, dtc_count(DTC_ST_TEST_FAILED));
    sb_str(&s, " | queue "); sb_u32(&s, tcu_backlog());
    port_log(b);
}

static void print_dtcs(void)
{
    char b[48];
    char n[9];
    bool any = false;
    for (uint8_t i = 0u; i < (uint8_t)DTC_COUNT; i++) {
        const dtc_record_t *r = dtc_record((dtc_id_t)i);
        sb_t s;
        if ((r->status & DTC_ST_CONFIRMED) == 0u) { continue; }
        any = true;
        dtc_name((dtc_id_t)i, n);
        sb_init(&s, b, sizeof b);
        sb_str(&s, "  "); sb_str(&s, n); sb_str(&s, ((r->status & DTC_ST_TEST_FAILED) != 0u) ? "  active" : "  stored");
        sb_str(&s, "  count "); sb_u32(&s, r->occurrences);
        port_log(b);
    }
    if (!any) { port_log("  no trouble codes"); }
}

static void run_uds(const char *hex)
{
    static uint8_t rsp[UDS_RESP_MAX];
    static char b[2u * UDS_RESP_MAX + 8u];
    uint8_t q[32];
    int n = hex_decode(hex, q, sizeof q);
    sb_t s;
    if (n <= 0) { port_log("  usage: uds 22F190"); return; }
    sb_init(&s, b, sizeof b);
    sb_str(&s, "  -> "); sb_hex(&s, rsp, uds_process(q, (uint16_t)n, false, UDS_SRC_CAN, rsp));
    port_log(b);
}

void tcu_console(const char *l)
{
    if (strcmp(l, "status") == 0) { print_status(); }
    else if (strcmp(l, "dtc") == 0) { print_dtcs(); }
    else if (strcmp(l, "clear") == 0) { dtc_clear_all(); port_log("  cleared"); }
    else if (strncmp(l, "uds ", 4u) == 0) { run_uds(&l[4]); }
    else { port_log("  status | dtc | clear | uds <hex>   e.g. uds 22F190 (VIN), uds 19020F (DTCs)"); }
}

/** @file dtc.c */
#include "dtc.h"
#include <string.h>
#include "nvm.h"

/* fail/pass: number of consecutive 100 ms tests until the state changes */
static const struct { uint32_t code; uint8_t fail; uint8_t pass; } T[DTC_COUNT] = {
    [DTC_CAN_BUS_OFF]      = { 0xC07388u, 2u,  20u },
    [DTC_LOST_ECM]         = { 0xC10087u, 5u,  10u },
    [DTC_LOST_ABS]         = { 0xC12187u, 5u,  10u },
    [DTC_LOST_BCM]         = { 0xC14087u, 5u,  10u },
    [DTC_LOST_IPC]         = { 0xC15587u, 5u,  10u },
    [DTC_INVALID_ECM]      = { 0xC40181u, 3u,  10u },
    [DTC_INVALID_ABS]      = { 0xC41581u, 3u,  10u },
    [DTC_VBAT_LOW]         = { 0x056216u, 20u, 20u },
    [DTC_VBAT_HIGH]        = { 0x056317u, 5u,  20u },
    [DTC_GNSS_NO_DATA]     = { 0x9A0187u, 20u, 10u },
    [DTC_GNSS_NO_FIX]      = { 0x9A0213u, 20u, 10u },
    [DTC_LTE_NO_RESPONSE]  = { 0x9A1087u, 1u,  1u  },
    [DTC_LTE_SIM]          = { 0x9A1131u, 10u, 1u  },
    [DTC_LTE_REGISTRATION] = { 0xDA1287u, 1u,  1u  },
    [DTC_CLOUD_LOST]       = { 0xDA1387u, 1u,  1u  },
    [DTC_OTA_FAILED]       = { 0x9A2051u, 1u,  1u  },
    [DTC_NVM_CORRUPT]      = { 0x9A2146u, 1u,  1u  },
    [DTC_OVERTEMP]         = { 0x9A224Bu, 20u, 50u },
    [DTC_WATCHDOG]         = { 0x9A2347u, 1u,  1u  },
};

static uint8_t  s_cnt_fail[DTC_COUNT];
static uint8_t  s_cnt_pass[DTC_COUNT];
static uint16_t s_rev;

void dtc_init(void)
{
    memset(s_cnt_fail, 0, sizeof s_cnt_fail);
    memset(s_cnt_pass, 0, sizeof s_cnt_pass);
    s_rev = 0u;
    for (uint8_t i = 0u; i < (uint8_t)DTC_COUNT; i++) {
        dtc_record_t *r = &g_nvm.dtc[i];
        /* new operation cycle: keep the memory bits, restart the cycle bits */
        if ((r->status & DTC_ST_FAILED_THIS_CYC) == 0u) { r->status &= (uint8_t)~DTC_ST_PENDING; }
        r->status &= (uint8_t)(DTC_ST_PENDING | DTC_ST_CONFIRMED | DTC_ST_FAILED_SINCE_CLR | DTC_ST_NOT_COMPL_CLR);
        r->status |= DTC_ST_NOT_COMPL_CYC;
        if ((r->status & DTC_ST_FAILED_SINCE_CLR) == 0u) { r->status |= DTC_ST_NOT_COMPL_CLR; }
    }
}

static void set_state(dtc_id_t id, bool failed, const dtc_env_t *env)
{
    dtc_record_t *r = &g_nvm.dtc[id];
    uint8_t old = r->status;
    uint8_t st = (uint8_t)(old & (uint8_t)~(DTC_ST_NOT_COMPL_CYC | DTC_ST_NOT_COMPL_CLR));
    if (failed) {
        if ((old & DTC_ST_TEST_FAILED) == 0u) {
            if (r->occurrences < 255u) { r->occurrences++; }
            r->epoch = env->epoch; r->vbat_mv = env->vbat_mv;
            r->speed_x100 = env->speed_x100; r->rpm = env->rpm;
        }
        st |= (uint8_t)(DTC_ST_TEST_FAILED | DTC_ST_FAILED_THIS_CYC | DTC_ST_PENDING |
                        DTC_ST_CONFIRMED | DTC_ST_FAILED_SINCE_CLR);
    } else {
        st &= (uint8_t)~DTC_ST_TEST_FAILED;
    }
    if (st != old) {
        r->status = st;
        if (((st ^ old) & (DTC_ST_TEST_FAILED | DTC_ST_CONFIRMED)) != 0u) { s_rev++; nvm_mark_dirty(); }
    }
}

void dtc_report(dtc_id_t id, bool failed, const dtc_env_t *env)
{
    if (failed) {
        s_cnt_pass[id] = 0u;
        if (s_cnt_fail[id] < T[id].fail) { s_cnt_fail[id]++; }
        if (s_cnt_fail[id] >= T[id].fail) { set_state(id, true, env); }
    } else {
        s_cnt_fail[id] = 0u;
        if (s_cnt_pass[id] < T[id].pass) { s_cnt_pass[id]++; }
        if (s_cnt_pass[id] >= T[id].pass) { set_state(id, false, env); }
    }
}

void dtc_event(dtc_id_t id, bool failed, const dtc_env_t *env) { set_state(id, failed, env); }

void dtc_clear_all(void)
{
    memset(g_nvm.dtc, 0, sizeof g_nvm.dtc);
    for (uint8_t i = 0u; i < (uint8_t)DTC_COUNT; i++) {
        g_nvm.dtc[i].status = (uint8_t)(DTC_ST_NOT_COMPL_CLR | DTC_ST_NOT_COMPL_CYC);
        s_cnt_fail[i] = 0u; s_cnt_pass[i] = 0u;
    }
    s_rev++;
    nvm_mark_dirty();
}

uint8_t dtc_status(dtc_id_t id) { return g_nvm.dtc[id].status; }
const dtc_record_t *dtc_record(dtc_id_t id) { return &g_nvm.dtc[id]; }
uint32_t dtc_code(dtc_id_t id) { return T[id].code; }
uint16_t dtc_revision(void) { return s_rev; }

void dtc_name(dtc_id_t id, char out[9])
{
    static const char sys[4] = { 'P', 'C', 'B', 'U' };
    static const char hex[] = "0123456789ABCDEF";
    uint32_t c = T[id].code;
    out[0] = sys[(c >> 22) & 3u];
    out[1] = hex[(c >> 20) & 3u];
    out[2] = hex[(c >> 16) & 15u];
    out[3] = hex[(c >> 12) & 15u];
    out[4] = hex[(c >> 8) & 15u];
    out[5] = '-';
    out[6] = hex[(c >> 4) & 15u];
    out[7] = hex[c & 15u];
    out[8] = '\0';
}

uint8_t dtc_count(uint8_t mask)
{
    uint8_t n = 0u;
    for (uint8_t i = 0u; i < (uint8_t)DTC_COUNT; i++) { if ((g_nvm.dtc[i].status & mask) != 0u) { n++; } }
    return n;
}

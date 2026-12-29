/** @file modem.c */
#include "modem.h"
#include <string.h>
#include "at_client.h"
#include "nvm.h"
#include "strbuf.h"
#include "tcu_config.h"
#include "tcu_port.h"

/* SIM7600 timing, from the hardware design guide */
#define T_RAIL_MS       200u        /* VBAT stable before PWRKEY */
#define T_PWRKEY_MS     600u        /* >= 500 ms */
#define T_BOOT_MS       30000u      /* AT port answers after about 12 s */
#define T_RAIL_OFF_MS   2000u
#define T_REG_MS        90000u
#define T_SIM_MS        15000u
#define T_POLL_MS       10000u
#define BACKOFF_MIN_S   2u
#define BACKOFF_MAX_S   64u
#define FAILS_PER_CYCLE 5u          /* then the modem is power-cycled */
#define AT_FAIL_LIMIT   2u

typedef enum {
    ST_OFF = 0, ST_RAIL, ST_PWRKEY, ST_SYNC, ST_ECHO, ST_IMEI, ST_SIM, ST_APN, ST_REG,
    ST_MQ_START, ST_MQ_ACCQ, ST_MQ_WTOPIC, ST_MQ_WMSG, ST_MQ_CONNECT, ST_MQ_SUB, ST_ONLINE,
    ST_MQ_DISC, ST_MQ_REL, ST_MQ_STOP, ST_BACKOFF, ST_RAIL_OFF
} st_t;
typedef enum { OP_NONE = 0, OP_TOPIC, OP_PAYLOAD, OP_PUB, OP_CSQ, OP_CEREG,
               OP_H_INIT, OP_H_URL, OP_H_GET, OP_H_READ, OP_H_TERM } op_t;

static modem_cmd_fn  s_on_cmd;
static modem_data_fn s_on_http;
static st_t     s_st;
static op_t     s_op;
static bool     s_on, s_issued;
static uint32_t s_now, s_t_state, s_t_retry, s_t_poll, s_backoff_ms;
static uint8_t  s_fails, s_at_fails, s_csq;
static bool     s_poll_reg;
static modem_fault_t s_fault;
static bool     s_conn_lost;
static char     s_cmd[150];
static char     s_topic[48];
static char     s_imei[16];
static char     s_pay[TCU_PAYLOAD_MAX];
static uint16_t s_pay_len;
static bool     s_retain;
static pub_state_t s_pub;
static http_state_t s_http;
static op_t     s_http_next;
static bool     s_http_term, s_http_open;
static char     s_url[128];
static uint32_t s_http_size, s_http_off;
static uint16_t s_http_len, s_http_got;
static char     s_rx[TCU_PAYLOAD_MAX / 2u + 200u];
static uint16_t s_rx_len;
static bool     s_rx_ovf, s_rx_ready;

/* ---------------------------------------------------------------- helpers */

static void go(st_t st) { s_st = st; s_t_state = s_now; s_t_retry = s_now; s_issued = false; }

static void topic(sb_t *s, const char *leaf)
{
    sb_str(s, "tcu/"); sb_str(s, g_nvm.vin); sb_ch(s, '/'); sb_str(s, leaf);
}

static void drop_ops(void)
{
    s_op = OP_NONE;
    if (s_pub == PUB_BUSY) { s_pub = PUB_FAIL; }
    if (s_http == HTTP_BUSY) { s_http = HTTP_FAIL; }
    s_http_next = OP_NONE; s_http_term = false; s_http_open = false;
}

static void power_cycle(void)
{
    log_msg("LTE", "power cycle");
    at_abort();
    drop_ops();
    port_modem_pwrkey(false);
    port_modem_power(false);
    s_at_fails = 0u;
    go(ST_RAIL_OFF);
}

/** Records a failure, then backs off, or power-cycles after repeated failures. */
static void fail(modem_fault_t f, bool session_open)
{
    drop_ops();
    s_fault = f;
    if (s_fails < 255u) { s_fails++; }
    log_val("LTE", "fault", (int32_t)f);
    if ((f == MF_NO_RESPONSE) || ((s_fails % FAILS_PER_CYCLE) == 0u)) { power_cycle(); }
    else if (session_open) { go(ST_MQ_DISC); }
    else { go(ST_BACKOFF); }
}

static void urc(const char *l)
{
    if ((strncmp(l, "+CMQTTCONNLOST", 14) == 0) || (strncmp(l, "+CMQTTNONET", 11) == 0)) { s_conn_lost = true; }
    else if (strncmp(l, "+CMQTTRXSTART", 13) == 0) { s_rx_len = 0u; s_rx_ovf = false; }
    else if (strncmp(l, "+CMQTTRXEND", 11) == 0) {
        s_rx[s_rx_len] = '\0';
        s_rx_ready = !s_rx_ovf && (s_rx_len > 0u);
    } else { /* other URCs are informational */ }
}

static void raw(at_raw_t kind, const uint8_t *d, uint16_t len, bool last)
{
    (void)last;
    if (kind == AT_RAW_HTTP) {
        s_http_got = (uint16_t)(s_http_got + len);
        s_on_http(d, len);
    } else if (kind == AT_RAW_PAYLOAD) {
        if (((uint32_t)s_rx_len + len) >= sizeof s_rx) { s_rx_ovf = true; return; }
        memcpy(&s_rx[s_rx_len], d, len);
        s_rx_len = (uint16_t)(s_rx_len + len);
    } else { /* only one topic is subscribed */ }
}

static bool cmd(const char *c, const char *info, const char *u, uint32_t tmo)
{
    return at_start(c, info, u, NULL, 0u, tmo, s_now);
}

/** "AT+X=0,<len><tail>" followed by raw data after the prompt. */
static bool cmd_data(const char *head, const char *tail, const char *u, const char *data, uint16_t len, uint32_t tmo)
{
    sb_t s;
    sb_init(&s, s_cmd, sizeof s_cmd);
    sb_str(&s, head); sb_u32(&s, len); sb_str(&s, tail);
    return at_start(s_cmd, NULL, u, (const uint8_t *)data, len, tmo, s_now);
}

static bool text_is(const char *t) { return strcmp(at_text(), t) == 0; }

/** +CEREG: <n>,<stat>  stat 1 = home, 5 = roaming */
static bool registered(void)
{
    const char *p = strchr(at_text(), ',');
    return (p != NULL) && ((p[1] == '1') || (p[1] == '5'));
}

/* ------------------------------------------------------ connection states */

static void issue_state(void)
{
    sb_t s;
    sb_init(&s, s_cmd, sizeof s_cmd);
    switch (s_st) {
    case ST_SYNC: (void)cmd("AT", NULL, NULL, 500u); break;
    case ST_ECHO: (void)cmd("ATE0", NULL, NULL, 1000u); break;
    case ST_IMEI: (void)cmd("AT+CGSN", NULL, NULL, 2000u); break;
    case ST_SIM:  (void)cmd("AT+CPIN?", "+CPIN", NULL, 5000u); break;
    case ST_APN:
        sb_str(&s, "AT+CGDCONT=1,\"IP\",\"" TCU_APN "\"");
        (void)cmd(s_cmd, NULL, NULL, 5000u); break;
    case ST_REG:  (void)cmd("AT+CEREG?", "+CEREG", NULL, 2000u); break;
    case ST_MQ_START: (void)cmd("AT+CMQTTSTART", NULL, "+CMQTTSTART", 15000u); break;
    case ST_MQ_ACCQ:
        sb_str(&s, "AT+CMQTTACCQ=0,\"tcu-"); sb_str(&s, g_nvm.vin);
        sb_str(&s, (strncmp(TCU_MQTT_URI, "ssl", 3) == 0) ? "\",1" : "\",0");
        (void)cmd(s_cmd, NULL, NULL, 5000u); break;
    case ST_MQ_WTOPIC:
        sb_init(&s, s_topic, sizeof s_topic); topic(&s, "status");
        (void)cmd_data("AT+CMQTTWILLTOPIC=0,", "", NULL, s_topic, (uint16_t)s.len, 5000u); break;
    case ST_MQ_WMSG:
        (void)cmd_data("AT+CMQTTWILLMSG=0,", ",1", NULL, "{\"state\":\"offline\"}", 19u, 5000u); break;
    case ST_MQ_CONNECT:
        sb_str(&s, "AT+CMQTTCONNECT=0,\"" TCU_MQTT_URI "\","); sb_u32(&s, TCU_MQTT_KEEPALIVE_S); sb_str(&s, ",1");
        if (sizeof(TCU_MQTT_USER) > 1u) { sb_str(&s, ",\"" TCU_MQTT_USER "\",\"" TCU_MQTT_PASS "\""); }
        (void)cmd(s_cmd, NULL, "+CMQTTCONNECT", 30000u); break;
    case ST_MQ_SUB:
        sb_init(&s, s_topic, sizeof s_topic); topic(&s, "cmd");
        (void)cmd_data("AT+CMQTTSUB=0,", ",1", "+CMQTTSUB", s_topic, (uint16_t)s.len, 15000u); break;
    case ST_MQ_DISC: (void)cmd("AT+CMQTTDISC=0,10", NULL, NULL, 12000u); break;
    case ST_MQ_REL:  (void)cmd("AT+CMQTTREL=0", NULL, NULL, 3000u); break;
    case ST_MQ_STOP: (void)cmd("AT+CMQTTSTOP", NULL, NULL, 12000u); break;
    default: break;
    }
}

static void on_state_result(at_result_t r)
{
    bool ok = (r == AT_OK);
    /* a silent modem is a different fault than a refusing one */
    if ((r == AT_TIMEOUT) && (s_st != ST_SYNC) && (s_st != ST_MQ_CONNECT) && (s_st != ST_MQ_SUB)) {
        if (++s_at_fails >= AT_FAIL_LIMIT) { fail(MF_NO_RESPONSE, false); } else { s_issued = false; }
        return;
    }
    if (ok) { s_at_fails = 0u; }
    switch (s_st) {
    case ST_SYNC:
        if (ok) { go(ST_ECHO); }
        else if ((s_now - s_t_state) > T_BOOT_MS) { fail(MF_NO_RESPONSE, false); }
        else { s_issued = false; }
        break;
    case ST_ECHO: go(ST_IMEI); break;
    case ST_IMEI: go(ST_SIM); break;
    case ST_SIM:
        if (ok && text_is("READY")) { go(ST_APN); }
        else {
            s_fault = MF_SIM;
            if ((s_now - s_t_state) > T_SIM_MS) { fail(MF_SIM, false); } else { s_t_retry = s_now + 1000u; s_issued = false; }
        }
        break;
    case ST_APN: go(ST_REG); break;
    case ST_REG:
        if (ok && registered()) { log_msg("LTE", "registered"); go(ST_MQ_START); }
        else if ((s_now - s_t_state) > T_REG_MS) { fail(MF_REGISTRATION, false); }
        else { s_t_retry = s_now + 1000u; s_issued = false; }
        break;
    case ST_MQ_START:
        /* ERROR here means the service is still running from an earlier session */
        if (ok && text_is("0")) { go(ST_MQ_ACCQ); } else { fail(MF_CLOUD, true); }
        break;
    case ST_MQ_ACCQ:   if (ok) { go(ST_MQ_WTOPIC); } else { fail(MF_CLOUD, true); } break;
    case ST_MQ_WTOPIC: if (ok) { go(ST_MQ_WMSG); } else { fail(MF_CLOUD, true); } break;
    case ST_MQ_WMSG:   if (ok) { go(ST_MQ_CONNECT); } else { fail(MF_CLOUD, true); } break;
    case ST_MQ_CONNECT:
        if (ok && text_is("0,0")) { go(ST_MQ_SUB); } else { fail(MF_CLOUD, true); }
        break;
    case ST_MQ_SUB:
        if (ok && text_is("0,0")) {
            s_fails = 0u; s_fault = MF_NONE; s_conn_lost = false; s_t_poll = s_now - T_POLL_MS;
            log_msg("LTE", "online");
            go(ST_ONLINE);
        } else { fail(MF_CLOUD, true); }
        break;
    case ST_MQ_DISC: go(ST_MQ_REL); break;      /* result irrelevant: best effort */
    case ST_MQ_REL:  go(ST_MQ_STOP); break;
    case ST_MQ_STOP: go(ST_BACKOFF); break;
    default: break;
    }
}

/* ------------------------------------------------------- online operations */

static void start_op(op_t op)
{
    sb_t s;
    bool ok = false;
    sb_init(&s, s_cmd, sizeof s_cmd);
    switch (op) {
    case OP_TOPIC:   ok = cmd_data("AT+CMQTTTOPIC=0,", "", NULL, s_topic, (uint16_t)strlen(s_topic), 5000u); break;
    case OP_PAYLOAD: ok = cmd_data("AT+CMQTTPAYLOAD=0,", "", NULL, s_pay, s_pay_len, 5000u); break;
    case OP_PUB:     ok = cmd(s_retain ? "AT+CMQTTPUB=0,1,60,1" : "AT+CMQTTPUB=0,1,60", NULL, "+CMQTTPUB", 62000u); break;
    case OP_CSQ:     ok = cmd("AT+CSQ", "+CSQ", NULL, 2000u); break;
    case OP_CEREG:   ok = cmd("AT+CEREG?", "+CEREG", NULL, 2000u); break;
    case OP_H_INIT:  ok = cmd("AT+HTTPINIT", NULL, NULL, 10000u); break;
    case OP_H_URL:   sb_str(&s, "AT+HTTPPARA=\"URL\",\""); sb_str(&s, s_url); sb_ch(&s, '"');
                     ok = !s.overflow && cmd(s_cmd, NULL, NULL, 5000u); break;
    case OP_H_GET:   ok = cmd("AT+HTTPACTION=0", NULL, "+HTTPACTION", 120000u); break;
    case OP_H_READ:  sb_str(&s, "AT+HTTPREAD="); sb_u32(&s, s_http_off); sb_ch(&s, ','); sb_u32(&s, s_http_len);
                     s_http_got = 0u;
                     ok = cmd(s_cmd, NULL, "+HTTPREAD: 0", 10000u); break;
    case OP_H_TERM:  ok = cmd("AT+HTTPTERM", NULL, NULL, 5000u); break;
    default: break;
    }
    s_op = ok ? op : OP_NONE;
    if (!ok && (op >= OP_H_INIT)) { s_http = HTTP_FAIL; }
}

/** "+HTTPACTION: 0,200,12345" */
static bool http_result(void)
{
    const char *p = strchr(at_text(), ',');
    uint32_t code;
    if (p == NULL) { return false; }
    p++;
    if (!parse_u32(&p, &code) || (code != 200u) || (*p != ',')) { return false; }
    p++;
    return parse_u32(&p, &s_http_size);
}

static void on_op_result(at_result_t r)
{
    op_t op = s_op;
    bool ok = (r == AT_OK);
    const char *p = at_text();
    uint32_t v;
    s_op = OP_NONE;
    if (r == AT_TIMEOUT) {
        if (++s_at_fails >= AT_FAIL_LIMIT) { fail(MF_NO_RESPONSE, false); return; }
    } else { s_at_fails = 0u; }
    switch (op) {
    case OP_TOPIC:   if (ok) { start_op(OP_PAYLOAD); } else { s_pub = PUB_FAIL; } break;
    case OP_PAYLOAD: if (ok) { start_op(OP_PUB); } else { s_pub = PUB_FAIL; } break;
    case OP_PUB:
        if (ok && text_is("0,0")) { s_pub = PUB_OK; } else { s_pub = PUB_FAIL; s_conn_lost = true; }
        break;
    case OP_CSQ:     if (ok && parse_u32(&p, &v)) { s_csq = (uint8_t)((v <= 31u) ? v : 99u); } break;
    case OP_CEREG:   if (ok && !registered()) { fail(MF_REGISTRATION, true); } break;
    case OP_H_INIT:  if (ok) { s_http_open = true; start_op(OP_H_URL); } else { s_http = HTTP_FAIL; } break;
    case OP_H_URL:   if (ok) { start_op(OP_H_GET); } else { s_http = HTTP_FAIL; } break;
    case OP_H_GET:   s_http = (ok && http_result()) ? HTTP_OK : HTTP_FAIL; break;
    case OP_H_READ:  s_http = (ok && (s_http_got == s_http_len)) ? HTTP_OK : HTTP_FAIL; break;
    case OP_H_TERM:  s_http_open = false; break;
    default: break;
    }
}

static void online_task(void)
{
    if (s_conn_lost) { s_conn_lost = false; fail(MF_CLOUD, true); return; }
    if (s_pub == PUB_BUSY) { start_op(OP_TOPIC); }
    else if (s_http_next != OP_NONE) { op_t n = s_http_next; s_http_next = OP_NONE; start_op(n); }
    else if (s_http_term) { s_http_term = false; if (s_http_open) { start_op(OP_H_TERM); } }
    else if ((s_now - s_t_poll) >= T_POLL_MS) {
        s_t_poll = s_now;
        s_poll_reg = !s_poll_reg;
        start_op(s_poll_reg ? OP_CSQ : OP_CEREG);
    } else { /* idle */ }
}

/* ------------------------------------------------------------- public API */

static void on_urc_line(const char *l)
{
    /* the IMEI line of AT+CGSN has no prefix: 15 digits */
    if ((s_st == ST_IMEI) && (strlen(l) == 15u) && (l[0] >= '0') && (l[0] <= '9')) { memcpy(s_imei, l, 16u); }
    else { urc(l); }
}

void modem_init(modem_cmd_fn on_command, modem_data_fn on_http_data, uint32_t now)
{
    s_on_cmd = on_command; s_on_http = on_http_data; s_now = now;
    s_on = false; s_fails = 0u; s_at_fails = 0u; s_csq = 99u; s_fault = MF_NONE; s_conn_lost = false;
    s_pub = PUB_IDLE; s_http = HTTP_IDLE; s_rx_ready = false; s_rx_len = 0u; s_rx_ovf = false; s_poll_reg = false;
    s_t_poll = now; s_backoff_ms = 0u; s_http_size = 0u;
    memset(s_imei, 0, sizeof s_imei);
    at_init(on_urc_line, raw);
    drop_ops();
    port_modem_power(false);
    port_modem_pwrkey(false);
    /* After a warm reset the modem is still running an old session. Its bulk
     * capacitors need time to discharge, so keep the rail off for a while. */
    go(ST_RAIL_OFF);
}

void modem_enable(bool on) { s_on = on; }

void modem_task(uint32_t now)
{
    at_result_t r;
    s_now = now;
    at_task(now);

    if (s_rx_ready) { s_rx_ready = false; s_on_cmd(s_rx); s_rx_len = 0u; }

    if (!s_on && (s_st != ST_OFF) && (s_st != ST_RAIL_OFF)) { power_cycle(); return; }

    /* the session died while a publish waits for its result: do not wait 62 s */
    if ((s_st == ST_ONLINE) && s_conn_lost && (s_op == OP_PUB)) { at_abort(); }

    r = at_result();
    if (r == AT_BUSY) { return; }
    if (r != AT_IDLE) {
        at_release();
        if (s_st == ST_ONLINE) { on_op_result(r); } else { on_state_result(r); }
        return;
    }

    switch (s_st) {
    case ST_OFF:
        if (s_on) { port_modem_power(true); go(ST_RAIL); }
        break;
    case ST_RAIL:
        if ((now - s_t_state) >= T_RAIL_MS) { port_modem_pwrkey(true); go(ST_PWRKEY); }
        break;
    case ST_PWRKEY:
        if ((now - s_t_state) >= T_PWRKEY_MS) { port_modem_pwrkey(false); go(ST_SYNC); }
        break;
    case ST_RAIL_OFF:
        if ((now - s_t_state) >= T_RAIL_OFF_MS) { go(ST_OFF); }
        break;
    case ST_BACKOFF: {
        uint8_t sh = (uint8_t)((s_fails > 6u) ? 6u : s_fails);
        uint32_t sec = (uint32_t)BACKOFF_MIN_S << ((sh > 0u) ? (sh - 1u) : 0u);
        s_backoff_ms = 1000u * ((sec > BACKOFF_MAX_S) ? BACKOFF_MAX_S : sec);
        if ((now - s_t_state) >= s_backoff_ms) { s_conn_lost = false; go(ST_SIM); }
        break; }
    case ST_ONLINE:
        online_task();
        break;
    default:
        if (!s_issued && ((int32_t)(now - s_t_retry) >= 0)) { s_issued = true; issue_state(); }
        break;
    }
}

link_state_t modem_link(void)
{
    if ((s_st == ST_OFF) || (s_st == ST_RAIL_OFF)) { return LINK_OFF; }
    if (s_st <= ST_IMEI) { return LINK_BOOT; }
    if (s_st == ST_SIM) { return (s_fault == MF_SIM) ? LINK_NO_SIM : LINK_BOOT; }
    if (s_st <= ST_REG) { return LINK_SEARCHING; }
    if (s_st == ST_MQ_START) { return LINK_REGISTERED; }
    if (s_st <= ST_MQ_SUB) { return LINK_CONNECTING; }
    return (s_st == ST_ONLINE) ? LINK_ONLINE : LINK_BACKOFF;
}

bool modem_online(void) { return s_st == ST_ONLINE; }
modem_fault_t modem_fault(void) { return s_fault; }
uint8_t modem_csq(void) { return s_csq; }
const char *modem_imei(void) { return s_imei; }

bool modem_publish(const char *leaf, const char *payload, bool retain)
{
    sb_t s;
    size_t n = strlen(payload);
    if (!modem_online() || (s_pub != PUB_IDLE) || (n == 0u) || (n >= sizeof s_pay)) { return false; }
    sb_init(&s, s_topic, sizeof s_topic); topic(&s, leaf);
    if (s.overflow) { return false; }
    memcpy(s_pay, payload, n + 1u);
    s_pay_len = (uint16_t)n; s_retain = retain;
    s_pub = PUB_BUSY;
    return true;
}
pub_state_t modem_pub_state(void) { return s_pub; }
void modem_pub_release(void) { if (s_pub != PUB_BUSY) { s_pub = PUB_IDLE; } }

bool modem_http_open(const char *url)
{
    size_t n = strlen(url);
    if (!modem_online() || (s_http == HTTP_BUSY) || (n >= sizeof s_url) || (strchr(url, '"') != NULL)) { return false; }
    memcpy(s_url, url, n + 1u);
    s_http = HTTP_BUSY; s_http_next = OP_H_INIT;
    return true;
}
uint32_t modem_http_size(void) { return s_http_size; }
bool modem_http_read(uint32_t offset, uint16_t len)
{
    if (!modem_online() || (s_http == HTTP_BUSY) || !s_http_open) { return false; }
    s_http_off = offset; s_http_len = len;
    s_http = HTTP_BUSY; s_http_next = OP_H_READ;
    return true;
}
void modem_http_close(void) { s_http_term = true; }
http_state_t modem_http_state(void) { return s_http; }
void modem_http_release(void) { if (s_http != HTTP_BUSY) { s_http = HTTP_IDLE; } }

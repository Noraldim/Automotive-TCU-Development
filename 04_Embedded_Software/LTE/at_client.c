/** @file at_client.c */
#include "at_client.h"
#include <string.h>
#include "strbuf.h"
#include "tcu_port.h"

static at_urc_fn      s_urc_cb;
static at_raw_fn      s_raw_cb;
static at_result_t    s_res;
static const char    *s_info, *s_urc;
static const uint8_t *s_data;
static uint16_t       s_data_len;
static bool           s_wait_prompt, s_got_ok, s_got_urc;
static uint32_t       s_t0, s_timeout;
static char           s_line[128];
static uint8_t        s_len;
static char           s_text[64];
static uint16_t       s_raw_left;
static at_raw_t       s_raw_kind;
/* data not yet accepted by the UART driver */
static const uint8_t *s_tx;
static uint16_t       s_tx_left;
static char           s_cmd[160];

void at_init(at_urc_fn urc, at_raw_fn raw)
{
    s_urc_cb = urc; s_raw_cb = raw;
    s_len = 0u; s_raw_left = 0u;
    at_abort();
}

void at_abort(void)
{
    s_res = AT_IDLE; s_info = NULL; s_urc = NULL; s_data = NULL;
    s_wait_prompt = false; s_tx_left = 0u; s_text[0] = '\0';
}

at_result_t at_result(void) { return s_res; }
const char *at_text(void) { return s_text; }
void at_release(void) { if (s_res != AT_BUSY) { s_res = AT_IDLE; } }

static void tx_pump(void)
{
    if (s_tx_left > 0u) {
        size_t n = port_uart_write(PORT_UART_LTE, s_tx, s_tx_left);
        s_tx += n;
        s_tx_left = (uint16_t)(s_tx_left - n);
    }
}

bool at_start(const char *cmd, const char *info, const char *urc,
              const uint8_t *data, uint16_t len, uint32_t timeout_ms, uint32_t now)
{
    sb_t s;
    if (s_res == AT_BUSY) { return false; }
    sb_init(&s, s_cmd, sizeof s_cmd);
    sb_str(&s, cmd); sb_ch(&s, '\r');
    if (s.overflow) { return false; }
    s_info = info; s_urc = urc; s_data = data; s_data_len = len;
    s_wait_prompt = (data != NULL);
    s_got_ok = false; s_got_urc = (urc == NULL);
    s_text[0] = '\0';
    s_t0 = now; s_timeout = timeout_ms;
    s_res = AT_BUSY;
    s_tx = (const uint8_t *)s_cmd; s_tx_left = (uint16_t)s.len;
    tx_pump();
    return true;
}

static bool starts(const char *line, const char *prefix)
{
    return (prefix != NULL) && (strncmp(line, prefix, strlen(prefix)) == 0);
}

static void capture(const char *line, const char *prefix)
{
    sb_t s;
    const char *p = line + strlen(prefix);
    while ((*p == ' ') || (*p == ':')) { p++; }
    sb_init(&s, s_text, sizeof s_text);
    sb_str(&s, p);
}

/** Lines that announce a block of raw bytes. */
static bool raw_header(const char *line)
{
    uint32_t n;
    const char *p;
    if (starts(line, "+CMQTTRXTOPIC: ")) { s_raw_kind = AT_RAW_TOPIC; p = strchr(line, ','); }
    else if (starts(line, "+CMQTTRXPAYLOAD: ")) { s_raw_kind = AT_RAW_PAYLOAD; p = strchr(line, ','); }
    else if (starts(line, "+HTTPREAD: DATA,")) { s_raw_kind = AT_RAW_HTTP; p = strchr(line, ','); }
    else if (starts(line, "+HTTPREAD: ")) { s_raw_kind = AT_RAW_HTTP; p = line + 10; }
    else { return false; }
    if (p == NULL) { return false; }
    p++;
    if (!parse_u32(&p, &n) || (n == 0u) || (n > 4096u)) { return false; }
    s_raw_left = (uint16_t)n;
    return true;
}

static void finish(at_result_t r) { s_res = r; s_wait_prompt = false; }

static void on_line(void)
{
    const char *l = s_line;
    if (raw_header(l)) { return; }
    if (s_res == AT_BUSY) {
        if (strcmp(l, "OK") == 0) {
            s_got_ok = true;
            if (s_got_urc) { finish(AT_OK); }
            return;
        }
        if ((strcmp(l, "ERROR") == 0) || starts(l, "+CME ERROR") || starts(l, "+CMS ERROR")) {
            if (starts(l, "+CM")) { capture(l, "+CME ERROR"); }
            finish(AT_ERROR);
            return;
        }
        if (starts(l, s_urc)) {
            capture(l, s_urc);
            s_got_urc = true;
            if (s_got_ok) { finish(AT_OK); }
            return;
        }
        if (starts(l, s_info)) { capture(l, s_info); return; }
        /* echo of our own command while ATE1 is still active */
        if (strncmp(l, "AT", 2) == 0) { return; }
    }
    s_urc_cb(l);
}

static void rx_byte(char c)
{
    if (c == '\n') {
        if (s_len > 0u) { s_line[s_len] = '\0'; s_len = 0u; on_line(); }
    } else if (c == '\r') {
        /* ignored, lines end with \n */
    } else if ((c == '>') && (s_len == 0u) && s_wait_prompt) {
        s_wait_prompt = false;
        s_tx = s_data; s_tx_left = s_data_len;
        tx_pump();
    } else if ((c == ' ') && (s_len == 0u)) {
        /* blank after the prompt */
    } else if (s_len < (sizeof s_line - 1u)) {
        s_line[s_len++] = c;
    } else {
        /* over-long line: keep the head, drop the tail */
    }
}

void at_task(uint32_t now)
{
    uint8_t buf[64];
    size_t n;
    tx_pump();
    for (uint8_t rounds = 0u; rounds < 8u; rounds++) {
        n = port_uart_read(PORT_UART_LTE, buf, sizeof buf);
        if (n == 0u) { break; }
        for (size_t i = 0u; i < n; ) {
            if (s_raw_left > 0u) {
                uint16_t k = (uint16_t)(n - i);
                if (k > s_raw_left) { k = s_raw_left; }
                s_raw_left = (uint16_t)(s_raw_left - k);
                s_raw_cb(s_raw_kind, &buf[i], k, s_raw_left == 0u);
                i += k;
            } else {
                rx_byte((char)buf[i]);
                i++;
            }
        }
    }
    if ((s_res == AT_BUSY) && ((now - s_t0) > s_timeout)) {
        s_raw_left = 0u;                /* never stay stuck inside a raw block */
        s_len = 0u;
        s_tx_left = 0u;
        finish(AT_TIMEOUT);
    }
}

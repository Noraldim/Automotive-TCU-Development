/** @file ota.c */
#include "ota.h"
#include "tcu_config.h"
#if TCU_ENABLE_OTA
#include <string.h>
#include "boot_core.h"
#include "modem.h"
#include "nvm.h"
#include "sha256.h"
#include "strbuf.h"
#include "tcu_port.h"

#define RETRY_MAX   5u
#define RETRY_MS    5000u

static ota_state_t s_st;
static ota_error_t s_err;
static uint32_t s_ver, s_size, s_pos, s_t_retry, s_t_boot;
static uint8_t  s_sha[SHA256_LEN];
static uint8_t  s_chunk[TCU_OTA_CHUNK];
static uint16_t s_chunk_len;
static uint8_t  s_retry;
static bool     s_waiting, s_opened, s_trial;
static char     s_url[128];

void ota_init(uint32_t now)
{
    boot_meta_t m;
    s_st = OTA_IDLE; s_err = OTA_E_NONE; s_pos = 0u; s_size = 0u; s_waiting = false; s_opened = false;
    s_retry = 0u; s_t_boot = now; s_trial = false;
    if (boot_meta_load(&m)) {
        s_trial = (m.state == (uint32_t)BM_TRIAL);
        if (m.state == (uint32_t)BM_ROLLED_BACK) { s_st = OTA_FAILED; s_err = OTA_E_ROLLED_BACK; }
    }
}

static void fail(ota_error_t e)
{
    if (s_opened) { modem_http_close(); s_opened = false; }
    s_st = OTA_FAILED; s_err = e; s_waiting = false;
    log_val("OTA", "failed", (int32_t)e);
}

ota_error_t ota_start(const char *js)
{
    char sha[65];
    char sig[65];
    char msg[96];
    uint8_t want[SHA256_LEN];
    uint8_t mac[SHA256_LEN];
    uint32_t ver, size;
    sb_t s;
    if ((s_st == OTA_OPEN) || (s_st == OTA_DOWNLOAD) || (s_st == OTA_VERIFY) || (s_st == OTA_READY) || s_trial) { return OTA_E_BUSY; }
    if (!json_u32(js, "ver", &ver) || !json_u32(js, "size", &size) || !json_str(js, "sha", sha, sizeof sha) ||
        !json_str(js, "sig", sig, sizeof sig) || !json_str(js, "url", s_url, sizeof s_url)) { return OTA_E_MANIFEST; }
    if ((hex_decode(sha, s_sha, sizeof s_sha) != 32) || (hex_decode(sig, want, sizeof want) != 32)) { return OTA_E_MANIFEST; }
    sb_init(&s, msg, sizeof msg);
    sb_u32(&s, ver); sb_ch(&s, '|'); sb_u32(&s, size); sb_ch(&s, '|'); sb_str(&s, sha);
    hmac_sha256((const uint8_t *)TCU_OTA_KEY, sizeof(TCU_OTA_KEY) - 1u, (const uint8_t *)msg, s.len, mac);
    if (!secure_equal(mac, want, SHA256_LEN)) { return OTA_E_SIGNATURE; }
    if (ver <= TCU_SW_VERSION_NUM) { return OTA_E_VERSION; }        /* no downgrade */
    if ((size == 0u) || (size > APP_MAX_SIZE)) { return OTA_E_SIZE; }
    s_ver = ver; s_size = size; s_pos = 0u; s_retry = 0u; s_waiting = false; s_opened = false;
    s_err = OTA_E_NONE; s_st = OTA_OPEN;
    log_val("OTA", "start, bytes", (int32_t)size);
    return OTA_E_NONE;
}

void ota_http_data(const uint8_t *d, uint16_t len)
{
    if (((uint32_t)s_chunk_len + len) <= sizeof s_chunk) { memcpy(&s_chunk[s_chunk_len], d, len); }
    s_chunk_len = (uint16_t)(s_chunk_len + len);
}

static void retry(uint32_t now)
{
    s_waiting = false;
    if (++s_retry > RETRY_MAX) { fail(OTA_E_DOWNLOAD); return; }
    if (s_opened) { modem_http_close(); s_opened = false; }
    s_t_retry = now;
    s_st = OTA_OPEN;            /* reopen, then continue at s_pos */
}

static void do_open(uint32_t now, bool online)
{
    if (!s_waiting) {
        if (online && ((s_retry == 0u) || ((now - s_t_retry) >= RETRY_MS)) && modem_http_open(s_url)) { s_waiting = true; }
        return;
    }
    http_state_t h = modem_http_state();
    if (h == HTTP_BUSY) { return; }
    modem_http_release();
    s_opened = true;
    if (h != HTTP_OK) { retry(now); return; }
    s_waiting = false;
    if (modem_http_size() != s_size) { fail(OTA_E_SIZE); return; }
    s_st = OTA_DOWNLOAD;
}

static void do_download(uint32_t now)
{
    uint16_t want = (uint16_t)(((s_size - s_pos) < TCU_OTA_CHUNK) ? (s_size - s_pos) : TCU_OTA_CHUNK);
    if (!s_waiting) {
        s_chunk_len = 0u;
        if (modem_http_read(s_pos, want)) { s_waiting = true; } else { retry(now); }
        return;
    }
    http_state_t h = modem_http_state();
    if (h == HTTP_BUSY) { return; }
    modem_http_release();
    s_waiting = false;
    if ((h != HTTP_OK) || (s_chunk_len != want)) { retry(now); return; }
    if (((s_pos % PORT_XFLASH_SECTOR) == 0u) && !port_xflash_erase(XF_STAGING + s_pos)) { fail(OTA_E_FLASH); return; }
    if (!port_xflash_write(XF_STAGING + s_pos, s_chunk, want)) { fail(OTA_E_FLASH); return; }
    s_pos += want;
    s_retry = 0u;
    if (s_pos >= s_size) { modem_http_close(); s_opened = false; s_st = OTA_VERIFY; }
}

static void do_verify(void)
{
    /* read back from flash, so programming errors are detected as well */
    sha256_t c;
    uint8_t out[SHA256_LEN];
    boot_meta_t m;
    sha256_init(&c);
    for (uint32_t o = 0u; o < s_size; o += TCU_OTA_CHUNK) {
        uint16_t n = (uint16_t)(((s_size - o) < TCU_OTA_CHUNK) ? (s_size - o) : TCU_OTA_CHUNK);
        if (!port_xflash_read(XF_STAGING + o, s_chunk, n)) { fail(OTA_E_FLASH); return; }
        sha256_update(&c, s_chunk, n);
        port_wdg_kick();
    }
    sha256_final(&c, out);
    if (!secure_equal(out, s_sha, SHA256_LEN)) { fail(OTA_E_HASH); return; }
    (void)boot_meta_load(&m);
    m.state = BM_STAGED; m.version = s_ver; m.size = s_size; m.trials = 0u; m.backup_valid = 0u;
    memcpy(m.sha, s_sha, sizeof m.sha);
    if (!boot_meta_save(&m)) { fail(OTA_E_FLASH); return; }
    s_st = OTA_READY;
    log_msg("OTA", "staged, waiting for safe state");
}

void ota_task(uint32_t now, bool safe, bool online)
{
    if (s_trial) {
        if (online && boot_confirm()) { s_trial = false; log_msg("OTA", "image confirmed"); }
        else if ((now - s_t_boot) > TCU_OTA_CONFIRM_MS) { (void)nvm_flush(); port_reset(); }   /* next trial or rollback */
        else { /* keep waiting */ }
    }
    switch (s_st) {
    case OTA_OPEN:     do_open(now, online); break;
    case OTA_DOWNLOAD: do_download(now); break;
    case OTA_VERIFY:   do_verify(); break;
    case OTA_READY:
        if (safe) { s_st = OTA_IDLE; (void)nvm_flush(); port_reset(); }
        break;
    default: break;
    }
}

ota_state_t ota_state(void) { return s_st; }
ota_error_t ota_error(void) { return s_err; }
uint8_t ota_progress(void) { return (uint8_t)((s_size == 0u) ? 0u : ((s_pos * 100u) / s_size)); }
bool ota_on_trial(void) { return s_trial; }

#else   /* target without external flash */
void ota_init(uint32_t now) { (void)now; }
ota_error_t ota_start(const char *m) { (void)m; return OTA_E_FLASH; }
void ota_http_data(const uint8_t *d, uint16_t len) { (void)d; (void)len; }
void ota_task(uint32_t now, bool safe, bool online) { (void)now; (void)safe; (void)online; }
ota_state_t ota_state(void) { return OTA_IDLE; }
ota_error_t ota_error(void) { return OTA_E_NONE; }
uint8_t ota_progress(void) { return 0u; }
bool ota_on_trial(void) { return false; }
#endif

/** @file boot_core.c */
#include "boot_core.h"
#include <string.h>
#include "crc.h"
#include "sha256.h"
#include "tcu_port.h"

#define META_MAGIC 0x424D5431u
#define CHUNK      256u

static bool read_meta(uint32_t addr, boot_meta_t *m)
{
    return port_xflash_read(addr, (uint8_t *)m, sizeof *m) && (m->magic == META_MAGIC) &&
           (m->crc == crc32_ieee(m, offsetof(boot_meta_t, crc)));
}

bool boot_meta_load(boot_meta_t *m)
{
    boot_meta_t b;
    bool a_ok = read_meta(XF_META_A, m);
    bool b_ok = read_meta(XF_META_B, &b);
    if (b_ok && (!a_ok || ((int32_t)(b.seq - m->seq) > 0))) { *m = b; return true; }
    if (!a_ok) { memset(m, 0, sizeof *m); }
    return a_ok;
}

bool boot_meta_save(boot_meta_t *m)
{
    uint32_t addr;
    boot_meta_t chk;
    m->magic = META_MAGIC;
    m->seq++;
    m->crc = crc32_ieee(m, offsetof(boot_meta_t, crc));
    addr = ((m->seq & 1u) != 0u) ? XF_META_B : XF_META_A;   /* never touches the newest copy */
    return port_xflash_erase(addr) && port_xflash_write(addr, (const uint8_t *)m, sizeof *m) &&
           read_meta(addr, &chk) && (chk.seq == m->seq);
}

static bool xflash_sha(uint32_t addr, uint32_t size, uint8_t out[SHA256_LEN])
{
    uint8_t buf[CHUNK];
    sha256_t c;
    sha256_init(&c);
    for (uint32_t o = 0u; o < size; o += CHUNK) {
        uint32_t n = ((size - o) < CHUNK) ? (size - o) : CHUNK;
        if (!port_xflash_read(addr + o, buf, n)) { return false; }
        sha256_update(&c, buf, n);
        port_wdg_kick();
    }
    sha256_final(&c, out);
    return true;
}

static void app_sha(uint32_t size, uint8_t out[SHA256_LEN])
{
    uint8_t buf[CHUNK];
    sha256_t c;
    sha256_init(&c);
    for (uint32_t o = 0u; o < size; o += CHUNK) {
        uint32_t n = ((size - o) < CHUNK) ? (size - o) : CHUNK;
        boot_app_read(o, buf, n);
        sha256_update(&c, buf, n);
        port_wdg_kick();
    }
    sha256_final(&c, out);
}

static bool backup_app(boot_meta_t *m)
{
    uint8_t buf[CHUNK];
    uint8_t sha[SHA256_LEN];
    for (uint32_t o = 0u; o < APP_MAX_SIZE; o += CHUNK) {
        if (((o % PORT_XFLASH_SECTOR) == 0u) && !port_xflash_erase(XF_BACKUP + o)) { return false; }
        boot_app_read(o, buf, CHUNK);
        if (!port_xflash_write(XF_BACKUP + o, buf, CHUNK)) { return false; }
        port_wdg_kick();
    }
    app_sha(APP_MAX_SIZE, m->backup_sha);
    if (!xflash_sha(XF_BACKUP, APP_MAX_SIZE, sha) || !secure_equal(sha, m->backup_sha, SHA256_LEN)) { return false; }
    m->backup_valid = 1u;
    return true;
}

/** Copies an image from external to internal flash and verifies the result. */
static bool install(uint32_t src, uint32_t size, const uint8_t want[SHA256_LEN])
{
    uint8_t buf[CHUNK];
    uint8_t sha[SHA256_LEN];
    if (!xflash_sha(src, size, sha) || !secure_equal(sha, want, SHA256_LEN)) { return false; }
    if (!boot_app_erase()) { return false; }
    for (uint32_t o = 0u; o < size; o += CHUNK) {
        uint32_t n = ((size - o) < CHUNK) ? (size - o) : CHUNK;
        memset(buf, 0xFF, sizeof buf);
        if (!port_xflash_read(src + o, buf, n)) { return false; }
        if (!boot_app_write(o, buf, CHUNK)) { return false; }
        port_wdg_kick();
    }
    app_sha(size, sha);
    return secure_equal(sha, want, SHA256_LEN);
}

bool boot_run(void)
{
    boot_meta_t m;
    if (!boot_meta_load(&m)) { return true; }           /* no update ever: start the app */

    if (m.state == (uint32_t)BM_STAGED) {
        uint8_t sha[SHA256_LEN];
        if ((m.size == 0u) || (m.size > APP_MAX_SIZE) || !xflash_sha(XF_STAGING, m.size, sha) ||
            !secure_equal(sha, m.sha, SHA256_LEN)) {
            m.state = BM_EMPTY;                         /* damaged: internal image untouched */
            (void)boot_meta_save(&m);
            return true;
        }
        if (!backup_app(&m)) { return true; }           /* retried at the next start */
        m.state = BM_BACKED_UP;
        if (!boot_meta_save(&m)) { return true; }
    }
    if (m.state == (uint32_t)BM_BACKED_UP) {
        if (install(XF_STAGING, m.size, m.sha)) {
            m.state = BM_TRIAL; m.trials = 0u;
        } else {
            m.state = BM_ROLLBACK;
        }
        if (!boot_meta_save(&m)) { return false; }
    }
    if (m.state == (uint32_t)BM_TRIAL) {
        if (m.trials >= BOOT_TRIALS_MAX) { m.state = BM_ROLLBACK; }
        else { m.trials++; }
        if (!boot_meta_save(&m)) { return false; }
    }
    if (m.state == (uint32_t)BM_ROLLBACK) {
        if ((m.backup_valid == 0u) || !install(XF_BACKUP, APP_MAX_SIZE, m.backup_sha)) { return false; }
        m.state = BM_ROLLED_BACK;
        (void)boot_meta_save(&m);
    }
    return true;
}

bool boot_confirm(void)
{
    boot_meta_t m;
    if (!boot_meta_load(&m) || (m.state != (uint32_t)BM_TRIAL)) { return false; }
    m.state = BM_CONFIRMED;
    return boot_meta_save(&m);
}

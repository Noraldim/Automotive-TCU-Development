/** @file nvm.c */
#include "nvm.h"
#include <string.h>
#include "crc.h"
#include "tcu_config.h"
#include "tcu_port.h"

#define NVM_MAGIC 0x54435531u   /* "TCU1" */

typedef struct {
    uint32_t   magic;
    uint32_t   seq;
    nvm_data_t data;
    uint32_t   crc;             /* over everything above */
} nvm_slot_t;

typedef char nvm_size_check[(sizeof(nvm_slot_t) <= PORT_NVM_SLOT_SIZE) ? 1 : -1];

nvm_data_t g_nvm;
static nvm_slot_t s_slot;
static uint32_t   s_seq;
static uint8_t    s_next;
static bool       s_dirty;
static uint32_t   s_last_flush;

static uint32_t slot_crc(void) { return crc32_ieee(&s_slot, offsetof(nvm_slot_t, crc)); }

nvm_result_t nvm_init(void)
{
    bool found = false;
    bool garbage = false;
    s_seq = 0u; s_next = 0u; s_dirty = false; s_last_flush = 0u;
    memset(&g_nvm, 0, sizeof g_nvm);
    for (uint8_t i = 0u; i < 2u; i++) {
        if (!port_nvm_read(i, &s_slot, sizeof s_slot)) { garbage = true; continue; }
        if (s_slot.magic == 0xFFFFFFFFu) { continue; }
        if ((s_slot.magic != NVM_MAGIC) || (s_slot.crc != slot_crc())) { garbage = true; continue; }
        if (!found || ((int32_t)(s_slot.seq - s_seq) > 0)) {
            found = true;
            s_seq = s_slot.seq;
            s_next = (uint8_t)(1u - i);
            g_nvm = s_slot.data;
        }
    }
    if (!found) { memcpy(g_nvm.vin, TCU_DEFAULT_VIN, sizeof TCU_DEFAULT_VIN); }
    g_nvm.vin[17] = '\0';
    if (garbage) { return NVM_CORRUPT; }
    return found ? NVM_OK : NVM_BLANK;
}

void nvm_mark_dirty(void) { s_dirty = true; }

bool nvm_flush(void)
{
    if (!s_dirty) { return true; }
    memset(&s_slot, 0, sizeof s_slot);
    s_slot.magic = NVM_MAGIC;
    s_slot.seq = s_seq + 1u;
    s_slot.data = g_nvm;
    s_slot.crc = slot_crc();
    if (!port_nvm_write(s_next, &s_slot, sizeof s_slot)) { return false; }
    s_seq++;
    s_next = (uint8_t)(1u - s_next);
    s_dirty = false;
    return true;
}

void nvm_task(uint32_t now)
{
    if (s_dirty && ((now - s_last_flush) >= TCU_NVM_FLUSH_MS)) {
        s_last_flush = now;
        (void)nvm_flush();
    }
}

/**
 * @file nvm.h
 * @brief Power-fail-safe configuration storage: two slots written alternately,
 *        each with sequence number and CRC-32. The newest valid slot wins.
 */
#ifndef NVM_H
#define NVM_H
#include <stdbool.h>
#include <stdint.h>
#include "dtc.h"
#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    char         vin[18];
    uint16_t     boot_count;
    uint32_t     last_epoch;
    dtc_record_t dtc[DTC_COUNT];
} nvm_data_t;

extern nvm_data_t g_nvm;

typedef enum { NVM_OK = 0, NVM_BLANK, NVM_CORRUPT } nvm_result_t;

nvm_result_t nvm_init(void);            /* loads g_nvm or applies defaults */
void nvm_mark_dirty(void);
void nvm_task(uint32_t now);            /* rate-limited flush */
bool nvm_flush(void);                   /* write now if dirty */
#ifdef __cplusplus
}
#endif
#endif

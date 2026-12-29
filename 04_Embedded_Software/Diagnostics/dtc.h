/**
 * @file dtc.h
 * @brief Diagnostic trouble codes with debouncing and ISO 14229 status bits.
 */
#ifndef DTC_H
#define DTC_H
#include <stdbool.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    DTC_CAN_BUS_OFF = 0,    /* U0073-88 */
    DTC_LOST_ECM,           /* U0100-87 */
    DTC_LOST_ABS,           /* U0121-87 */
    DTC_LOST_BCM,           /* U0140-87 */
    DTC_LOST_IPC,           /* U0155-87 */
    DTC_INVALID_ECM,        /* U0401-81 */
    DTC_INVALID_ABS,        /* U0415-81 */
    DTC_VBAT_LOW,           /* P0562-16 */
    DTC_VBAT_HIGH,          /* P0563-17 */
    DTC_GNSS_NO_DATA,       /* B1A01-87 */
    DTC_GNSS_NO_FIX,        /* B1A02-13 */
    DTC_LTE_NO_RESPONSE,    /* B1A10-87 */
    DTC_LTE_SIM,            /* B1A11-31 */
    DTC_LTE_REGISTRATION,   /* U1A12-87 */
    DTC_CLOUD_LOST,         /* U1A13-87 */
    DTC_OTA_FAILED,         /* B1A20-51 */
    DTC_NVM_CORRUPT,        /* B1A21-46 */
    DTC_OVERTEMP,           /* B1A22-4B */
    DTC_WATCHDOG,           /* B1A23-47 */
    DTC_COUNT
} dtc_id_t;

#define DTC_ST_TEST_FAILED      0x01u
#define DTC_ST_FAILED_THIS_CYC  0x02u
#define DTC_ST_PENDING          0x04u
#define DTC_ST_CONFIRMED        0x08u
#define DTC_ST_NOT_COMPL_CLR    0x10u
#define DTC_ST_FAILED_SINCE_CLR 0x20u
#define DTC_ST_NOT_COMPL_CYC    0x40u
#define DTC_STATUS_MASK         0x7Fu

typedef struct {
    uint8_t  status;
    uint8_t  occurrences;
    uint16_t vbat_mv;       /* freeze frame taken when the fault matured */
    uint32_t epoch;
    uint16_t speed_x100;
    uint16_t rpm;
} dtc_record_t;

typedef struct { uint32_t epoch; uint16_t vbat_mv; uint16_t speed_x100; uint16_t rpm; } dtc_env_t;

void dtc_init(void);
/** Call with every completed test, at TCU_DIAG_PERIOD_MS. */
void dtc_report(dtc_id_t id, bool failed, const dtc_env_t *env);
/** For events that need no debouncing. */
void dtc_event(dtc_id_t id, bool failed, const dtc_env_t *env);
void dtc_clear_all(void);
uint8_t dtc_status(dtc_id_t id);
const dtc_record_t *dtc_record(dtc_id_t id);
uint32_t dtc_code(dtc_id_t id);             /* 3 bytes, as sent by service 0x19 */
void dtc_name(dtc_id_t id, char out[9]);    /* "U0100-87" */
uint8_t dtc_count(uint8_t mask);
/** Changes whenever a status visible to the cloud changes. */
uint16_t dtc_revision(void);
#ifdef __cplusplus
}
#endif
#endif

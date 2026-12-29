/** @file gnss.h  GNSS supervision and time base. */
#ifndef GNSS_H
#define GNSS_H
#include <stdbool.h>
#include <stdint.h>
#include "nmea.h"
#ifdef __cplusplus
extern "C" {
#endif
void gnss_init(uint32_t now);
void gnss_task(uint32_t now);
bool gnss_has_fix(uint32_t now);
bool gnss_no_data(uint32_t now);            /* receiver silent */
bool gnss_fix_overdue(uint32_t now);        /* data but no fix for a long time */
const nmea_data_t *gnss_data(void);
/** UTC from the last sentence, extrapolated with the local clock. 0 if never set. */
uint32_t gnss_epoch(uint32_t now);
#ifdef __cplusplus
}
#endif
#endif

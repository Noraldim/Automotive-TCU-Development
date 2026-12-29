/** @file telemetry.h  Compact samples, offline ring buffer and JSON encoding. */
#ifndef TELEMETRY_H
#define TELEMETRY_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

#define TS_FIX      0x01u
#define TS_ENGINE   0x02u
#define TS_SPEED    0x04u
#define TS_BODY     0x08u
#define TS_ODO      0x10u
#define TS_LOCKED   0x20u
#define TS_BRAKE    0x40u
#define TS_OFFLINE  0x80u   /* recorded while the cloud was unreachable */

typedef struct {
    uint32_t seq, epoch;
    int32_t  lat_e7, lon_e7;
    uint32_t odo_x10;
    int16_t  alt_m, temp_dc, coolant_c;
    uint16_t speed_x100, rpm, vbat_mv, course_x10;
    uint8_t  sats, throttle, fuel, ignition, doors, csq, flags, dtcs;
} sample_t;

void store_init(void);
void store_push(const sample_t *s);         /* overwrites the oldest when full */
const sample_t *store_peek(void);           /* oldest, or NULL */
void store_pop(void);
uint16_t store_count(void);
uint32_t store_dropped(void);
void store_mark_offline(void);              /* flags everything still stored */
/** Returns false if the buffer is too small. */
bool telemetry_json(const sample_t *s, char *buf, size_t cap);
#ifdef __cplusplus
}
#endif
#endif

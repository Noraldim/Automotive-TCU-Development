/** @file nmea.h  Streaming NMEA 0183 parser (GGA and RMC, any talker), integer only. */
#ifndef NMEA_H
#define NMEA_H
#include <stdbool.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

typedef enum { NMEA_NONE = 0, NMEA_GGA, NMEA_RMC, NMEA_OTHER, NMEA_BAD } nmea_event_t;

typedef struct {
    /* from RMC */
    bool     rmc_valid;
    uint32_t epoch;             /* UTC seconds since 1970, 0 if unknown */
    int32_t  lat_e7, lon_e7;    /* degrees * 1e7 */
    uint16_t speed_x100;        /* km/h * 100 */
    uint16_t course_x10;        /* degrees * 10 */
    /* from GGA */
    uint8_t  quality;           /* 0 = no fix */
    uint8_t  satellites;
    uint16_t hdop_x100;
    int32_t  alt_dm;            /* altitude, 0.1 m */
} nmea_data_t;

typedef struct { char line[96]; uint8_t len; bool active; nmea_data_t d; } nmea_t;

void nmea_init(nmea_t *n);
nmea_event_t nmea_feed(nmea_t *n, char c);
/** Civil date to Unix time (UTC). */
uint32_t nmea_epoch(uint16_t year, uint8_t mon, uint8_t day, uint8_t h, uint8_t m, uint8_t s);
#ifdef __cplusplus
}
#endif
#endif

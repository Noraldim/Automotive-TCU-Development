/** @file nmea.c */
#include "nmea.h"
#include <string.h>

#define MAX_FIELDS 20u

void nmea_init(nmea_t *n) { memset(n, 0, sizeof *n); }

uint32_t nmea_epoch(uint16_t year, uint8_t mon, uint8_t day, uint8_t h, uint8_t m, uint8_t s)
{
    /* days-from-civil, valid for the Gregorian calendar */
    uint32_t y = (uint32_t)year - ((mon <= 2u) ? 1u : 0u);
    uint32_t era = y / 400u;
    uint32_t yoe = y - (era * 400u);
    uint32_t mp = ((uint32_t)mon + 9u) % 12u;
    uint32_t doy = (((153u * mp) + 2u) / 5u) + (uint32_t)day - 1u;
    uint32_t doe = (yoe * 365u) + (yoe / 4u) - (yoe / 100u) + doy;
    uint32_t days = (era * 146097u) + doe - 719468u;
    return (days * 86400u) + ((uint32_t)h * 3600u) + ((uint32_t)m * 60u) + s;
}

/** Decimal text to integer scaled by 10^dec; extra digits are truncated. */
static bool dec_scaled(const char *s, uint8_t dec, int32_t *out)
{
    int64_t v = 0;
    bool neg = false;
    bool any = false;
    int8_t frac = -1;
    if (*s == '-') { neg = true; s++; }
    for (; *s != '\0'; s++) {
        if (*s == '.') { if (frac >= 0) { return false; } frac = 0; continue; }
        if ((*s < '0') || (*s > '9')) { return false; }
        any = true;
        if (frac >= (int8_t)dec) { continue; }
        v = (v * 10) + (*s - '0');
        if (v > INT32_MAX) { return false; }
        if (frac >= 0) { frac++; }
    }
    for (int8_t i = (frac < 0) ? 0 : frac; i < (int8_t)dec; i++) { v *= 10; }
    if (!any || (v > INT32_MAX)) { return false; }
    *out = (int32_t)(neg ? -v : v);
    return true;
}

/** "ddmm.mmmmm" + hemisphere to degrees * 1e7. */
static bool coordinate(const char *s, const char *hemi, int32_t max_deg, int32_t *out)
{
    int32_t v;                          /* ddmm.mmmmm * 1e5: 18000.00000 -> 1.8e9, fits */
    if (!dec_scaled(s, 5u, &v) || (v < 0)) { return false; }
    int32_t deg = v / 10000000;
    int32_t min_e5 = v % 10000000;
    if (min_e5 >= 6000000) { return false; }
    int64_t e7 = ((int64_t)deg * 10000000) + (((int64_t)min_e5 * 100) + 30) / 60;
    if (e7 > ((int64_t)max_deg * 10000000)) { return false; }
    if ((hemi[0] == 'S') || (hemi[0] == 'W')) { e7 = -e7; }
    else if ((hemi[0] != 'N') && (hemi[0] != 'E')) { return false; }
    else { /* positive */ }
    *out = (int32_t)e7;
    return true;
}

static bool two(const char *s, uint8_t *out)
{
    if ((s[0] < '0') || (s[0] > '9') || (s[1] < '0') || (s[1] > '9')) { return false; }
    *out = (uint8_t)(((s[0] - '0') * 10) + (s[1] - '0'));
    return true;
}

static uint32_t parse_time(const char *t, const char *d)
{
    uint8_t h, m, s, day, mon, yy;
    if ((strlen(t) < 6u) || (strlen(d) != 6u)) { return 0u; }
    if (!two(t, &h) || !two(&t[2], &m) || !two(&t[4], &s)) { return 0u; }
    if (!two(d, &day) || !two(&d[2], &mon) || !two(&d[4], &yy)) { return 0u; }
    if ((h > 23u) || (m > 59u) || (s > 60u) || (day < 1u) || (day > 31u) || (mon < 1u) || (mon > 12u)) { return 0u; }
    return nmea_epoch((uint16_t)(2000u + yy), mon, day, h, m, s);
}

static nmea_event_t parse_gga(nmea_data_t *o, char *const *f, uint8_t n)
{
    int32_t v;
    if (n < 10u) { return NMEA_BAD; }
    o->quality = (dec_scaled(f[6], 0u, &v) && (v <= 9)) ? (uint8_t)v : 0u;
    o->satellites = (dec_scaled(f[7], 0u, &v) && (v <= 99)) ? (uint8_t)v : 0u;
    o->hdop_x100 = (dec_scaled(f[8], 2u, &v) && (v >= 0) && (v <= 9999)) ? (uint16_t)v : 9999u;
    if (dec_scaled(f[9], 1u, &v)) { o->alt_dm = v; }
    return NMEA_GGA;
}

static nmea_event_t parse_rmc(nmea_data_t *o, char *const *f, uint8_t n)
{
    int32_t lat, lon, v;
    if (n < 10u) { return NMEA_BAD; }
    uint32_t t = parse_time(f[1], f[9]);
    if (t != 0u) { o->epoch = t; }
    o->rmc_valid = false;
    if (f[2][0] != 'A') { return NMEA_RMC; }
    if (!coordinate(f[3], f[4], 90, &lat) || !coordinate(f[5], f[6], 180, &lon)) { return NMEA_BAD; }
    o->lat_e7 = lat; o->lon_e7 = lon;
    /* knots * 1000 -> km/h * 100 */
    o->speed_x100 = (dec_scaled(f[7], 3u, &v) && (v >= 0) && (v < 350000)) ? (uint16_t)(((uint32_t)v * 1852u) / 10000u) : 0u;
    o->course_x10 = (dec_scaled(f[8], 1u, &v) && (v >= 0) && (v <= 3600)) ? (uint16_t)v : 0u;
    o->rmc_valid = true;
    return NMEA_RMC;
}

static int hexval(char c)
{
    if ((c >= '0') && (c <= '9')) { return c - '0'; }
    if ((c >= 'A') && (c <= 'F')) { return c - 'A' + 10; }
    if ((c >= 'a') && (c <= 'f')) { return c - 'a' + 10; }
    return -1;
}

static nmea_event_t parse_line(nmea_t *n)
{
    char *f[MAX_FIELDS];
    uint8_t nf = 1u;
    uint8_t sum = 0u;
    char *star = strchr(n->line, '*');
    if ((star == NULL) || (strlen(star) < 3u)) { return NMEA_BAD; }
    for (const char *p = n->line; p < star; p++) { sum ^= (uint8_t)*p; }
    int hi = hexval(star[1]);
    int lo = hexval(star[2]);
    if ((hi < 0) || (lo < 0) || (((hi << 4) | lo) != (int)sum)) { return NMEA_BAD; }
    *star = '\0';
    f[0] = n->line;
    for (char *p = n->line; *p != '\0'; p++) {
        if (*p == ',') { *p = '\0'; if (nf < MAX_FIELDS) { f[nf++] = p + 1; } }
    }
    if (strlen(f[0]) != 5u) { return NMEA_OTHER; }
    if (strcmp(&f[0][2], "GGA") == 0) { return parse_gga(&n->d, f, nf); }
    if (strcmp(&f[0][2], "RMC") == 0) { return parse_rmc(&n->d, f, nf); }
    return NMEA_OTHER;
}

nmea_event_t nmea_feed(nmea_t *n, char c)
{
    if (c == '$') { n->active = true; n->len = 0u; return NMEA_NONE; }
    if (!n->active) { return NMEA_NONE; }
    if ((c == '\r') || (c == '\n')) {
        n->active = false;
        n->line[n->len] = '\0';
        return parse_line(n);
    }
    if (n->len >= (sizeof n->line - 1u)) { n->active = false; return NMEA_BAD; }
    n->line[n->len++] = c;
    return NMEA_NONE;
}

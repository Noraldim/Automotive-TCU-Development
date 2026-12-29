/** @file gnss.c */
#include "gnss.h"
#include "tcu_port.h"

#define NO_DATA_MS      3000u
#define FIX_STALE_MS    3000u
#define TTFF_LIMIT_MS   120000u     /* cold start in open sky is about 30 s */
#define HDOP_MAX_X100   1000u

static nmea_t   s_p;
static uint32_t s_t_data, s_t_fix, s_t_epoch;
static bool     s_seen_fix;

void gnss_init(uint32_t now)
{
    nmea_init(&s_p);
    s_t_data = now; s_t_fix = now; s_t_epoch = now; s_seen_fix = false;
}

void gnss_task(uint32_t now)
{
    uint8_t buf[64];
    size_t n = port_uart_read(PORT_UART_GNSS, buf, sizeof buf);
    for (size_t i = 0u; i < n; i++) {
        nmea_event_t ev = nmea_feed(&s_p, (char)buf[i]);
        if ((ev == NMEA_NONE) || (ev == NMEA_BAD)) { continue; }
        s_t_data = now;
        if (ev == NMEA_RMC) {
            if (s_p.d.epoch != 0u) { s_t_epoch = now; }
            if (s_p.d.rmc_valid && (s_p.d.quality > 0u) && (s_p.d.hdop_x100 <= HDOP_MAX_X100)) {
                s_t_fix = now;
                s_seen_fix = true;
            }
        }
    }
}

bool gnss_has_fix(uint32_t now) { return s_seen_fix && ((now - s_t_fix) <= FIX_STALE_MS); }
bool gnss_no_data(uint32_t now) { return (now - s_t_data) > NO_DATA_MS; }
bool gnss_fix_overdue(uint32_t now) { return !gnss_no_data(now) && ((now - s_t_fix) > TTFF_LIMIT_MS); }
const nmea_data_t *gnss_data(void) { return &s_p.d; }

uint32_t gnss_epoch(uint32_t now)
{
    return (s_p.d.epoch == 0u) ? 0u : (s_p.d.epoch + ((now - s_t_epoch) / 1000u));
}

/*
 * Wokwi custom chip: GNSS receiver, NMEA 0183 at 9600 baud, 1 Hz.
 * Attributes: latE5 / lonE5 set the start position in 1e-5 degrees (diagram.json).
 */
#include "wokwi-api.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
  uart_dev_t uart;
  pin_t pps;
  uint32_t a_speed, a_head, a_sig;
  double lat, lon;
  uint32_t sec;
  char buf[256];
} chip_t;

/* Taylor polynomials: enough for a map position, and no libm import needed */
static double sin_deg(double d) {
  while (d > 180) d -= 360;
  while (d < -180) d += 360;
  if (d > 90) d = 180 - d;
  if (d < -90) d = -180 - d;
  double x = d * 0.017453292519943295, s = x * x;
  return x * (1 - s / 6 * (1 - s / 20 * (1 - s / 42 * (1 - s / 72))));
}

static int sentence(char *out, const char *body) {
  uint8_t x = 0;
  for (const char *p = body; *p; p++) x ^= (uint8_t)*p;
  return sprintf(out, "$%s*%02X\r\n", body, x);
}

/* degrees -> "ddmm.mmmmm" using integers only */
static void coord(char *out, double v, int width) {
  if (v < 0) v = -v;
  unsigned deg = (unsigned)v;
  unsigned m = (unsigned)((v - deg) * 6000000.0 + 0.5);
  if (m >= 6000000) { m = 0; deg++; }
  sprintf(out, "%0*u%02u.%05u", width, deg, m / 100000, m % 100000);
}

static void on_second(void *user) {
  chip_t *c = user;
  unsigned v = attr_read(c->a_speed), h = attr_read(c->a_head), sig = attr_read(c->a_sig);
  double dist = v / 3.6;
  c->lat += dist * sin_deg(90.0 - h) / 111320.0;
  c->lon += dist * sin_deg(h) / (111320.0 * sin_deg(90.0 - c->lat));
  c->sec++;
  if (sig == 0) return;
  unsigned t = 12 * 3600 + c->sec;
  unsigned day = 1 + (t / 86400) % 28;
  t %= 86400;
  char la[16], lo[16], body[120];
  coord(la, c->lat, 2);
  coord(lo, c->lon, 3);
  char ns = c->lat < 0 ? 'S' : 'N', ew = c->lon < 0 ? 'W' : 'E';
  unsigned kn = v * 100000 / 1852;                /* knots * 100 */
  int n;
  if (sig == 2) {
    sprintf(body, "GNGGA,%02u%02u%02u.00,%s,%c,%s,%c,1,10,0.80,519.0,M,47.0,M,,", t / 3600, t / 60 % 60, t % 60, la, ns, lo, ew);
    n = sentence(c->buf, body);
    sprintf(body, "GNRMC,%02u%02u%02u.00,A,%s,%c,%s,%c,%u.%02u,%u.0,%02u0127,,,A,V", t / 3600, t / 60 % 60, t % 60, la, ns, lo, ew, kn / 100, kn % 100, h, day);
  } else {
    sprintf(body, "GNGGA,%02u%02u%02u.00,,,,,0,02,99.99,,M,,M,,", t / 3600, t / 60 % 60, t % 60);
    n = sentence(c->buf, body);
    sprintf(body, "GNRMC,%02u%02u%02u.00,V,,,,,,,%02u0127,,,N,V", t / 3600, t / 60 % 60, t % 60, day);
  }
  n += sentence(c->buf + n, body);
  pin_write(c->pps, HIGH);
  uart_write(c->uart, (uint8_t *)c->buf, n);
  pin_write(c->pps, LOW);
}

void chip_init(void) {
  chip_t *c = calloc(1, sizeof *c);
  c->pps = pin_init("PPS", OUTPUT_LOW);
  c->a_speed = attr_init("speed", 50);
  c->a_head = attr_init("heading", 90);
  c->a_sig = attr_init("signal", 2);
  c->lat = (int32_t)attr_read(attr_init("latE5", 4813715)) / 1e5;
  c->lon = (int32_t)attr_read(attr_init("lonE5", 1157612)) / 1e5;
  const uart_config_t u = { .tx = pin_init("TX", INPUT_PULLUP), .rx = pin_init("RX", INPUT), .baud_rate = 9600, .user_data = c };
  c->uart = uart_init(&u);
  const timer_config_t t = { .callback = on_second, .user_data = c };
  timer_start(timer_init(&t), 1000000, true);
  printf("[gnss] receiver started\n");
}

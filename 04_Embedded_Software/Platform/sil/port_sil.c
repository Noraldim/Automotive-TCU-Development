/**
 * @file port_sil.c
 * @brief Host implementation of tcu_port.h with virtual time.
 *        Built as a shared library and driven from Python (tools/sil/tcu_sil.py).
 */
#include <string.h>
#include "boot_core.h"
#include "tcu_app.h"
#include "tcu_port.h"

#define RING 8192u
typedef struct { uint8_t b[RING]; uint32_t w, r; } ring_t;
static size_t rput(ring_t *q, const uint8_t *d, size_t n) { size_t i = 0; while (i < n && q->w - q->r < RING) { q->b[q->w++ % RING] = d[i++]; } return i; }
static size_t rget(ring_t *q, uint8_t *d, size_t n) { size_t i = 0; while (i < n && q->r != q->w) { d[i++] = q->b[q->r++ % RING]; } return i; }

static uint32_t t_ms;
static ring_t rx[2], tx[2];
static can_frame_t can_rx[256], can_tx[256];
static uint32_t crw, crr, ctw, ctr;
static int bus_state, can_restarts, bus_stuck;
static int32_t vbat = 12600, temp = 250;
static int rst_reason, reset_req, led[3], modem_rail, modem_key, asleep, nvm_fail;
static uint8_t nvm[2][PORT_NVM_SLOT_SIZE];
static uint8_t xf[0x200000];
static uint8_t app[APP_MAX_SIZE];
static int power_budget = -1;           /* flash operations until power loss, -1 = never */
static char logbuf[65536]; static uint32_t loglen;
static uint32_t wdg_kicks;

/* ---- tcu_port.h ---- */
uint32_t port_millis(void) { return t_ms; }
void port_wdg_kick(void) { wdg_kicks++; }
port_reset_t port_reset_reason(void) { return (port_reset_t)rst_reason; }
void port_reset(void) { reset_req = 1; }
void port_sleep(bool e) { asleep = e; }
bool port_can_send(const can_frame_t *f) { if (bus_state == PORT_CAN_BUS_OFF || ctw - ctr >= 256u) { return false; } can_tx[ctw++ % 256u] = *f; return true; }
bool port_can_recv(can_frame_t *f) { if (crr == crw) { return false; } *f = can_rx[crr++ % 256u]; return true; }
port_can_state_t port_can_state(void) { return (port_can_state_t)bus_state; }
void port_can_restart(void) { can_restarts++; if (!bus_stuck) { bus_state = PORT_CAN_ACTIVE; } }
size_t port_uart_read(port_uart_t u, uint8_t *b, size_t n) { return rget(&rx[u], b, n); }
size_t port_uart_write(port_uart_t u, const uint8_t *b, size_t n) { return rput(&tx[u], b, n); }
int32_t port_vbat_mv(void) { return vbat; }
int32_t port_temp_dc(void) { return temp; }
void port_led(port_led_t l, bool on) { led[l] = on; }
void port_modem_power(bool on) { modem_rail = on; }
void port_modem_pwrkey(bool p) { modem_key = p; }
bool port_nvm_read(uint8_t s, void *b, size_t n) { memcpy(b, nvm[s], n); return true; }
bool port_nvm_write(uint8_t s, const void *b, size_t n) { if (nvm_fail) { return false; } memset(nvm[s], 0xFF, PORT_NVM_SLOT_SIZE); memcpy(nvm[s], b, n); return true; }
/* a power cut leaves the operation half done and everything after it undone */
static int powered(void) { if (power_budget < 0) { return 2; } if (power_budget == 0) { return 0; } power_budget--; return power_budget ? 2 : 1; }
bool port_xflash_erase(uint32_t a) { int p = powered(); a &= ~(PORT_XFLASH_SECTOR - 1u); memset(&xf[a], 0xFF, p == 2 ? 4096u : p == 1 ? 1000u : 0u); return p == 2; }
bool port_xflash_write(uint32_t a, const uint8_t *b, size_t n) { int p = powered(); size_t k = p == 2 ? n : p == 1 ? n / 2 : 0; for (size_t i = 0; i < k; i++) { xf[a + i] &= b[i]; } return p == 2; }
bool port_xflash_read(uint32_t a, uint8_t *b, size_t n) { memcpy(b, &xf[a], n); return true; }
void port_log(const char *l) { size_t n = strlen(l); if (loglen + n + 2u < sizeof logbuf) { memcpy(&logbuf[loglen], l, n); loglen += (uint32_t)n; logbuf[loglen++] = '\n'; } }

/* ---- internal flash for the boot logic ---- */
bool boot_app_erase(void) { int p = powered(); memset(app, 0xFF, p == 2 ? sizeof app : p == 1 ? sizeof app / 3u : 0u); return p == 2; }
bool boot_app_write(uint32_t o, const uint8_t *b, uint32_t n) { int p = powered(); uint32_t k = p == 2 ? n : p == 1 ? n / 2u : 0u; for (uint32_t i = 0; i < k && o + i < sizeof app; i++) { app[o + i] &= b[i]; } return p == 2; }
void boot_app_read(uint32_t o, uint8_t *b, uint32_t n) { memcpy(b, &app[o], n); }

/* ---- control API for the test bench ---- */
void sil_factory(void) { memset(nvm, 0xFF, sizeof nvm); memset(xf, 0xFF, sizeof xf); memset(app, 0xFF, sizeof app); power_budget = -1; }
void sil_boot(int reason)
{
    rst_reason = reason; reset_req = 0; bus_state = 0; bus_stuck = 0; can_restarts = 0; asleep = 0; wdg_kicks = 0;
    crw = crr = ctw = ctr = 0; memset(rx, 0, sizeof rx); memset(tx, 0, sizeof tx); modem_rail = modem_key = 0; memset(led, 0, sizeof led);
    t_ms = 0; tcu_init();
}
void sil_step(uint32_t ms) { for (uint32_t i = 0; i < ms && !reset_req; i++) { t_ms++; tcu_task(); } }
void sil_set_time(uint32_t t) { t_ms = t; }
void sil_can_in(uint32_t id, const uint8_t *d, uint8_t n) { can_frame_t f = { .id = id, .dlc = n }; memcpy(f.data, d, n); if (bus_state != PORT_CAN_BUS_OFF && crw - crr < 256u) { can_rx[crw++ % 256u] = f; } }
int sil_can_out(uint32_t *id, uint8_t *d) { if (ctr == ctw) { return -1; } can_frame_t *f = &can_tx[ctr++ % 256u]; *id = f->id; memcpy(d, f->data, 8); return f->dlc; }
size_t sil_uart_in(int u, const uint8_t *d, size_t n) { return rput(&rx[u], d, n); }
size_t sil_uart_out(int u, uint8_t *d, size_t n) { return rget(&tx[u], d, n); }
void sil_set_bus(int st, int stuck) { bus_state = st; bus_stuck = stuck; }
void sil_set_supply(int32_t mv, int32_t dc) { vbat = mv; temp = dc; }
void sil_set_power_budget(int ops) { power_budget = ops; }
void sil_set_nvm_fail(int f) { nvm_fail = f; }
int sil_get(int what)
{
    switch (what) {
    case 0: return led[0]; case 1: return led[1]; case 2: return led[2];
    case 3: return modem_rail; case 4: return modem_key; case 5: return asleep;
    case 6: return can_restarts; case 7: return reset_req; case 8: return (int)tcu_mode();
    case 9: return (int)tcu_backlog(); case 10: return (int)t_ms; case 11: return bus_state;
    case 12: return power_budget; case 13: return (int)wdg_kicks; default: return -1;
    }
}
uint8_t *sil_nvm(int s) { return nvm[s]; }
uint8_t *sil_app(void) { return app; }
uint8_t *sil_xflash(void) { return xf; }
uint32_t sil_log(char *out, uint32_t cap) { uint32_t n = loglen < cap ? loglen : cap; memcpy(out, logbuf, n); loglen = 0; return n; }

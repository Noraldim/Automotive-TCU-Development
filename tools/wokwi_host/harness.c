/*
 * Runs the Wokwi project without Wokwi: the generated tcu_core.c talks to the
 * original chip sources through a small implementation of the Wokwi chip API.
 * UART bytes are paced with the baud rate, SPI is exchanged byte by byte.
 */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "wokwi-api.h"
#include "tcu_core.h"

void mcp_chip_init(void); void gnss_chip_init(void); void lte_chip_init(void);

/* ---- Wokwi API ---- */
#define N 64
static struct { int chip; char name[16]; uint32_t val; pin_watch_config_t w; int watched; } pins[N];
static struct { int chip; char name[20]; uint32_t val; } attrs[N];
static struct { timer_config_t c; uint64_t next, period; int on; } timers[8];
static struct { uart_config_t c; int chip; uint8_t *p; uint32_t n; uint64_t t_next; } uarts[4];
static spi_config_t spi; static uint8_t *spi_buf; static uint32_t spi_n, spi_i;
static int np, na, nt, nu, cur;
static uint64_t now_us;

pin_t pin_init(const char *n, uint32_t mode) { pins[np].chip = cur; strcpy(pins[np].name, n); pins[np].val = mode == INPUT_PULLUP || mode == OUTPUT_HIGH; return np++; }
uint32_t pin_read(pin_t p) { return pins[p].val; }
void pin_write(pin_t p, uint32_t v) { pins[p].val = v; }
bool pin_watch(pin_t p, const pin_watch_config_t *c) { pins[p].w = *c; pins[p].watched = 1; return true; }
uint32_t attr_init(const char *n, uint32_t d) { attrs[na].chip = cur; strcpy(attrs[na].name, n); attrs[na].val = d; return na++; }
uint32_t attr_read(uint32_t a) { return attrs[a].val; }
timer_t timer_init(const timer_config_t *c) { timers[nt].c = *c; return nt++; }
void timer_start(timer_t t, uint32_t us, bool rep) { timers[t].period = rep ? us : 0; timers[t].next = now_us + us; timers[t].on = 1; }
uart_dev_t uart_init(const uart_config_t *c) { uarts[nu].c = *c; uarts[nu].chip = cur; return nu++; }
bool uart_write(uart_dev_t u, uint8_t *b, uint32_t n) { if (uarts[u].n) return false; uarts[u].p = b; uarts[u].n = n; uarts[u].t_next = now_us; return true; }
spi_dev_t spi_init(const spi_config_t *c) { spi = *c; return 0; }
void spi_start(spi_dev_t d, uint8_t *b, uint32_t n) { (void)d; spi_buf = b; spi_n = n; spi_i = 0; }
void spi_stop(spi_dev_t d) { (void)d; if (spi_buf) { uint8_t *b = spi_buf; spi_buf = NULL; spi.done(spi.user_data, b, spi_i); } }

static pin_t find(int chip, const char *n) { for (int i = 0; i < np; i++) if (pins[i].chip == chip && !strcmp(pins[i].name, n)) return i; abort(); }
static void drive(pin_t p, uint32_t v)
{
    if (pins[p].val == v) return;
    pins[p].val = v;
    if (pins[p].watched && (pins[p].w.edge == BOTH || pins[p].w.edge == (v ? RISING : FALLING))) pins[p].w.pin_change(pins[p].w.user_data, p, v);
}

/* ---- board support, counterpart of sketch.ino ---- */
#define RING 512
static uint8_t rx[2][RING]; static uint32_t rw[2], rr[2], overruns;
static uint8_t txq[256]; static uint32_t tw, tr; static uint64_t t_tx;
static int32_t vbat = 12600; static uint8_t nvm[2][512]; static int led[3];
void mcp_port_select(bool on) { drive(find(0, "CS"), !on); }
uint8_t mcp_port_xfer(uint8_t b)
{
    if (!spi_buf) return 0xFF;
    uint8_t out = spi_buf[spi_i];
    spi_buf[spi_i++] = b;
    if (spi_i == spi_n) { uint8_t *p = spi_buf; spi_buf = NULL; spi.done(spi.user_data, p, spi_n); }
    return out;
}
uint32_t port_millis(void) { return (uint32_t)(now_us / 1000); }
void port_wdg_kick(void) {}
port_reset_t port_reset_reason(void) { return PORT_RST_POWER; }
void port_reset(void) { printf("[BSP] reset\n"); }
void port_sleep(bool on) { printf("[BSP] %s\n", on ? "sleep" : "wake"); }
bool port_can_send(const can_frame_t *f) { return mcp2515_send(f); }
bool port_can_recv(can_frame_t *f) { return mcp2515_recv(f); }
port_can_state_t port_can_state(void) { uint8_t e = mcp2515_errors(); return (e & 0x20) ? PORT_CAN_BUS_OFF : (e & 0x18) ? PORT_CAN_PASSIVE : PORT_CAN_ACTIVE; }
void port_can_restart(void) { (void)mcp2515_init(TCU_CAN_IDS, 6); }
size_t port_uart_read(port_uart_t u, uint8_t *b, size_t n) { size_t i = 0; while (i < n && rr[u] != rw[u]) b[i++] = rx[u][rr[u]++ % RING]; return i; }
size_t port_uart_write(port_uart_t u, const uint8_t *b, size_t n) { size_t i = 0; if (u == PORT_UART_LTE) while (i < n && tw - tr < sizeof txq) txq[tw++ % sizeof txq] = b[i++]; return i; }
int32_t port_vbat_mv(void) { return vbat; }
int32_t port_temp_dc(void) { return 250; }
void port_led(port_led_t l, bool on) { led[l] = on; }
void port_modem_power(bool on) { drive(find(2, "VBAT"), on); }
void port_modem_pwrkey(bool on) { drive(find(2, "PWRKEY"), on); }
bool port_nvm_read(uint8_t s, void *b, size_t n) { memcpy(b, nvm[s], n); return true; }
bool port_nvm_write(uint8_t s, const void *b, size_t n) { memcpy(nvm[s], b, n); return true; }
bool port_xflash_erase(uint32_t a) { (void)a; return false; }
bool port_xflash_write(uint32_t a, const uint8_t *b, size_t n) { (void)a; (void)b; (void)n; return false; }
bool port_xflash_read(uint32_t a, uint8_t *b, size_t n) { (void)a; (void)b; (void)n; return false; }
void port_log(const char *l) { printf("%s\n", l); }

static void world(void)
{
    for (int i = 0; i < nt; i++) while (timers[i].on && timers[i].next <= now_us) { timers[i].next += timers[i].period; if (!timers[i].period) timers[i].on = 0; timers[i].c.callback(timers[i].c.user_data); }
    for (int i = 0; i < nu; i++) {
        uint32_t byte_us = 10000000u / uarts[i].c.baud_rate;
        while (uarts[i].n && uarts[i].t_next <= now_us) {
            int u = uarts[i].chip == 2 ? PORT_UART_LTE : PORT_UART_GNSS;
            if (rw[u] - rr[u] < RING) rx[u][rw[u]++ % RING] = *uarts[i].p; else overruns++;
            uarts[i].p++; uarts[i].t_next += byte_us;
            if (--uarts[i].n == 0 && uarts[i].c.write_done) uarts[i].c.write_done(uarts[i].c.user_data);
        }
    }
    while (tr != tw && t_tx <= now_us) { t_tx = (t_tx + 87 < now_us ? now_us : t_tx + 87); uint8_t b = txq[tr++ % sizeof txq]; for (int i = 0; i < nu; i++) if (uarts[i].chip == 2) uarts[i].c.rx_data(uarts[i].c.user_data, b); }
}

/* script on stdin: "run <seconds>", "set <chip> <attr> <value>", "vbat <mV>", anything else goes to the console */
int main(void)
{
    char l[128];
    setvbuf(stdout, NULL, _IOLBF, 0);
    memset(nvm, 0xFF, sizeof nvm);
    cur = 0; mcp_chip_init(); cur = 1; gnss_chip_init(); cur = 2; lte_chip_init();
    if (!mcp2515_init(TCU_CAN_IDS, 6)) { printf("MCP2515 not found\n"); return 1; }
    tcu_init();
    while (fgets(l, sizeof l, stdin)) {
        char name[32]; int chip, v; double s;
        l[strcspn(l, "\n")] = 0;
        if (sscanf(l, "run %lf", &s) == 1) { uint64_t end = now_us + (uint64_t)(s * 1e6); while (now_us < end) { now_us += 250; world(); tcu_task(); } }
        else if (sscanf(l, "set %d %31s %d", &chip, name, &v) == 3) { for (int i = 0; i < na; i++) if (attrs[i].chip == chip && !strcmp(attrs[i].name, name)) attrs[i].val = (uint32_t)v; }
        else if (sscanf(l, "vbat %d", &v) == 1) vbat = v;
        else tcu_console(l);
    }
    printf("END overruns=%u leds=%d%d%d\n", overruns, led[0], led[1], led[2]);
    return 0;
}

/*
 * Wokwi custom chip: SIM7600 LTE modem with an MQTT broker behind it.
 * Everything the TCU publishes is printed in the "Chips Console".
 * Boot time is shortened from about 12 s to 3 s.
 */
#include "wokwi-api.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define OUT_SIZE 4096

typedef enum { D_NONE, D_WTOPIC, D_WMSG, D_TOPIC, D_PAYLOAD, D_SUB } data_t;

typedef struct {
  uart_dev_t uart;
  pin_t vbat, key, status;
  uint32_t a_net, a_sim, a_csq, a_cmd;
  int powered, running, key_down, echo, mq;       /* mq: 0 stopped, 1 started, 2 acquired, 3 connected */
  uint32_t boot_ms, last_cmd, cmd_no;
  char line[256]; uint32_t len;
  data_t mode; uint32_t want, got;
  char data[1025];
  char topic[128], payload[1025], sub[128];
  /* output queue */
  char out[OUT_SIZE]; uint32_t w, r;
  uint8_t tx[256]; int busy;
} chip_t;

static void pump(void *user) {
  chip_t *c = user;
  uint32_t n = 0;
  c->busy = 0;
  while (n < sizeof c->tx && c->r != c->w) c->tx[n++] = c->out[c->r++ % OUT_SIZE];
  if (n) { c->busy = 1; uart_write(c->uart, c->tx, n); }
}

static void put(chip_t *c, const char *s, uint32_t n) {
  while (n-- && c->w - c->r < OUT_SIZE) c->out[c->w++ % OUT_SIZE] = *s++;
  if (!c->busy) pump(c);
}
static void say(chip_t *c, const char *s) { put(c, "\r\n", 2); put(c, s, strlen(s)); put(c, "\r\n", 2); }

static void ask(chip_t *c, data_t m, const char *len) { c->mode = m; c->want = atoi(len); c->got = 0; if (c->want > 1024) c->want = 1024; put(c, "\r\n>", 3); }

static int is(const char *l, const char *p) { return strncmp(l, p, strlen(p)) == 0; }

static void execute(chip_t *c, const char *l) {
  char t[80];
  int net = attr_read(c->a_net);
  if (!strcmp(l, "AT")) say(c, "OK");
  else if (!strcmp(l, "ATE0")) { c->echo = 0; say(c, "OK"); }
  else if (!strcmp(l, "AT+CGSN")) { say(c, "861234567890123"); say(c, "OK"); }
  else if (!strcmp(l, "AT+CPIN?")) { if (attr_read(c->a_sim)) { say(c, "+CPIN: READY"); say(c, "OK"); } else say(c, "+CME ERROR: SIM not inserted"); }
  else if (is(l, "AT+CGDCONT=")) say(c, "OK");
  else if (!strcmp(l, "AT+CEREG?")) { say(c, net ? "+CEREG: 0,1" : "+CEREG: 0,2"); say(c, "OK"); }
  else if (!strcmp(l, "AT+CSQ")) { sprintf(t, "+CSQ: %u,99", (unsigned)(net ? attr_read(c->a_csq) : 99)); say(c, t); say(c, "OK"); }
  else if (!strcmp(l, "AT+CMQTTSTART") && c->mq == 0) { c->mq = 1; say(c, "OK"); say(c, "+CMQTTSTART: 0"); }
  else if (is(l, "AT+CMQTTACCQ=0,") && c->mq == 1) { c->mq = 2; say(c, "OK"); }
  else if (is(l, "AT+CMQTTWILLTOPIC=0,")) ask(c, D_WTOPIC, l + 20);
  else if (is(l, "AT+CMQTTWILLMSG=0,")) ask(c, D_WMSG, l + 18);
  else if (is(l, "AT+CMQTTCONNECT=0,") && c->mq == 2) {
    say(c, "OK");
    if (net) { c->mq = 3; say(c, "+CMQTTCONNECT: 0,0"); printf("[cloud] TCU connected\n"); }
    else say(c, "+CMQTTCONNECT: 0,3");
  }
  else if (is(l, "AT+CMQTTSUB=0,") && c->mq == 3) ask(c, D_SUB, l + 14);
  else if (is(l, "AT+CMQTTTOPIC=0,")) ask(c, D_TOPIC, l + 16);
  else if (is(l, "AT+CMQTTPAYLOAD=0,")) ask(c, D_PAYLOAD, l + 18);
  else if (is(l, "AT+CMQTTPUB=0,") && c->mq == 3) {
    say(c, "OK");
    if (net) { printf("[cloud] %s %s\n", c->topic, c->payload); say(c, "+CMQTTPUB: 0,0"); } else say(c, "+CMQTTPUB: 0,11");
  }
  else if (is(l, "AT+CMQTTDISC=0,") && c->mq == 3) { c->mq = 2; say(c, "OK"); say(c, "+CMQTTDISC: 0,0"); }
  else if (!strcmp(l, "AT+CMQTTREL=0") && c->mq == 2) { c->mq = 1; say(c, "OK"); }
  else if (!strcmp(l, "AT+CMQTTSTOP") && c->mq == 1) { c->mq = 0; say(c, "OK"); say(c, "+CMQTTSTOP: 0"); }
  else say(c, "ERROR");
}

static void data_done(chip_t *c) {
  data_t m = c->mode;
  c->mode = D_NONE;
  c->data[c->got] = 0;
  if (m == D_TOPIC) snprintf(c->topic, sizeof c->topic, "%s", c->data);
  if (m == D_PAYLOAD) strcpy(c->payload, c->data);
  if (m == D_SUB) snprintf(c->sub, sizeof c->sub, "%s", c->data);
  say(c, "OK");
  if (m == D_SUB) say(c, "+CMQTTSUB: 0,0");
}

static void on_rx(void *user, uint8_t b) {
  chip_t *c = user;
  if (!c->running) return;
  if (c->mode != D_NONE) {
    c->data[c->got++] = b;
    if (c->got >= c->want) data_done(c);
    return;
  }
  if (b == '\r') {
    c->line[c->len] = 0;
    if (c->echo) { put(c, c->line, c->len); put(c, "\r\n", 2); }
    if (c->len) { c->len = 0; execute(c, c->line); }
  } else if (b != '\n' && c->len < sizeof c->line - 1) c->line[c->len++] = b;
}

static void downlink(chip_t *c, const char *json) {
  char h[256];
  int n = sprintf(h, "\r\n+CMQTTRXSTART: 0,%u,%u\r\n+CMQTTRXTOPIC: 0,%u\r\n%s\r\n+CMQTTRXPAYLOAD: 0,%u\r\n",
                  (unsigned)strlen(c->sub), (unsigned)strlen(json), (unsigned)strlen(c->sub), c->sub, (unsigned)strlen(json));
  printf("[cloud] send command %s\n", json);
  put(c, h, n);
  put(c, json, strlen(json));
  put(c, "\r\n+CMQTTRXEND: 0\r\n", 18);
}

static void off(chip_t *c) {
  if (c->running) printf("[lte] modem off\n");
  c->running = c->key_down = c->mq = 0;
  c->boot_ms = 0; c->len = 0; c->mode = D_NONE; c->r = c->w; c->echo = 1;
  pin_write(c->status, LOW);
}

static void on_tick(void *user) {                 /* every 50 ms */
  chip_t *c = user;
  int rail = pin_read(c->vbat);
  int key = pin_read(c->key);
  if (!rail) { if (c->powered) off(c); c->powered = 0; return; }
  c->powered = 1;
  if (key) c->key_down = 1;
  else if (c->key_down) {
    c->key_down = 0;
    if (!c->running && !c->boot_ms) { c->boot_ms = 3000; printf("[lte] booting\n"); }
  }
  if (c->boot_ms) {
    c->boot_ms -= 50;
    if (!c->boot_ms) { c->running = 1; pin_write(c->status, HIGH); say(c, "RDY"); }
    return;
  }
  if (c->running && c->mq == 3 && c->mode == D_NONE) {
    uint32_t cmd = attr_read(c->a_cmd);
    if (!attr_read(c->a_net)) { c->mq = 2; say(c, "+CMQTTCONNLOST: 0,1"); printf("[cloud] connection lost\n"); }
    else if (cmd != c->last_cmd && c->sub[0]) {
      static const char *const req[] = { "", "\"uds\",\"req\":\"22F190\"", "\"uds\",\"req\":\"19020F\"", "\"uds\",\"req\":\"14FFFFFF\"", "\"ping\"" };
      c->last_cmd = cmd;
      if (cmd >= 1 && cmd <= 4) {
        char j[96];
        sprintf(j, "{\"id\":\"w%u\",\"cmd\":%s}", (unsigned)++c->cmd_no, req[cmd]);
        downlink(c, j);
      }
    }
  }
}

void chip_init(void) {
  chip_t *c = calloc(1, sizeof *c);
  c->vbat = pin_init("VBAT", INPUT_PULLDOWN);
  c->key = pin_init("PWRKEY", INPUT_PULLDOWN);
  c->status = pin_init("STATUS", OUTPUT_LOW);
  c->a_net = attr_init("network", 1);
  c->a_sim = attr_init("sim", 1);
  c->a_csq = attr_init("csq", 21);
  c->a_cmd = attr_init("command", 0);
  const uart_config_t u = { .tx = pin_init("TXD", INPUT_PULLUP), .rx = pin_init("RXD", INPUT), .baud_rate = 115200,
                            .rx_data = on_rx, .write_done = pump, .user_data = c };
  c->uart = uart_init(&u);
  off(c);
  const timer_config_t t = { .callback = on_tick, .user_data = c };
  timer_start(timer_init(&t), 50000, true);
}

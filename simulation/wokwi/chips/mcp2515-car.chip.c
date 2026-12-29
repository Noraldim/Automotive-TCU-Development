/*
 * Wokwi custom chip: MCP2515 CAN controller with a small vehicle behind it.
 *
 * SPI side: RESET, READ, WRITE, BIT MODIFY, READ STATUS, READ RX BUFFER,
 *           LOAD TX BUFFER, RTS; acceptance filters, roll-over, EFLG.
 * Bus side: ENGINE_1, SPEED_1, BODY_1 and ODO_1 with CRC and alive counter,
 *           as defined in 04_Embedded_Software/CAN/vehicle.dbc.
 */
#include "wokwi-api.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
  pin_t cs, intr;
  spi_dev_t spi;
  uint8_t byte[1];
  uint8_t reg[128];
  uint8_t cmd, addr, mask;
  uint32_t pos;                       /* byte index within the transaction */
  uint32_t a_speed, a_rpm, a_cool, a_ign, a_fault;
  uint32_t ms, odo_x10, odo_acc;
  uint8_t cnt[4];
  uint32_t last_fault;
} chip_t;

enum { RXF = 0x00, CANSTAT = 0x0E, CANCTRL = 0x0F, RXM = 0x20, CANINTE = 0x2B, CANINTF = 0x2C, EFLG = 0x2D, TXB0CTRL = 0x30, RXB0CTRL = 0x60, RXB1CTRL = 0x70 };

static void irq(chip_t *c) { pin_write(c->intr, (c->reg[CANINTF] & c->reg[CANINTE]) ? LOW : HIGH); }

static void reset(chip_t *c) {
  memset(c->reg, 0, sizeof c->reg);
  c->reg[CANCTRL] = 0x87;
  c->reg[CANSTAT] = 0x80;
  irq(c);
}

static int normal(chip_t *c) { return (c->reg[CANSTAT] & 0xE0) == 0; }

/* ---------------------------------------------------------------- receive */
static int match(chip_t *c, int filter, int mask, uint32_t id) {
  static const uint8_t f_addr[6] = { 0x00, 0x04, 0x08, 0x10, 0x14, 0x18 };
  uint32_t f = (uint32_t)c->reg[RXF + f_addr[filter]] << 3 | c->reg[RXF + f_addr[filter] + 1] >> 5;
  uint32_t m = (uint32_t)c->reg[RXM + 4 * mask] << 3 | c->reg[RXM + 4 * mask + 1] >> 5;
  return ((id ^ f) & m) == 0;
}

static void store(chip_t *c, int n, uint32_t id, const uint8_t *d) {
  uint8_t *b = &c->reg[(n ? RXB1CTRL : RXB0CTRL) + 1];
  b[0] = id >> 3; b[1] = id << 5; b[2] = b[3] = 0; b[4] = 8;
  memcpy(&b[5], d, 8);
  c->reg[CANINTF] |= 1 << n;
}

static void receive(chip_t *c, uint32_t id, const uint8_t *d) {
  if (!normal(c) || (c->reg[EFLG] & 0x20)) return;
  int in0 = match(c, 0, 0, id) || match(c, 1, 0, id);
  int in1 = match(c, 2, 1, id) || match(c, 3, 1, id) || match(c, 4, 1, id) || match(c, 5, 1, id);
  if (in0 && !(c->reg[CANINTF] & 1)) store(c, 0, id, d);
  else if (in0 && (c->reg[RXB0CTRL] & 4) && !(c->reg[CANINTF] & 2)) store(c, 1, id, d);
  else if (in0) c->reg[EFLG] |= 0x40;
  else if (in1 && !(c->reg[CANINTF] & 2)) store(c, 1, id, d);
  else if (in1) c->reg[EFLG] |= 0x80;
  irq(c);
}

/* ---------------------------------------------------------------- vehicle */
static uint8_t crc8(const uint8_t *p, int n) {
  uint8_t crc = 0xFF;
  while (n--) { crc ^= *p++; for (int i = 0; i < 8; i++) crc = crc & 0x80 ? (uint8_t)(crc << 1) ^ 0x1D : (uint8_t)(crc << 1); }
  return crc ^ 0xFF;
}

static void send_car(chip_t *c, int m, uint32_t id, uint8_t *d, int bad) {
  uint8_t t[8];
  d[6] = c->cnt[m]; c->cnt[m] = (c->cnt[m] + 1) & 15;
  t[0] = (uint8_t)id; memcpy(&t[1], d, 7);
  d[7] = crc8(t, 8) ^ (bad ? 0x5A : 0);
  receive(c, id, d);
}

static void on_ms(void *user) {
  chip_t *c = user;
  uint32_t speed = attr_read(c->a_speed), rpm = attr_read(c->a_rpm), ign = attr_read(c->a_ign), fault = attr_read(c->a_fault);
  int32_t cool = (int32_t)attr_read(c->a_cool);
  c->ms += 5;
  if (fault != c->last_fault) {
    c->last_fault = fault;
    printf("[bus] fault mode %u\n", (unsigned)fault);
  }
  /* a short circuit on the bus: every restart ends in bus-off again */
  if (fault == 4 && normal(c)) c->reg[EFLG] |= 0x20;
  /* four time slots spread the frames, as on a real bus */
  uint32_t slot = c->ms % 20;
  if (slot == 0 && fault != 1) {
    uint8_t d[8] = { 0 };
    d[0] = rpm * 4; d[1] = (rpm * 4) >> 8; d[2] = cool + 40; d[3] = rpm / 40;
    send_car(c, 0, 0x0C0, d, fault == 3);
  }
  if (slot == 5 && fault != 2) {
    uint8_t d[8] = { 0 };
    d[0] = speed * 100; d[1] = (speed * 100) >> 8;
    send_car(c, 1, 0x0D0, d, 0);
  }
  if (c->ms % 100 == 10) {
    uint8_t d[8] = { 0 };
    d[0] = ign & 3; d[1] = 150;
    send_car(c, 2, 0x1A0, d, 0);
  }
  if (c->ms % 100 == 15) {
    uint8_t d[8] = { 0 };
    c->odo_acc += speed;                          /* km/h * 0.1 s; 3600 units = 0.1 km */
    while (c->odo_acc >= 3600) { c->odo_acc -= 3600; c->odo_x10++; }
    for (int i = 0; i < 4; i++) d[i] = c->odo_x10 >> (8 * i);
    send_car(c, 3, 0x2F0, d, 0);
  }
}

/* --------------------------------------------------------------- transmit */
static void transmit(chip_t *c, int n) {
  uint8_t *t = &c->reg[TXB0CTRL + 16 * n];
  if (!normal(c) || (c->reg[EFLG] & 0x20)) { t[0] |= 8; return; }
  uint32_t id = (uint32_t)t[1] << 3 | t[2] >> 5;
  t[0] &= ~8;
  c->reg[CANINTF] |= 4 << n;
  if (id != 0x5C0) {                              /* the cyclic status frame would flood the log */
    printf("[bus] TCU sends %03X:", (unsigned)id);
    for (int i = 0; i < (t[5] & 15) && i < 8; i++) printf(" %02X", t[6 + i]);
    printf("\n");
  }
}

/* -------------------------------------------------------------------- SPI */
static void write_reg(chip_t *c, uint8_t a, uint8_t v) {
  a &= 0x7F;
  if ((a & 0x0F) == 0x0E) return;                 /* CANSTAT is read-only */
  if ((a & 0x0F) == 0x0F) {
    c->reg[CANCTRL] = v;
    c->reg[CANSTAT] = v & 0xE0;
    return;
  }
  c->reg[a] = v;
  if (a == CANINTF || a == CANINTE) irq(c);
}

static uint8_t read_reg(chip_t *c, uint8_t a) {
  a &= 0x7F;
  if ((a & 0x0F) == 0x0E) return c->reg[CANSTAT];
  if ((a & 0x0F) == 0x0F) return c->reg[CANCTRL];
  return c->reg[a];
}

static uint8_t quick_status(chip_t *c) {
  uint8_t f = c->reg[CANINTF];
  return (f & 3) | (c->reg[TXB0CTRL] & 8 ? 4 : 0) | (f & 4 ? 8 : 0);
}

/* Handles one received byte and returns the byte to shift out next. */
static uint8_t on_byte(chip_t *c, uint8_t in) {
  uint32_t p = c->pos++;
  if (p == 0) {
    c->cmd = in;
    if (in == 0xC0) reset(c);
    else if (in == 0xA0) return quick_status(c);
    else if ((in & 0xF9) == 0x90) { c->addr = (in & 4 ? RXB1CTRL : RXB0CTRL) + (in & 2 ? 6 : 1); return read_reg(c, c->addr++); }
    else if ((in & 0xF8) == 0x40) c->addr = TXB0CTRL + 16 * ((in >> 1) & 3) + (in & 1 ? 6 : 1);
    else if ((in & 0xF8) == 0x80) { for (int n = 0; n < 3; n++) if (in & (1 << n)) transmit(c, n); }
    return 0;
  }
  switch (c->cmd) {
    case 0x03: if (p == 1) c->addr = in; return read_reg(c, c->addr++);
    case 0x02: if (p == 1) c->addr = in; else write_reg(c, c->addr++, in); return 0;
    case 0x05:
      if (p == 1) c->addr = in;
      else if (p == 2) c->mask = in;
      else if (p == 3) write_reg(c, c->addr, (read_reg(c, c->addr) & ~c->mask) | (in & c->mask));
      return 0;
    case 0xA0: return quick_status(c);
    default: break;
  }
  if ((c->cmd & 0xF9) == 0x90) return read_reg(c, c->addr++);
  if ((c->cmd & 0xF8) == 0x40) c->reg[c->addr++ & 0x7F] = in;
  return 0;
}

static void on_spi_done(void *user, uint8_t *buf, uint32_t count) {
  chip_t *c = user;
  if (!count) return;                             /* stopped by CS */
  buf[0] = on_byte(c, buf[0]);
  if (pin_read(c->cs) == LOW) spi_start(c->spi, c->byte, 1);
}

static void on_cs(void *user, pin_t pin, uint32_t value) {
  chip_t *c = user;
  (void)pin;
  if (value == LOW) {
    c->pos = 0;
    c->byte[0] = 0;
    spi_start(c->spi, c->byte, 1);
  } else {
    spi_stop(c->spi);
    if ((c->cmd & 0xF9) == 0x90 && c->pos) { c->reg[CANINTF] &= ~(c->cmd & 4 ? 2 : 1); irq(c); }
    c->pos = 0;
    c->cmd = 0;
  }
}

void chip_init(void) {
  chip_t *c = calloc(1, sizeof *c);
  c->cs = pin_init("CS", INPUT_PULLUP);
  c->intr = pin_init("INT", OUTPUT_HIGH);
  c->a_speed = attr_init("speed", 50);
  c->a_rpm = attr_init("rpm", 2000);
  c->a_cool = attr_init("coolant", 85);
  c->a_ign = attr_init("ignition", 2);
  c->a_fault = attr_init("fault", 0);
  c->odo_x10 = 123456;
  reset(c);
  const pin_watch_config_t w = { .edge = BOTH, .pin_change = on_cs, .user_data = c };
  pin_watch(c->cs, &w);
  const spi_config_t s = { .sck = pin_init("SCK", INPUT), .mosi = pin_init("SI", INPUT), .miso = pin_init("SO", INPUT),
                           .mode = 0, .done = on_spi_done, .user_data = c };
  c->spi = spi_init(&s);
  const timer_config_t t = { .callback = on_ms, .user_data = c };
  timer_start(timer_init(&t), 5000, true);
  printf("[bus] vehicle simulation ready, 500 kbit/s\n");
}

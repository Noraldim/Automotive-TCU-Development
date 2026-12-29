/** @file mcp2515.c */
#include "mcp2515.h"

#define CMD_RESET       0xC0u
#define CMD_READ        0x03u
#define CMD_WRITE       0x02u
#define CMD_BITMOD      0x05u
#define CMD_READ_STATUS 0xA0u
#define CMD_READ_RX0    0x90u
#define CMD_READ_RX1    0x94u
#define CMD_LOAD_TX0    0x40u
#define CMD_RTS_TX0     0x81u

#define R_RXF0SIDH      0x00u
#define R_CANSTAT       0x0Eu
#define R_CANCTRL       0x0Fu
#define R_RXM0SIDH      0x20u
#define R_CNF3          0x28u
#define R_CANINTE       0x2Bu
#define R_CANINTF       0x2Cu
#define R_EFLG          0x2Du
#define R_RXB0CTRL      0x60u
#define R_RXB1CTRL      0x70u
#define MODE_MASK       0xE0u
#define MODE_CONFIG     0x80u
#define MODE_NORMAL     0x00u

static void write_regs(uint8_t addr, const uint8_t *d, uint8_t n)
{
    mcp_port_select(true);
    (void)mcp_port_xfer(CMD_WRITE);
    (void)mcp_port_xfer(addr);
    for (uint8_t i = 0u; i < n; i++) { (void)mcp_port_xfer(d[i]); }
    mcp_port_select(false);
}
static void write_reg(uint8_t addr, uint8_t v) { write_regs(addr, &v, 1u); }

static uint8_t read_reg(uint8_t addr)
{
    mcp_port_select(true);
    (void)mcp_port_xfer(CMD_READ);
    (void)mcp_port_xfer(addr);
    uint8_t v = mcp_port_xfer(0u);
    mcp_port_select(false);
    return v;
}

static void bit_modify(uint8_t addr, uint8_t mask, uint8_t v)
{
    mcp_port_select(true);
    (void)mcp_port_xfer(CMD_BITMOD);
    (void)mcp_port_xfer(addr);
    (void)mcp_port_xfer(mask);
    (void)mcp_port_xfer(v);
    mcp_port_select(false);
}

static uint8_t status(void)
{
    mcp_port_select(true);
    (void)mcp_port_xfer(CMD_READ_STATUS);
    uint8_t v = mcp_port_xfer(0u);
    mcp_port_select(false);
    return v;
}

static bool set_mode(uint8_t mode)
{
    bit_modify(R_CANCTRL, MODE_MASK, mode);
    for (uint16_t i = 0u; i < 1000u; i++) { if ((read_reg(R_CANSTAT) & MODE_MASK) == mode) { return true; } }
    return false;
}

bool mcp2515_init(const uint16_t *ids, uint8_t count)
{
    /* 16 MHz, BRP = 1 -> TQ = 125 ns, 16 TQ: sync 1, prop 5, ps1 7, ps2 3; sample at 81 % */
    static const uint8_t cnf[3] = { 0x02u, 0xB4u, 0x00u };          /* CNF3, CNF2, CNF1 */
    static const uint8_t filt[6] = { 0x00u, 0x04u, 0x08u, 0x10u, 0x14u, 0x18u };
    static const uint8_t mask[4] = { 0xFFu, 0xE0u, 0x00u, 0x00u };  /* all 11 bits */
    uint32_t guard;
    mcp_port_select(true);
    (void)mcp_port_xfer(CMD_RESET);
    mcp_port_select(false);
    for (guard = 0u; guard < 5000u; guard++) { if ((read_reg(R_CANSTAT) & MODE_MASK) == MODE_CONFIG) { break; } }
    if (guard == 5000u) { return false; }                           /* no device */
    write_regs(R_CNF3, cnf, 3u);
    if (read_reg(R_CNF3) != cnf[0]) { return false; }
    for (uint8_t i = 0u; i < 6u; i++) {
        uint16_t id = ids[(i < count) ? i : 0u];
        uint8_t r[4] = { (uint8_t)(id >> 3), (uint8_t)(id << 5), 0u, 0u };
        write_regs((uint8_t)(R_RXF0SIDH + filt[i]), r, 4u);
    }
    write_regs(R_RXM0SIDH, mask, 4u);
    write_regs((uint8_t)(R_RXM0SIDH + 4u), mask, 4u);
    write_reg(R_RXB0CTRL, 0x04u);                                   /* roll over into RXB1 */
    write_reg(R_RXB1CTRL, 0x00u);
    write_reg(R_CANINTE, 0x03u);
    return set_mode(MODE_NORMAL);
}

bool mcp2515_send(const can_frame_t *f)
{
    if ((status() & 0x04u) != 0u) { return false; }                 /* TXB0 still pending */
    mcp_port_select(true);
    (void)mcp_port_xfer(CMD_LOAD_TX0);
    (void)mcp_port_xfer((uint8_t)(f->id >> 3));
    (void)mcp_port_xfer((uint8_t)(f->id << 5));
    (void)mcp_port_xfer(0u);
    (void)mcp_port_xfer(0u);
    (void)mcp_port_xfer(f->dlc);
    for (uint8_t i = 0u; i < f->dlc; i++) { (void)mcp_port_xfer(f->data[i]); }
    mcp_port_select(false);
    mcp_port_select(true);
    (void)mcp_port_xfer(CMD_RTS_TX0);
    mcp_port_select(false);
    return true;
}

bool mcp2515_recv(can_frame_t *f)
{
    uint8_t st = status();
    uint8_t h[5];
    if ((st & 0x03u) == 0u) { return false; }
    mcp_port_select(true);
    (void)mcp_port_xfer(((st & 0x01u) != 0u) ? CMD_READ_RX0 : CMD_READ_RX1);
    for (uint8_t i = 0u; i < 5u; i++) { h[i] = mcp_port_xfer(0u); }
    f->id = ((uint32_t)h[0] << 3) | (h[1] >> 5);
    f->dlc = h[4] & 0x0Fu;
    if (f->dlc > 8u) { f->dlc = 8u; }
    for (uint8_t i = 0u; i < 8u; i++) { f->data[i] = mcp_port_xfer(0u); }
    mcp_port_select(false);                                         /* clears RXnIF */
    return true;
}

uint8_t mcp2515_errors(void) { return read_reg(R_EFLG); }

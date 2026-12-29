/**
 * Automotive TCU - Wokwi simulation (STM32 Blue Pill, custom chips).
 *
 * The complete firmware core is in tcu_core.c, generated from the folder
 * 04_Embedded_Software by tools/make_wokwi.py. This file is the board support.
 *
 * Serial monitor commands:
 *   status        one-line summary      dtc       stored trouble codes
 *   uds 22F190    any UDS request       clear     clear all DTCs
 *   help
 */
#include <Arduino.h>
#include <SPI.h>
#include "tcu_core.h"

static const uint8_t PIN_CS = PA4, PIN_VBAT = PA0, PIN_TEMP = PA1;
static const uint8_t PIN_EN = PB5, PIN_KEY = PB6;
static const uint8_t PIN_LED[3] = { PB12, PB13, PB14 };
/* The STM32 core 3.x renamed the class; HardwareSerial is an interface there. */
#if defined(ARDUINO_API_VERSION)
typedef Uart SerialPort;
#else
typedef HardwareSerial SerialPort;
#endif
static SerialPort Lte(PA3, PA2);            // RX, TX
static SerialPort Gnss(PB11, PB10);

/* RAM instead of flash: Wokwi does not keep the flash between runs anyway */
static uint8_t s_nvm[2][PORT_NVM_SLOT_SIZE];

extern "C" {
void mcp_port_select(bool on) { digitalWrite(PIN_CS, on ? LOW : HIGH); }
uint8_t mcp_port_xfer(uint8_t b) { return SPI.transfer(b); }

uint32_t port_millis(void) { return millis(); }
void port_wdg_kick(void) {}                 // IWDG is not simulated by Wokwi
port_reset_t port_reset_reason(void) { return PORT_RST_POWER; }
void port_reset(void) { Serial.println("[BSP] reset"); Serial.flush(); NVIC_SystemReset(); }
void port_sleep(bool on) { Serial.println(on ? "[BSP] sleep" : "[BSP] wake"); }

bool port_can_send(const can_frame_t *f) { return mcp2515_send(f); }
bool port_can_recv(can_frame_t *f) { return mcp2515_recv(f); }
port_can_state_t port_can_state(void)
{
    static uint32_t t;
    static port_can_state_t st = PORT_CAN_ACTIVE;
    if (millis() - t >= 10) {
        t = millis();
        uint8_t e = mcp2515_errors();
        st = (e & 0x20) ? PORT_CAN_BUS_OFF : (e & 0x18) ? PORT_CAN_PASSIVE : PORT_CAN_ACTIVE;
    }
    return st;
}
void port_can_restart(void) { (void)mcp2515_init(TCU_CAN_IDS, 6); }

size_t port_uart_read(port_uart_t u, uint8_t *b, size_t n)
{
    SerialPort &s = (u == PORT_UART_LTE) ? Lte : Gnss;
    size_t i = 0;
    while (i < n && s.available()) { b[i++] = (uint8_t)s.read(); }
    return i;
}
size_t port_uart_write(port_uart_t u, const uint8_t *b, size_t n)
{
    SerialPort &s = (u == PORT_UART_LTE) ? Lte : Gnss;
    size_t room = (size_t)s.availableForWrite();
    if (n > room) { n = room; }
    return n ? s.write(b, n) : 0;
}
int32_t port_vbat_mv(void) { return ((int32_t)analogRead(PIN_VBAT) * 18000) / 4095; }   // knob: 0..18 V
int32_t port_temp_dc(void) { return -400 + ((int32_t)analogRead(PIN_TEMP) * 1650) / 4095; }  // -40..125 degC
void port_led(port_led_t l, bool on) { digitalWrite(PIN_LED[l], on ? HIGH : LOW); }
void port_modem_power(bool on) { digitalWrite(PIN_EN, on ? HIGH : LOW); }
void port_modem_pwrkey(bool p) { digitalWrite(PIN_KEY, p ? HIGH : LOW); }
bool port_nvm_read(uint8_t s, void *b, size_t n) { memcpy(b, s_nvm[s], n); return true; }
bool port_nvm_write(uint8_t s, const void *b, size_t n) { memcpy(s_nvm[s], b, n); return true; }
bool port_xflash_erase(uint32_t) { return false; }
bool port_xflash_write(uint32_t, const uint8_t *, size_t) { return false; }
bool port_xflash_read(uint32_t, uint8_t *, size_t) { return false; }
void port_log(const char *l) { Serial.println(l); }
}

void setup()
{
    Serial.begin(115200);
    Lte.begin(115200);
    Gnss.begin(9600);
    analogReadResolution(12);
    pinMode(PIN_CS, OUTPUT); digitalWrite(PIN_CS, HIGH);
    pinMode(PIN_EN, OUTPUT); pinMode(PIN_KEY, OUTPUT);
    for (uint8_t p : PIN_LED) { pinMode(p, OUTPUT); }
    SPI.begin();
    SPI.beginTransaction(SPISettings(4000000, MSBFIRST, SPI_MODE0));
    memset(s_nvm, 0xFF, sizeof s_nvm);
    Serial.println();
    Serial.println("=== Automotive TCU - Wokwi simulation ===   type 'help'");
    if (!mcp2515_init(TCU_CAN_IDS, 6)) { Serial.println("[BSP] MCP2515 not found"); }
    tcu_init();
}

void loop()
{
    static char line[72];
    static uint8_t len;
    static uint32_t t;
    tcu_task();
    if (millis() - t >= 5000) { t = millis(); tcu_console("status"); }
    while (Serial.available()) {
        char c = (char)Serial.read();
        if (c == '\r' || c == '\n') { line[len] = 0; if (len) { tcu_console(line); } len = 0; }
        else if (len < sizeof line - 1) { line[len++] = c; }
    }
}

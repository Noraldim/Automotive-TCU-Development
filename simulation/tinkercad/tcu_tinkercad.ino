/*
 * Automotive TCU demo for Tinkercad Circuits (Arduino Uno R3)
 *
 * Tinkercad has no CAN, LTE or GNSS parts, so this sketch shows the behaviour of the
 * TCU application with parts that Tinkercad does have:
 *
 *   potentiometer 1 (A0)  supply voltage 0..18 V (the real board uses an 11:1 divider)
 *   potentiometer 2 (A1)  vehicle speed 0..200 km/h (stands in for the CAN signal)
 *   TMP36 (A2)            electronics temperature
 *   button 1 (D2)         ignition on/off
 *   button 2 (D3)         press: cut/restore the "CAN bus"; hold 2 s: clear stored faults
 *   button 3 (D4)         cut/restore the "LTE network"
 *   LEDs D8 green status, D9 blue link, D10 red fault
 *   LCD 16x2 (RS 12, E 11, D4 5, D5 6, D6 7, D7 13)
 *
 * The serial monitor (9600 baud) shows the MQTT messages the real TCU would publish.
 * DTC codes and thresholds are those of the full firmware in 04_Embedded_Software; times are shortened.
 */
#include <LiquidCrystal.h>

const byte PIN_VBAT = A0, PIN_SPEED = A1, PIN_TEMP = A2;
const byte PIN_IGN = 2, PIN_CAN = 3, PIN_LTE = 4;
const byte LED_STATUS = 8, LED_LINK = 9, LED_FAULT = 10;

LiquidCrystal lcd(12, 11, 5, 6, 7, 13);

/* ---------- faults ---------- */
struct Dtc {
  const char *code;
  const char *text;
  int8_t counter;       // -100..100, as in the firmware: +100 fails, -100 passes
  bool active;
  bool stored;
};
enum { DTC_VLOW, DTC_VHIGH, DTC_TEMP, DTC_CAN, DTC_LTE, DTC_COUNT };
Dtc dtc[DTC_COUNT] = {
  {"P0562-16", "Supply low", 0, false, false},
  {"P0563-17", "Supply high", 0, false, false},
  {"B1A22-4B", "Over temp", 0, false, false},
  {"U0100-87", "CAN lost", 0, false, false},
  {"U1A13-87", "Cloud lost", 0, false, false},
};

/* ---------- state ---------- */
bool ignition = true, canOk = true, lteOk = true;
int vbat_mv, speed_kmh, temp_c;
unsigned long seq = 0, lastSample = 0, lastPublish = 0, lastLcd = 0, ignOffAt = 0;
byte backlog = 0;                     // messages buffered while offline
bool asleep = false;

/* debounced buttons, wired to GND with the internal pull-up */
struct Button { byte pin; bool last; unsigned long at; bool held; };
Button bIgn = {PIN_IGN, HIGH, 0, false}, bCan = {PIN_CAN, HIGH, 0, false}, bLte = {PIN_LTE, HIGH, 0, false};

// returns 1 on a short press (on release), 2 once when held for 2 s
byte poll(Button &b) {
  bool now = digitalRead(b.pin);
  byte ev = 0;
  if (now != b.last && millis() - b.at > 30) {
    if (now == HIGH && !b.held) ev = 1;
    b.held = false;
    b.last = now;
    b.at = millis();
  } else if (now == LOW && b.last == LOW && !b.held && millis() - b.at > 2000) {
    b.held = true;
    ev = 2;
  }
  return ev;
}

void publishDtc(const Dtc &d) {
  Serial.print(F("tcu/TCUDEM00000000001/dtc {\"c\":\""));
  Serial.print(d.code);
  Serial.print(F("\",\"active\":"));
  Serial.print(d.active ? F("true") : F("false"));
  Serial.print(F(",\"text\":\""));
  Serial.print(d.text);
  Serial.println(F("\"}"));
}

// step: how fast a fault matures at one sample every 100 ms
void monitor(byte i, bool failed, int8_t step) {
  Dtc &d = dtc[i];
  int c = d.counter + (failed ? step : -step);
  d.counter = constrain(c, -100, 100);
  if (d.counter == 100 && !d.active) {
    d.active = d.stored = true;
    publishDtc(d);
  } else if (d.counter == -100 && d.active) {
    d.active = false;                 // stays stored until it is cleared
    publishDtc(d);
  }
}

void clearFaults() {
  for (byte i = 0; i < DTC_COUNT; i++) {
    dtc[i].stored = dtc[i].active = false;
    dtc[i].counter = 0;
  }
  Serial.println(F("UDS 14 FF FF FF -> 54  (faults cleared)"));
}

byte storedCount() {
  byte n = 0;
  for (byte i = 0; i < DTC_COUNT; i++) n += dtc[i].stored;
  return n;
}

void sample() {
  vbat_mv = map(analogRead(PIN_VBAT), 0, 1023, 0, 18000);
  speed_kmh = map(analogRead(PIN_SPEED), 0, 1023, 0, 200);
  long mv = analogRead(PIN_TEMP) * 5000L / 1024;    // TMP36: 500 mV at 0 degC, 10 mV/degC
  temp_c = (int)((mv - 500) / 10);

  monitor(DTC_VLOW, vbat_mv < 9000, 10);            // 2 s from passed to failed
  monitor(DTC_VHIGH, vbat_mv > 16000, 10);
  monitor(DTC_TEMP, temp_c > 105, 10);
  monitor(DTC_CAN, ignition && !canOk, 20);         // 1 s
  monitor(DTC_LTE, !lteOk, 5);                      // 4 s
}

void publishTelemetry() {
  seq++;
  if (!lteOk) {                                     // store and forward
    if (backlog < 200) backlog++;
    Serial.print(F("[offline] buffered "));
    Serial.println(backlog);
    return;
  }
  if (backlog) {
    Serial.print(F("[online] sent "));
    Serial.print(backlog);
    Serial.println(F(" buffered messages"));
    backlog = 0;
  }
  Serial.print(F("tcu/TCUDEM00000000001/telemetry {\"seq\":"));
  Serial.print(seq);
  if (canOk) {                                      // missing signals are left out, never invented
    Serial.print(F(",\"spd\":"));
    Serial.print(speed_kmh);
  }
  Serial.print(F(",\"ign\":"));
  Serial.print(ignition ? 1 : 0);
  Serial.print(F(",\"vbat\":"));
  Serial.print(vbat_mv / 1000.0, 2);
  Serial.print(F(",\"tmp\":"));
  Serial.print(temp_c);
  Serial.print(F(",\"dtc\":"));
  Serial.print(storedCount());
  Serial.println('}');
}

void line(byte row, const char *s) {
  char buf[17];
  snprintf(buf, sizeof buf, "%-16s", s);
  lcd.setCursor(0, row);
  lcd.print(buf);
}

void showLcd() {
  char s[24];
  static byte page = 0;
  if (canOk) snprintf(s, sizeof s, "%3dkm/h %2d.%dV %s", speed_kmh, vbat_mv / 1000, vbat_mv % 1000 / 100, ignition ? "ON" : "--");
  else       snprintf(s, sizeof s, "---km/h %2d.%dV %s", vbat_mv / 1000, vbat_mv % 1000 / 100, ignition ? "ON" : "--");
  line(0, s);
  for (byte k = 0; k < DTC_COUNT; k++) {            // rotate through stored faults
    page = (page + 1) % DTC_COUNT;
    if (dtc[page].stored) {
      snprintf(s, sizeof s, "%c%s", dtc[page].active ? '!' : ' ', dtc[page].code);
      line(1, s);
      return;
    }
  }
  snprintf(s, sizeof s, "%s %dC no fault", lteOk ? "LTE" : "---", temp_c);
  line(1, s);
}

void setup() {
  Serial.begin(9600);
  lcd.begin(16, 2);
  pinMode(PIN_IGN, INPUT_PULLUP);
  pinMode(PIN_CAN, INPUT_PULLUP);
  pinMode(PIN_LTE, INPUT_PULLUP);
  pinMode(LED_STATUS, OUTPUT);
  pinMode(LED_LINK, OUTPUT);
  pinMode(LED_FAULT, OUTPUT);
  line(0, "Automotive TCU");
  line(1, "starting...");
  Serial.println(F("tcu/TCUDEM00000000001/status {\"state\":\"online\",\"hw\":\"TINKERCAD\"}"));
}

void loop() {
  unsigned long now = millis();

  if (poll(bIgn) == 1) {
    ignition = !ignition;
    ignOffAt = now;
    Serial.println(ignition ? F("ignition on") : F("ignition off"));
    if (ignition && asleep) {
      asleep = false;
      Serial.println(F("tcu/TCUDEM00000000001/status {\"state\":\"online\"}"));
    }
  }
  byte c = poll(bCan);
  if (c == 1) { canOk = !canOk; Serial.println(canOk ? F("CAN restored") : F("CAN cut")); }
  if (c == 2) clearFaults();
  if (poll(bLte) == 1) { lteOk = !lteOk; Serial.println(lteOk ? F("LTE restored") : F("LTE cut")); }

  // 15 s after ignition off the TCU sleeps (120 s in the full firmware)
  if (!ignition && !asleep && now - ignOffAt > 15000UL) {
    asleep = true;
    Serial.println(F("tcu/TCUDEM00000000001/status {\"state\":\"sleep\"}"));
    lcd.clear();
    line(0, "sleep");
  }
  if (asleep) {
    digitalWrite(LED_STATUS, now % 4000 < 60);
    digitalWrite(LED_LINK, LOW);
    digitalWrite(LED_FAULT, LOW);
    return;
  }

  if (now - lastSample >= 100) { lastSample = now; sample(); }
  if (now - lastPublish >= (ignition ? 2000UL : 5000UL)) { lastPublish = now; publishTelemetry(); }
  if (now - lastLcd >= 700) { lastLcd = now; showLcd(); }

  bool any = false;
  for (byte i = 0; i < DTC_COUNT; i++) any |= dtc[i].active;
  digitalWrite(LED_STATUS, now % 1000 < 500);
  digitalWrite(LED_LINK, lteOk ? HIGH : (now % 400 < 200));
  digitalWrite(LED_FAULT, any ? HIGH : (storedCount() ? (now % 1000 < 100) : LOW));
}

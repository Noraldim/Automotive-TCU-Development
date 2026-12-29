# Run the TCU demo in Tinkercad Circuits

Tinkercad cannot import circuit files and has no CAN, LTE or GNSS parts. This version shows the behaviour of the TCU with parts it does have. You build the circuit once (about 10 minutes) and paste the code.

## Parts

Arduino Uno R3, breadboard, LCD 16x2, potentiometer 10 kOhm (3x), temperature sensor TMP36, pushbutton (3x), LED green/blue/red, resistor 220 Ohm (4x).

## Wiring

| Part | Pin | Connect to |
|---|---|---|
| Potentiometer 1 "supply" | left / middle / right | GND / **A0** / 5V |
| Potentiometer 2 "speed" | left / middle / right | GND / **A1** / 5V |
| TMP36 (flat side towards you) | left / middle / right | 5V / **A2** / GND |
| Button 1 "ignition" | one side / other side | **D2** / GND |
| Button 2 "CAN" | one side / other side | **D3** / GND |
| Button 3 "LTE" | one side / other side | **D4** / GND |
| LED green, blue, red | anode (+) | **D8**, **D9**, **D10** |
| LED green, blue, red | cathode (-) through 220 Ohm each | GND |
| LCD | GND, RW, LED cathode | GND |
| LCD | VCC | 5V |
| LCD | LED anode through 220 Ohm | 5V |
| LCD | V0 | middle of potentiometer 3 (ends to GND and 5V) |
| LCD | RS / E | **D12** / **D11** |
| LCD | DB4 / DB5 / DB6 / DB7 | **D5** / **D6** / **D7** / **D13** |

The buttons need no resistors: the sketch uses the internal pull-ups. Use two diagonal legs of each button.

## Code

1. In Tinkercad open **Code**, change **Blocks** to **Text**, and delete the example.
2. Paste the content of [`tcu_tinkercad.ino`](tcu_tinkercad.ino).
3. Start the simulation and open the **Serial Monitor**. It shows the messages the real TCU sends by MQTT.

Turn potentiometer 1 to about three quarters first (13 to 14 V).

## Try this

| Do | See |
|---|---|
| Turn "supply" below 9 V for 2 s | Red LED, `P0562-16` on the LCD and in the serial monitor |
| Turn "supply" above 16 V for 2 s | `P0563-17` |
| Press "CAN" | Speed becomes `---`, after 1 s `U0100-87` |
| Press "CAN" again | The fault stays stored: the red LED only flashes |
| Hold "CAN" for 2 s | Fault memory is cleared |
| Press "LTE", wait, press again | Blue LED blinks, messages are buffered, then sent |
| Press "ignition", wait 15 s | The TCU goes to sleep; press again to wake it |


# Run the TCU in Wokwi

The project runs the real firmware core on an STM32 Blue Pill. Wokwi has no CAN bus, GNSS or LTE parts, so three custom chips provide them:

| Chip | Simulates | Sliders |
|---|---|---|
| MCP2515 + vehicle | CAN controller with a car on the bus | speed, engine speed, coolant, ignition, fault |
| GNSS receiver | NMEA output | speed, heading, signal |
| SIM7600 LTE + cloud | AT commands, network and broker | network, SIM card, signal quality, cloud command |

## In the browser

1. Open <https://wokwi.com/projects/new/st-bluepill> (sketch project, not PlatformIO).
2. Replace the content of `sketch.ino` and `diagram.json` with the files from this folder.
3. Use the arrow next to the file tabs and choose **Upload file(s)**. Upload `tcu_core.c`, `tcu_core.h`, and from `chips/` the three `.chip.c` and the three `.chip.json` files.
4. Press start. The first build takes a while.

Do not upload the `.wasm` files or `wokwi-api.h`: the browser builds the chips itself.

## In VS Code

1. Install the extensions **Wokwi Simulator** and **PlatformIO IDE**. Wokwi asks for a licence once: **F1 > Wokwi: Request a New License**.
2. Open this folder (`simulation/wokwi`) as the workspace.
3. Build with `pio run`.
4. Press **F1 > Wokwi: Start Simulator**. The chips are already compiled (`chips/*.wasm`).

## Try this

Click a chip while the simulation runs to see its sliders. The serial monitor (115200 baud) shows what the TCU does.

| Do | See |
|---|---|
| Wait about 15 s | TCU registers in the network, blue LED on, telemetry every 5 s |
| MCP2515: fault = 1 | `U0100-87`, engine values disappear from the telemetry |
| MCP2515: fault = 3 | `U0401-81`, wrong checksum detected |
| MCP2515: fault = 4 | `U0073-88`, bus off; recovers when set back to 0 |
| GNSS: signal = 0 | `B1A01-87` after about 5 s |
| SIM7600: network = 0, later 1 | Telemetry is buffered, then sent with `"buf":true` |
| SIM7600: command = 2 | Remote diagnostics: the TCU answers with its fault codes |
| Supply slider below 9 V | `P0562-16` |
| MCP2515: ignition = 0, wait | TCU goes to sleep; ignition = 2 wakes it |

## Differences to the target hardware

Classic CAN through an MCP2515 instead of FDCAN, no OTA update (64 KB flash), smaller telemetry buffer. `tcu_core.c` is generated from `04_Embedded_Software` by `make wokwi`; do not edit it.

Verified: the firmware builds for the Blue Pill (38.7 KB flash, 11.3 KB RAM), and the same code with the same chip sources passes 12 tests on a PC (`04_Embedded_Software/Tests/test_wokwi.py`). It was not run on wokwi.com itself.

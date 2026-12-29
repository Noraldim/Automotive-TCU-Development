<div align="center">

# Automotive Telematics Control Unit (TCU)

**A connectivity ECU from requirement to validation: hardware, firmware, cloud and quality documents.**

![Tests](https://img.shields.io/badge/automated_tests-90_passed-2ea043)
![Coverage](https://img.shields.io/badge/line_coverage-98_%25-2ea043)
![Schematic](https://img.shields.io/badge/ERC-0_errors-2ea043)
![Board](https://img.shields.io/badge/PCB-fully_routed-2ea043)
![Hardware](https://img.shields.io/badge/hardware_tests-planned-lightgrey)

<img src="docs/images/pcb.png" width="760" alt="Rendering of the TCU circuit board">

</div>

The TCU is supplied by the 12 V network of a car. It reads vehicle signals from CAN, finds its position with GNSS, and sends both to a cloud server over LTE. A dashboard shows the vehicle live. The TCU detects faults, stores them as trouble codes, and supports remote diagnostics and software updates over the air.

## See it run in two minutes

You need Linux or WSL with Python 3.10+, CMake and GCC.

```bash
make venv
. .venv/bin/activate
make demo
```

Open <http://127.0.0.1:8000>. A simulated car drives through a city; the real firmware, a real MQTT broker, the backend and the dashboard run on your computer. After 60 s the engine control unit fails, after 120 s the mobile network. Watch how the TCU reports it, buffers its data and recovers.

<img src="docs/images/dashboard.png" width="860" alt="Dashboard with speed, supply voltage, route, fault memory, remote diagnostics and events">

## Open it in your tools

| Tool | What you get | Guide |
|---|---|---|
| **Wokwi** | The firmware on an STM32 with simulated CAN, GNSS and LTE chips. Sliders inject faults | [simulation/wokwi](simulation/wokwi/README.md) |
| **EasyEDA Pro** | Schematic and 4-layer board, imported from a KiCad archive | [simulation/easyeda](simulation/easyeda/README.md) |
| **Tinkercad Circuits** | A demo of the TCU behaviour on an Arduino Uno. You wire it by a table and paste the code, because Tinkercad cannot import circuits | [simulation/tinkercad](simulation/tinkercad/README.md) |
| **KiCad 9** | The original project | `03_Electronic_Design/KiCad/tcu.kicad_pro` |

## How it works

<img src="docs/images/block_diagram.png" width="900" alt="Block diagram: vehicle, protection, converters, microcontroller, radio modules and cloud">

| Area | Implementation |
|---|---|
| Controller | STM32G431RB, boot loader and application, watchdog, sleep mode |
| CAN | 500 kbit/s, MCP2562FD, checksum and counter check, timeout supervision, bus-off recovery |
| GNSS | MAX-M10S, NMEA decoder, no position without a valid fix |
| LTE | SIM7600, AT commands, MQTT with last will, HTTP, 10 min buffer without network |
| Diagnostics | UDS over ISO-TP, 19 trouble codes with freeze frames, on CAN and from the cloud |
| Update | Signed images, hash check, installation only when parked, rollback, safe against power loss |
| Power | 9 to 16 V, load dump and reverse-polarity protection, 3.8 V / 3 A, 5 V and 3.3 V rails |
| Cloud | FastAPI, SQLite, live dashboard, MQTT, optional HTTP(S) ingest |

## What is proven, and what is not

No board has been built yet. This table separates results from plans.

| Item | State | Evidence |
|---|---|---|
| Firmware logic | **Tested**: 55 tests, 98 % line and 79 % branch coverage, also with memory and undefined-behaviour checks | [Test report](07_DVPR/Test_Reports/SIL_Test_Report.pdf) |
| Cloud and complete chain | **Tested**: 23 tests, one of them with a real broker | same report |
| Wokwi project | **Tested on a PC** with the same chip code: 12 tests. Compiled for the Blue Pill. Not run on wokwi.com | same report |
| Firmware for STM32G431 | **Compiled**, never run on a real chip | `make firmware` |
| Schematic | **Checked**: ERC without messages, netlist compared pin by pin | [ERC](03_Electronic_Design/Schematics/ERC_Report.txt) |
| Circuit board | **Checked**: 0 open connections, 0 spacing errors, 1 harmless library warning (J5) | [DRC](03_Electronic_Design/PCB/DRC_Report.txt) |
| Electrical values | **Calculated**, not measured. One check fails in the worst case: the 3.3 V regulator at 85 °C | [Calculations](03_Electronic_Design/Electrical_Calculations.xlsx) |
| Hardware, climate, vibration, EMC | **Planned**: 20 tests | [DVP&R](07_DVPR/TCU_DVPR.xlsx) |

Of 45 requirements, 28 are verified in simulation, 8 also need a hardware test, and 9 can only be tested with hardware.

## Documents

| Folder | Content |
|---|---|
| `01_Requirements` | [System requirements](01_Requirements/System_Requirements.xlsx) with traceability matrix, [interfaces](01_Requirements/Interface_Requirements.xlsx) with CAN matrix |
| `02_System_Architecture` | [Block diagram](02_System_Architecture/Block_Diagram.pdf), [architecture](02_System_Architecture/System_Architecture.pdf) |
| `03_Electronic_Design` | [Schematic](03_Electronic_Design/Schematics/TCU_Schematic.pdf), KiCad project, [Gerber files](03_Electronic_Design/PCB/TCU_Gerbers.zip), [BOM](03_Electronic_Design/BOM.xlsx), [component selection](03_Electronic_Design/Component_Selection.xlsx), [calculations](03_Electronic_Design/Electrical_Calculations.xlsx) |
| `04_Embedded_Software` | Firmware in C, boot loader, tests |
| `05_Cloud_Platform` | Backend, database schema, dashboard, Docker files |
| `06_DFMEA` | [Design FMEA](06_DFMEA/TCU_DFMEA.xlsx) with 30 entries (AIAG & VDA action priority) |
| `07_DVPR` | [Test plan and results](07_DVPR/TCU_DVPR.xlsx), test report |
| `08_Validation` | Test data, [measurement record to fill in](08_Validation/Measurements/Measurement_Record.xlsx), [failure analysis](08_Validation/Failure_Analysis/Failure_Analysis_Report.pdf) of seven real defects |
| `docs` | [Development log](docs/DEVELOPMENT_LOG.md): the whole process step by step |

## Commands

| Command | Does |
|---|---|
| `make test` | Runs all 90 tests (about 30 s) |
| `make demo` | Starts the live demo |
| `make sanitize`, `make coverage` | Memory checks, coverage |
| `make firmware` | Builds application and boot loader for the Nucleo-G431RB (PlatformIO) |
| `make wokwi` | Updates the Wokwi project from the firmware sources |
| `make evidence docs` | Runs the tests and writes all documents again (LibreOffice) |
| `tools/kicad/build_board.sh`, `tools/kicad/export.sh` | Rebuilds schematic, board and production files from `tools/kicad/design.py` (KiCad 9) |

The backend with Docker: `cd 05_Cloud_Platform && docker compose up --build`. The container files were written but not run here.

## Connect real hardware

The pins are the same on the Nucleo-G431RB and on the board.

| Function | Pins | Connect to |
|---|---|---|
| CAN | PA11 RX, PA12 TX, PA8 standby | MCP2562FD |
| LTE | PA9 TX, PA10 RX, PC6 supply, PC7 power key | SIM7600 |
| GNSS | PB10 TX, PB11 RX, PC3 supply | Any receiver with NMEA at 9600 baud |
| Update flash | PB12 to PB15 | W25Q16 |
| Console | PA2, PA3 | USB of the Nucleo, 115200 baud |

Set broker, APN and VIN as build flags, for example `-DTCU_MQTT_URI='"tcp://broker:1883"'`. See `04_Embedded_Software/Common/tcu_config.h`.

## Before you order

- Compare every part number, pinout and footprint with the current data sheets. The values were taken from memory and spot-checked online.
- Check that the pinout of your SIM7600 carrier board matches J3.
- Let the manufacturer calculate the antenna trace (0.35 mm) for 50 Ω with their layer stack.

## Before you use it in a car

This is a demonstration, not a released product. Do not connect it to a vehicle on public roads. The update key `demo-ota-key-change-me` is public, and MQTT runs without encryption. The [architecture document](02_System_Architecture/System_Architecture.pdf), chapter 6, lists what must change.

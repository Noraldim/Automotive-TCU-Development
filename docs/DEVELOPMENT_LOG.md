# Development log

How the TCU was developed, in the order of the V-model. Each step names its result and what was learned.

| Step | Result | Decisions and lessons |
|---|---|---|
| 1. Requirements | 45 system requirements, 12 interfaces | Every requirement has at least one test. A missing signal is never replaced by a default value |
| 2. Architecture | Block diagram, software layers | All hardware access goes through one header. So the same source runs on the target, in Wokwi and on the PC |
| 3. Firmware | CAN, GNSS, LTE, diagnostics, OTA | One loop, no waiting, no dynamic memory. Tests first ran with 7 failures, 5 defects were in the firmware (FA-001 to FA-005) |
| 4. Target port | STM32G431: application 37 KB, boot loader 10 KB | CAN moved away from PB8 because this pin is also BOOT0 |
| 5. Wokwi | Three custom chips, Blue Pill port | Arduino core 3.x renamed the serial class; the sketch supports both |
| 6. Schematic | 4 sheets, 0 ERC messages | Generated from one design file. The netlist is compared pin by pin with that file |
| 7. PCB | 4 layers, fully routed | First antenna trace was 19 mm around the receiver; turned the receiver, now 10.7 mm without vias. The autorouter could not connect the planes; a script does this first |
| 8. Calculation | Power, drops, thermal, protection, sleep current | Found that the surge suppressor would not survive a load dump (FA-006). The 3.3 V regulator needs a temperature measurement |
| 9. Cloud | Backend, database, dashboard | The end-to-end run found a wrong field name that the unit tests did not show (FA-007) |
| 10. DFMEA | 30 entries | Highest open risk: the shared demo key for updates |
| 11. Verification | 42 tests passed in simulation, 20 planned with hardware | The DVP&R takes its results directly from the test run |

## Next steps

1. Build the prototype on the Nucleo-G431RB with a MCP2562FD board, SIM7600 and GNSS module, and run HW-06, HW-08 and HW-09.
2. Check the board against the current data sheets, order five pieces, and measure M-01 to M-19.
3. Do the tests HW-01 to HW-13, then ENV and EMC. Enter the results in the DVP&R and repeat the DFMEA rating.
4. Replace the demo key by an asymmetric signature and use TLS.

# Open the TCU in EasyEDA

Use **EasyEDA Pro** (<https://pro.easyeda.com>, free). EasyEDA Standard does not read KiCad 9 files reliably.

1. Open EasyEDA Pro and choose **File > Import > KiCad**.
2. Select `TCU_KiCad_for_EasyEDA_Pro.zip` from this folder. It holds the schematic, the PCB, and the symbol and footprint libraries. EasyEDA asks for KiCad projects below version 10; this one is version 9.
3. Choose to import the document together with the libraries, and save it as a new project.
4. On the PCB, rebuild the copper areas (**Tools > Copper Area > Rebuild All**), then run **Design > Check DRC**.

## Check after the import

| Item | Expected |
|---|---|
| Schematic | 5 pages: overview, power supply, microcontroller and flash, CAN interface, LTE modem and GNSS |
| Components on the PCB | 114, including 6 test points and 4 mounting holes |
| Board | 95 x 62 mm, 4 layers: signal, GND, 3.3 V, signal |
| Inner layers | Layer 2 is a full GND plane, layer 3 a full +3V3 plane |



## Order without importing

`03_Electronic_Design/PCB/TCU_Gerbers.zip` can be uploaded to a manufacturer directly. To view it, use the EasyEDA or JLCPCB Gerber viewer. Read "Before you order" in the [main README](../../README.md) first.

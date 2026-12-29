"""TCU hardware revision A1: the single source for schematic, PCB and BOM.

Every part: reference, library symbol, value, footprint, sheet, schematic position
(2.54 mm grid units), rotation, pin -> net, PCB position (mm, rotation) and BOM data.
"""
import dataclasses

R0603, C0603 = "Resistor_SMD:R_0603_1608Metric", "Capacitor_SMD:C_0603_1608Metric"
C0402, C0805, C1210 = "Capacitor_SMD:C_0402_1005Metric", "Capacitor_SMD:C_0805_2012Metric", "Capacitor_SMD:C_1210_3225Metric"

SHEETS = {
    "power": ("Power supply", "A3"), "mcu": ("Microcontroller and flash", "A3"),
    "can": ("CAN interface", "A4"), "radio": ("LTE modem and GNSS", "A3"),
}


@dataclasses.dataclass
class Part:
    ref: str
    lib: str
    value: str
    fp: str
    sheet: str
    at: tuple
    rot: int
    nets: dict
    pcb: tuple = None           # x, y, rotation, side
    mfr: str = ""
    mpn: str = ""
    desc: str = ""
    alt: str = ""
    aec: str = ""               # AEC qualification of the listed part
    dnp: bool = False


PARTS = []


def P(*a, **k):
    PARTS.append(Part(*a, **k))


def R(ref, val, sheet, at, rot, a, b, pcb, mpn=None, desc=None, fp=R0603, alt=""):
    P(ref, "Device:R", val, fp, sheet, at, rot, {"1": a, "2": b}, pcb, "Yageo" if not mpn else "Vishay",
      mpn or f"AC0603FR-07{val.replace('.', 'K') if 'k' in val and '.' in val else val.upper() + ('R' if val.isdigit() else '')}L".replace("KK", "K").replace("kL", "L").replace("k", ""),
      desc or f"Resistor {val} 1 % 0603", alt or "Vishay CRCW0603 series", "AEC-Q200")


def C(ref, val, sheet, at, rot, a, b, pcb, mfr, mpn, desc, fp=C0603, lib="Device:C", alt="TDK CGA series", aec="AEC-Q200"):
    P(ref, lib, val, fp, sheet, at, rot, {"1": a, "2": b}, pcb, mfr, mpn, desc, alt, aec)


C100N = ("Murata", "GCM188R71H104KA57D", "Ceramic 100 nF 50 V X7R 0603")

# ================================================================== POWER
P("J1", "Connector_Generic:Conn_02x04_Top_Bottom", "12V + CAN", "Connector_Molex:Molex_Micro-Fit_3.0_43045-0812_2x04_P3.00mm_Vertical",
  "power", (16, 22), 0, {"1": "VIN_12V", "2": "VIN_12V", "3": None, "4": "CANH_EXT", "5": "GND", "6": "GND", "7": "GND", "8": "CANL_EXT"},
  (7, 24, 90, "F"), "Molex", "43045-0812", "Micro-Fit 3.0 header 2x4, vertical", "Molex 43045-0800 (right angle)", "USCAR-2 mating family")
P("F1", "Device:Fuse", "3A", "Fuse:Fuse_1206_3216Metric", "power", (32, 15), 90, {"1": "VIN_12V", "2": "VIN_F"},
  (18, 9, 0, "F"), "Littelfuse", "0467003.NR", "Fuse 3 A fast 1206", "Bourns SF-1206F300", "-")
P("D1", "Device:D_TVS", "SMCJ33CA", "Diode_SMD:D_SMC", "power", (40, 19), 90, {"1": "GND", "2": "VIN_F"},
  (20, 15.5, 180, "F"), "Littelfuse", "SMCJ33CA", "TVS bidirectional 33 V, 1500 W, breakdown 36.7 V min, clamps at 53.3 V", "ST SMCJ33CA-TR", "variant SZSMCJ / TPSMC is AEC-Q101")
P("Q1", "Transistor_FET:Q_PMOS_GDS", "SQD40P10-40L", "Package_TO_SOT_SMD:TO-252-2", "power", (50, 16), 90,
  {"1": "PGATE", "2": "VIN_F", "3": "VPROT"}, (30, 10, 180, "F"), "Vishay", "SQD40P10-40L_GE3", "P-MOSFET 100 V 38 A 40 mOhm, reverse-polarity protection", "Infineon SPD15P10PL G", "AEC-Q101")
P("D2", "Device:D_Zener", "12V", "Diode_SMD:D_SOD-123", "power", (59, 20), 270, {"1": "VPROT", "2": "PGATE"},
  (30.5, 18, 0, "F"), "Diodes Inc.", "BZT52C12-7-F", "Zener 12 V 500 mW, gate protection", "onsemi MMSZ12T1G", "AEC-Q101 (Q suffix)")
R("R1", "100k", "power", (50, 28), 0, "PGATE", "GND", (26.5, 18.5, 0, "F"))
C("C1", "100uF/63V", "power", (67, 19), 0, "VPROT", "GND", (42, 9.5, 270, "F"), "Panasonic", "EEE-FK1J101P", "Aluminium electrolytic 100 uF 63 V", "Capacitor_SMD:CP_Elec_10x10.5", "Device:C_Polarized", "Nichicon UCD1J101MNL1GS")
P("FB1", "Device:FerriteBead", "120R/6A", "Inductor_SMD:L_1206_3216Metric", "power", (76, 15), 90, {"1": "VPROT", "2": "VSW_IN"},
  (50.5, 6, 0, "F"), "Murata", "BLM31SN500SN1L", "Ferrite bead, EMC input filter", "Wuerth 742792150", "AEC-Q200")
C("C2", "4.7uF/100V", "power", (84, 19), 0, "VSW_IN", "GND", (57, 6, 90, "F"), "Murata", "GCM32DC72A475KE02L", "Ceramic 4.7 uF 100 V X7S 1210", C1210)
C("C3", "4.7uF/100V", "power", (92, 19), 0, "VSW_IN", "GND", (61, 6, 90, "F"), "Murata", "GCM32DC72A475KE02L", "Ceramic 4.7 uF 100 V X7S 1210", C1210)
C("C4", "100nF/100V", "power", (100, 19), 0, "VSW_IN", "GND", (64.2, 6.5, 90, "F"), "Murata", "GCJ188R72A104KA01D", "Ceramic 100 nF 100 V X7R 0603")
# modem buck
P("U1", "Regulator_Switching:TPS54360DDA", "TPS54360B-Q1", "Package_SO:TI_SO-PowerPAD-8_ThermalVias", "power", (30, 50), 0,
  {"1": "BOOT1", "2": "VSW_IN", "3": "MDM_EN", "4": "RT1", "5": "FB1V", "6": "COMP1", "7": "GND", "8": "SW1", "9": "GND"},
  (70, 9, 0, "F"), "Texas Instruments", "TPS54360BQDDARQ1", "Buck converter 60 V 3.5 A for the modem rail", "TI LMR14030-Q1", "AEC-Q100 grade 1")
R("R2", "100k", "power", (14, 56), 0, "MDM_EN", "GND", (62.5, 12.8, 0, "F"))
R("R3", "196k", "power", (22, 56), 0, "RT1", "GND", (66, 14.6, 0, "F"), desc="Resistor 196 k 1 % 0603, fsw = 500 kHz")
C("C5", "100nF", "power", (39, 48), 90, "BOOT1", "SW1", (74.5, 5, 0, "F"), *C100N)
P("D3", "Device:D_Schottky", "B560C", "Diode_SMD:D_SMC", "power", (45, 53), 270, {"1": "SW1", "2": "GND"},
  (81.3, 6, 0, "F"), "Diodes Inc.", "B560CQ-13-F", "Schottky 60 V 5 A SMC", "onsemi MBRS560T3G", "AEC-Q101")
P("L1", "Device:L", "10uH", "Inductor_SMD:L_Coilcraft_XAL6060-XXX", "power", (52, 50), 90, {"1": "SW1", "2": "VMODEM"},
  (80, 14, 0, "F"), "Coilcraft", "XAL6060-103MEC", "Power inductor 10 uH", "Vishay IHLP-2525EZ-01 10 uH", "AEC-Q200")
R("R4", "38.3k", "power", (59, 53), 0, "VMODEM", "FB1V", (72.5, 14.6, 0, "F"), desc="Resistor 38.3 k 1 % 0603, feedback")
R("R5", "10.2k", "power", (59, 59), 0, "FB1V", "GND", (72.5, 16.4, 180, "F"), desc="Resistor 10.2 k 1 % 0603, feedback")
R("R6", "14k", "power", (38, 63), 0, "COMP1", "COMP1Z", (72.5, 18.2, 0, "F"), desc="Resistor 14 k 1 % 0603, loop compensation")
C("C6", "47nF", "power", (38, 69), 0, "COMP1Z", "GND", (72.5, 20, 0, "F"), "Murata", "GCM188R71H473KA55D", "Ceramic 47 nF 50 V X7R 0603, compensation")
C("C7", "470pF", "power", (30, 63), 0, "COMP1", "GND", (66, 16.4, 0, "F"), "Murata", "GCM1885C1H471JA16D", "Ceramic 470 pF 50 V C0G 0603, compensation")
C("C8", "47uF/10V", "power", (68, 53), 0, "VMODEM", "GND", (77, 21, 270, "F"), "Murata", "GRT32ER71A476KE13L", "Ceramic 47 uF 10 V X7R 1210", C1210)
C("C9", "47uF/10V", "power", (77, 53), 0, "VMODEM", "GND", (81, 21, 270, "F"), "Murata", "GRT32ER71A476KE13L", "Ceramic 47 uF 10 V X7R 1210", C1210)
C("C10", "330uF/6.3V", "power", (86, 53), 0, "VMODEM", "GND", (79, 27, 180, "F"), "KEMET", "T598D337M006ATE040", "Polymer tantalum 330 uF 6.3 V 40 mOhm", "Capacitor_Tantalum_SMD:CP_EIA-7343-31_Kemet-D", "Device:C_Polarized", "Panasonic 6TPE330MAP")
# always-on 5 V buck
P("U2", "Regulator_Switching:LMR16006YQ", "LMR16006Y-Q1", "Package_TO_SOT_SMD:SOT-23-6", "power", (114, 50), 0,
  {"5": "VSW_IN", "4": "VSW_IN", "2": "GND", "1": "BOOT2", "6": "SW2", "3": "FB5"}, (52, 14.5, 0, "F"), "Texas Instruments",
  "LMR16006YQDDCRQ1", "Buck converter 60 V 0.6 A 2.1 MHz, 28 uA quiescent current", "TI LMR14006Y", "AEC-Q100 grade 1")
C("C11", "2.2uF/100V", "power", (100, 53), 0, "VSW_IN", "GND", (53, 10.3, 180, "F"), "Murata", "GCM32ER72A225KA35L", "Ceramic 2.2 uF 100 V X7R 1210", C1210)
C("C12", "100nF", "power", (124, 48), 90, "BOOT2", "SW2", (48.4, 13, 90, "F"), *C100N)
P("D4", "Device:D_Schottky", "B160", "Diode_SMD:D_SMA", "power", (129, 53), 270, {"1": "SW2", "2": "GND"},
  (58.5, 14.5, 270, "F"), "Diodes Inc.", "B160Q-13-F", "Schottky 60 V 1 A SMA", "Vishay SS16", "AEC-Q101")
P("L2", "Device:L", "10uH", "Inductor_SMD:L_Vishay_IHLP-1616", "power", (135, 50), 90, {"1": "SW2", "2": "+5V"},
  (53, 19.5, 0, "F"), "Vishay", "IHLP1616BZER100M11", "Power inductor 10 uH 4x4 mm", "Coilcraft XFL4020-103", "AEC-Q200 (5A suffix)")
R("R7", "54.9k", "power", (141, 53), 0, "+5V", "FB5", (47.5, 17, 270, "F"), desc="Resistor 54.9 k 1 % 0603, feedback")
R("R8", "10k", "power", (141, 59), 0, "FB5", "GND", (45.7, 17, 90, "F"))
C("C13", "22uF/16V", "power", (149, 53), 0, "+5V", "GND", (58, 20.5, 270, "F"), "Murata", "GCM32ER71C226KE19L", "Ceramic 22 uF 16 V X7R 1210", C1210)
# 3.3 V
P("U3", "Regulator_Linear:TLV75533PDBV", "TLV755-Q1 3.3V", "Package_TO_SOT_SMD:SOT-23-5", "power", (30, 88), 0,
  {"1": "+5V", "2": "GND", "3": "+5V", "4": None, "5": "+3V3"}, (52, 26, 0, "F"), "Texas Instruments", "TLV75533PDBVR", "LDO 3.3 V 500 mA, 25 uA quiescent current", "TI TLV76733-Q1", "industrial; Q1 alternative listed")
C("C14", "1uF", "power", (20, 90), 0, "+5V", "GND", (48, 25.7, 90, "F"), "Murata", "GCM188R71C105KA64D", "Ceramic 1 uF 16 V X7R 0603")
C("C15", "10uF", "power", (38, 90), 0, "+3V3", "GND", (56, 26, 270, "F"), "Murata", "GCM21BR71A106KE22L", "Ceramic 10 uF 10 V X7R 0805", C0805)
P("U4", "Power_Management:TPS22917DBV", "TPS22917", "Package_TO_SOT_SMD:SOT-23-6", "power", (62, 88), 0,
  {"1": "+3V3", "2": "GND", "3": "GNSS_EN", "4": None, "5": "GNSS_QOD", "6": "VCC_GNSS"}, (61, 26, 0, "F"), "Texas Instruments", "TPS22917DBVR", "Load switch 2 A for the GNSS receiver", "TI TPS22918-Q1", "industrial; Q1 alternative listed")
R("R9", "100k", "power", (54, 92), 0, "GNSS_EN", "GND", (61, 29, 180, "F"))
R("R28", "100", "power", (72, 90), 0, "VCC_GNSS", "GNSS_QOD", (64.5, 25, 270, "F"), desc="Resistor 100 Ohm 1 % 0603, output discharge")
# supply sense
R("R10", "100k", "power", (88, 86), 0, "VPROT", "VBAT_SENSE", (37, 17, 180, "F"))
R("R11", "10k", "power", (88, 92), 0, "VBAT_SENSE", "GND", (37, 18.8, 0, "F"))
C("C16", "100nF", "power", (96, 92), 0, "VBAT_SENSE", "GND", (37, 20.6, 0, "F"), *C100N)
for i, (net, x, pos) in enumerate([("VPROT", 108, (34, 4.4)), ("+5V", 114, (62.3, 20.5)), ("+3V3", 120, (57, 30)), ("VMODEM", 126, (86.5, 19)), ("GND", 132, (86.5, 23))], 1):
    P(f"TP{i}", "Connector:TestPoint", net, "TestPoint:TestPoint_Pad_D1.5mm", "power", (x, 88), 0, {"1": net}, (*pos, 0, "F"), desc="Test pad 1.5 mm")

# ==================================================================== MCU
MCU = {"28": "+3V3A", "7": "NRST", "5": "HSE_IN", "6": "HSE_OUT", "8": "LED_STATUS", "9": "LED_LINK", "10": "LED_FAULT", "11": "GNSS_EN",
       "38": "MDM_EN", "39": "MDM_KEY", "1": "+3V3", "16": "+3V3", "32": "+3V3", "48": "+3V3", "64": "+3V3", "15": "GND", "31": "GND", "47": "GND",
       "63": "GND", "27": "GND", "29": "+3V3A", "12": "VBAT_SENSE", "13": "NTC", "14": "CON_TX", "17": "CON_RX", "42": "CAN_STBY", "43": "LTE_TXD",
       "44": "LTE_RXD", "45": "CAN_RXD", "46": "CAN_TXD", "49": "SWDIO", "50": "SWCLK", "61": "BOOT0", "30": "GNSS_RXD", "33": "GNSS_TXD",
       "34": "FL_CS", "35": "FL_SCK", "36": "FL_MISO", "37": "FL_MOSI"}
P("U5", "MCU_ST_STM32G4:STM32G431RBTx", "STM32G431RBT6", "Package_QFP:LQFP-64_10x10mm_P0.5mm", "mcu", (62, 50), 0,
  {str(i): MCU.get(str(i)) for i in range(1, 65)}, (38, 40, 0, "F"), "STMicroelectronics", "STM32G431RBT6", "Cortex-M4F 170 MHz, 128 KB flash, FDCAN", "STM32G474RET6 (512 KB, pin compatible)", "industrial, -40..85 degC; T3 suffix 125 degC")
for i, (x, pos) in enumerate([(92, (29.5, 34, 90)), (98, (33.5, 48.5, 0)), (104, (46.5, 46, 270)), (110, (46.8, 33, 90)), (116, (41.8, 31, 180))]):
    C(f"C{20 + i}", "100nF", "mcu", (x, 18), 0, "+3V3", "GND", (*pos, "F"), *C100N)
C("C25", "10uF", "mcu", (122, 18), 0, "+3V3", "GND", (49.5, 33.5, 90, "F"), "Murata", "GCM21BR71A106KE22L", "Ceramic 10 uF 10 V X7R 0805", C0805)
P("FB2", "Device:FerriteBead", "600R", "Inductor_SMD:L_0603_1608Metric", "mcu", (131, 15), 90, {"1": "+3V3", "2": "+3V3A"},
  (46, 49.7, 0, "F"), "Murata", "BLM18AG601SN1D", "Ferrite bead 600 Ohm 0603, analogue supply", "TDK MPZ1608 series", "AEC-Q200 (SZ variant)")
C("C26", "1uF", "mcu", (138, 18), 0, "+3V3A", "GND", (42.8, 49.7, 180, "F"), "Murata", "GCM188R71C105KA64D", "Ceramic 1 uF 16 V X7R 0603")
C("C27", "100nF", "mcu", (145, 18), 0, "+3V3A", "GND", (39.4, 49.7, 180, "F"), *C100N)
P("Y1", "Device:Crystal_GND24", "24MHz", "Crystal:Crystal_SMD_3225-4Pin_3.2x2.5mm", "mcu", (26, 44), 0,
  {"1": "HSE_IN", "2": "GND", "3": "HSE_OUT", "4": "GND"}, (25, 38.4, 270, "F"), "NDK", "NX3225GA-24.000M-STD-CRG-2", "Crystal 24 MHz 8 pF 3225", "Abracon ABM8G-24.000MHZ", "AEC-Q200")
C("C28", "10pF", "mcu", (20, 47), 0, "HSE_IN", "GND", (21.4, 36.4, 180, "F"), "Murata", "GCM1885C1H100JA16D", "Ceramic 10 pF 50 V C0G 0603")
C("C29", "10pF", "mcu", (32, 47), 0, "HSE_OUT", "GND", (21.4, 40.4, 180, "F"), "Murata", "GCM1885C1H100JA16D", "Ceramic 10 pF 50 V C0G 0603")
R("R12", "10k", "mcu", (19, 18), 0, "+3V3", "NRST", (24.5, 42.8, 0, "F"))
C("C30", "100nF", "mcu", (19, 24), 0, "NRST", "GND", (24.5, 44.6, 0, "F"), *C100N)
P("J2", "Connector_Generic:Conn_01x05", "SWD", "Connector_PinHeader_2.54mm:PinHeader_1x05_P2.54mm_Vertical", "mcu", (40, 20), 0,
  {"1": "+3V3", "2": "SWCLK", "3": "GND", "4": "SWDIO", "5": "NRST"}, (3.5, 41, 0, "F"), "Wuerth", "61300511121", "Pin header 1x5 2.54 mm, SWD", "any 2.54 mm header", "-")
P("J4", "Connector_Generic:Conn_01x03", "CONSOLE", "Connector_PinHeader_2.54mm:PinHeader_1x03_P2.54mm_Vertical", "mcu", (108, 42), 0,
  {"1": "CON_TX", "2": "CON_RX", "3": "GND"}, (9, 41, 0, "F"), "Wuerth", "61300311121", "Pin header 1x3 2.54 mm, 115200 baud console", "any 2.54 mm header", "-")
R("R13", "10k", "mcu", (92, 64), 0, "BOOT0", "GND", (41.8, 29, 0, "F"), desc="Resistor 10 k 1 % 0603, keeps BOOT0 low")
for i, (n, c, m, x) in enumerate([("LED_STATUS", "green", "150060VS75000", 22), ("LED_LINK", "blue", "150060BS75000", 30), ("LED_FAULT", "red", "150060RS75000", 38)]):
    P(f"D{10 + i}", "Device:LED", c, "LED_SMD:LED_0603_1608Metric", "mcu", (x, 74), 90, {"1": "GND", "2": f"{n}_A"}, (17.5 + 4.6 * i, 56.8, 180, "F"),
      "Wuerth", m, f"LED {c} 0603", "Osram Q series", "-")
    R(f"R{14 + i}", "1k", "mcu", (x, 67), 0, n, f"{n}_A", (17.5 + 4.6 * i, 54.6, 0, "F"))
R("R17", "10k", "mcu", (52, 90), 0, "+3V3", "NTC", (31, 51.6, 180, "F"))
P("TH1", "Device:Thermistor_NTC", "10k B3435", "Resistor_SMD:R_0603_1608Metric", "mcu", (52, 96), 0, {"1": "NTC", "2": "GND"},
  (31, 53.4, 0, "F"), "Murata", "NCU18XH103F60RB", "NTC 10 k 1 % B25/85 = 3435 K, board temperature", "TDK NTCG163JF103FT1S", "AEC-Q200")
C("C31", "100nF", "mcu", (60, 96), 0, "NTC", "GND", (31, 55.2, 0, "F"), *C100N)
P("U6", "Memory_Flash:W25Q16JVSS", "W25Q16JVSSIQ", "Package_SO:SOIC-8_5.3x5.3mm_P1.27mm", "mcu", (118, 76), 0,
  {"1": "FL_CS", "2": "FL_MISO", "3": "FL_WP", "4": "GND", "5": "FL_MOSI", "6": "FL_SCK", "7": "FL_HOLD", "8": "+3V3"},
  (56, 42, 180, "F"), "Winbond", "W25Q16JVSSIQ", "SPI NOR flash 16 Mbit, OTA staging", "Macronix MX25L1606E", "industrial; W25Q16JVSSAQ is AEC-Q100")
C("C32", "100nF", "mcu", (128, 88), 0, "+3V3", "GND", (55, 46.8, 180, "F"), *C100N)
R("R18", "10k", "mcu", (92, 88), 0, "+3V3", "FL_CS", (62.3, 44, 90, "F"))
R("R19", "10k", "mcu", (99, 88), 0, "+3V3", "FL_WP", (62.3, 40.3, 90, "F"))
R("R20", "10k", "mcu", (106, 88), 0, "+3V3", "FL_HOLD", (50, 43.5, 90, "F"))

# ==================================================================== CAN
P("U7", "Interface_CAN_LIN:MCP2562-E-SN", "MCP2562FD-E/SN", "Package_SO:SOIC-8_3.9x4.9mm_P1.27mm", "can", (30, 30), 0,
  {"1": "CAN_TXD", "2": "GND", "3": "+5V", "4": "CAN_RXD", "5": "+3V3", "6": "CANL", "7": "CANH", "8": "CAN_STBY"},
  (27, 28.5, 180, "F"), "Microchip", "MCP2562FD-E/SN", "CAN FD transceiver 5 Mbit/s with VIO pin", "NXP TJA1044GTK/3, TI TCAN1042V-Q1", "AEC-Q100 grade 0 (H) / 1 (E)")
R("R21", "10k", "can", (14, 30), 0, "+3V3", "CAN_STBY", (32.6, 29, 270, "F"), desc="Resistor 10 k 1 % 0603, transceiver in standby until the MCU runs")
C("C33", "4.7uF", "can", (38, 16), 0, "+5V", "GND", (32.5, 24.3, 180, "F"), "Murata", "GCM21BR71A475KA73L", "Ceramic 4.7 uF 10 V X7R 0805", C0805)
C("C34", "100nF", "can", (45, 16), 0, "+5V", "GND", (28.8, 24.3, 180, "F"), *C100N)
C("C35", "100nF", "can", (52, 16), 0, "+3V3", "GND", (22.2, 25.3, 270, "F"), *C100N)
P("L3", "Device:L_Coupled_1423", "1812CAN 51uH", "Inductor_SMD:L_CommonModeChoke_Coilcraft_1812CAN", "can", (44, 30), 0,
  {"1": "CANH", "2": "CANL", "3": "CANL_EXT", "4": "CANH_EXT"}, (17.7, 28.5, 180, "F"), "Coilcraft", "1812CAN-513NRC", "Common-mode choke 51 uH for CAN and CAN FD", "TDK ACT45B-510-2P (other footprint)", "AEC-Q200")
P("JP1", "Jumper:SolderJumper_2_Bridged", "TERM", "Jumper:SolderJumper-2_P1.3mm_Bridged_RoundedPad1.0x1.5mm", "can", (58, 22.5), 90, {"1": "TERM_H", "2": "CANH_EXT"},
  (16.8, 22.5, 0, "F"), desc="Solder jumper: cut to remove the termination")
P("JP2", "Jumper:SolderJumper_2_Bridged", "TERM", "Jumper:SolderJumper-2_P1.3mm_Bridged_RoundedPad1.0x1.5mm", "can", (58, 41), 90, {"1": "CANL_EXT", "2": "TERM_L"},
  (16.8, 34.4, 0, "F"), desc="Solder jumper: cut to remove the termination")
R1206 = "Resistor_SMD:R_1206_3216Metric"
R("R22", "60.4", "can", (58, 27.5), 0, "TERM_H", "TERM_M", (21.5, 20.3, 0, "F"), "CRCW120660R4FKEA", "Resistor 60.4 1 % 1206 250 mW, split termination", R1206, "Yageo AC1206FR-0760R4L")
R("R23", "60.4", "can", (58, 35.5), 0, "TERM_M", "TERM_L", (21.5, 33.8, 180, "F"), "CRCW120660R4FKEA", "Resistor 60.4 1 % 1206 250 mW, split termination", R1206, "Yageo AC1206FR-0760R4L")
C("C36", "4.7nF/100V", "can", (66, 35.5), 0, "TERM_M", "GND", (22.6, 22.8, 0, "F"), "Murata", "GCM188R72A472KA37D", "Ceramic 4.7 nF 100 V X7R 0603, split termination")
P("D5", "Power_Protection:NUP2105L", "NUP2105L", "Package_TO_SOT_SMD:SOT-23", "can", (80, 38), 0, {"1": "CANH_EXT", "2": "CANL_EXT", "3": "GND"},
  (12.6, 30.3, 270, "F"), "onsemi", "SZNUP2105LT1G", "Dual ESD protection for CAN, 24 V", "Nexperia PESD2CANFD24V-T", "AEC-Q101")

# =================================================================== RADIO
P("J3", "Connector_Generic:Conn_02x05_Odd_Even", "SIM7600 module", "Connector_PinHeader_2.54mm:PinHeader_2x05_P2.54mm_Vertical", "radio", (62, 24), 0,
  {"1": "VMODEM", "2": "VMODEM", "3": "GND", "4": "GND", "5": "MDM_RXD", "6": "MDM_TXD", "7": "MDM_PWRKEY", "8": "VIO_MDM", "9": "GND", "10": "GND"},
  (81.5, 34, 0, "F"), "Wuerth", "61301021121", "Pin header 2x5 2.54 mm to the SIM7600G-H carrier module", "any 2.54 mm header", "-")
P("MOD1", "Mechanical:MountingHole", "SIM7600G-H", "", "radio", (80, 30), 0, {}, None, "SIMCom", "SIM7600G-H", "LTE Cat 4 module on carrier board with SIM socket and antenna connectors", "Quectel EG25-G", "SIM7600 automotive grade on request")
C("C37", "100nF", "radio", (80, 18), 0, "VMODEM", "GND", (78, 37.5, 270, "F"), *C100N)
C("C38", "33pF", "radio", (88, 18), 0, "VMODEM", "GND", (76, 37.5, 270, "F"), "Murata", "GCM1885C1H330JA16D", "Ceramic 33 pF 50 V C0G 0603, RF decoupling at 900 MHz")
P("U8", "Logic_LevelTranslator:TXS0102DCU", "TXS0102", "Package_SO:VSSOP-8_2.3x2mm_P0.5mm", "radio", (34, 28), 0,
  {"1": "LTE_RXD", "2": "GND", "3": "VIO_MDM", "4": "MDM_TXD", "5": "MDM_RXD", "6": "OE_MDM", "7": "+3V3", "8": "LTE_TXD"},
  (70, 38, 0, "F"), "Texas Instruments", "TXS0102DCUR", "Level shifter 1.8 V / 3.3 V for the modem UART", "TI TXS0102-Q1", "AEC-Q100 (Q1 variant)")
R("R24", "10k", "radio", (18, 18), 0, "VIO_MDM", "OE_MDM", (70, 34.5, 0, "F"))
C("C39", "100nF", "radio", (18, 32), 0, "VIO_MDM", "GND", (73.4, 39.5, 90, "F"), *C100N)
C("C40", "100nF", "radio", (46, 14), 0, "+3V3", "GND", (66.6, 38, 90, "F"), *C100N)
P("Q2", "Transistor_BJT:MMBT3904", "MMBT3904", "Package_TO_SOT_SMD:SOT-23", "radio", (62, 48), 0, {"1": "KEY_B", "2": "GND", "3": "MDM_PWRKEY"},
  (76, 43, 0, "F"), "onsemi", "SMMBT3904LT1G", "NPN transistor, presses PWRKEY", "Nexperia PMBT3904", "AEC-Q101 (S/NSV prefix)")
R("R25", "4.7k", "radio", (50, 48), 90, "MDM_KEY", "KEY_B", (71.8, 42.6, 0, "F"))
R("R26", "47k", "radio", (56, 51.5), 0, "KEY_B", "GND", (71.8, 44.4, 0, "F"))
P("U9", "RF_GPS:MAX-M10S", "MAX-M10S", "RF_GPS:ublox_MAX", "radio", (108, 40), 0,
  {**{str(i): None for i in range(1, 19)}, "1": "GND", "10": "GND", "12": "GND", "2": "GNSS_TXD", "3": "GNSS_RXD", "4": "GNSS_PPS", "6": "+3V3",
   "7": "VCC_GNSS", "8": "VCC_GNSS", "11": "GNSS_RF", "14": "VCC_RF"},
  (73.5, 53, 90, "F"), "u-blox", "MAX-M10S-00B", "GNSS receiver GPS/Galileo/GLONASS/BeiDou, 9600 baud NMEA", "u-blox MAX-M8Q, Quectel L76", "industrial, -40..85 degC")
C("C41", "10uF", "radio", (90, 29), 0, "VCC_GNSS", "GND", (80.6, 58, 90, "F"), "Murata", "GCM21BR71A106KE22L", "Ceramic 10 uF 10 V X7R 0805", C0805)
C("C42", "100nF", "radio", (98, 29), 0, "VCC_GNSS", "GND", (76.6, 60, 0, "F"), *C100N)
C("C43", "10nF", "radio", (126, 27), 0, "VCC_RF", "GND", (83.2, 54.4, 270, "F"), "Murata", "GCM188R71H103KA37D", "Ceramic 10 nF 50 V X7R 0603")
R("R27", "10", "radio", (135, 27), 0, "VCC_RF", "ANT_BIAS", (81.4, 53.8, 90, "F"), desc="Resistor 10 Ohm 1 % 0603, antenna supply current limit")
P("L4", "Device:L", "27nH", "Inductor_SMD:L_0402_1005Metric", "radio", (135, 34), 0, {"1": "ANT_BIAS", "2": "GNSS_RF"},
  (81.4, 51.1, 90, "F"), "Murata", "LQG15HS27NJ02D", "RF inductor 27 nH 0402, antenna bias", "Coilcraft 0402HP-27N", "AEC-Q200 (Z suffix)")
P("D6", "Device:D_TVS", "0.2pF", "Diode_SMD:D_0402_1005Metric", "radio", (143, 43), 90, {"1": "GND", "2": "GNSS_RF"},
  (83, 51.1, 90, "F"), "Littelfuse", "PGB1010402KRHF", "ESD suppressor 0.06 pF for RF lines", "Infineon ESD101-B1", "-")
P("J5", "Connector:Conn_Coaxial", "GNSS ANT", "Connector_Coaxial:U.FL_Hirose_U.FL-R-SMT-1_Vertical", "radio", (151, 40), 0, {"1": "GNSS_RF", "2": "GND"},
  (87, 50, 0, "F"), "Hirose", "U.FL-R-SMT-1(10)", "Coaxial connector for the active GNSS antenna", "Molex 73412-0110", "-")
P("TP6", "Connector:TestPoint", "PPS", "TestPoint:TestPoint_Pad_D1.5mm", "radio", (118, 46), 90, {"1": "GNSS_PPS"}, (66, 57, 0, "F"), desc="Test pad 1.5 mm")
for i, (x, y) in enumerate([(3.5, 3.5), (91.5, 3.5), (3.5, 58.5), (91.5, 58.5)], 1):
    P(f"H{i}", "Mechanical:MountingHole", "M3", "MountingHole:MountingHole_3.2mm_M3", "power", (108 + 6 * i, 100), 0, {}, (x, y, 0, "F"), desc="Mounting hole M3")

# ------------------------------------------------ drawing of the schematic
# (pins, horizontal line y or vertical line x, end that carries the label or power symbol)
WIRES = [
    ("J1.1 J1.2", "x12", "up"), ("J1.5 J1.6 J1.7", "x21", "down"),
    ("F1.2 D1.2 Q1.2", "y15", ""), ("Q1.3 D2.1 C1.1 FB1.1", "y15", "R"), ("FB1.2 C2.1 C3.1 C4.1", "y15", "R"), ("Q1.1 R1.1 D2.2", "y24", ""),
    ("U1.1 C5.1", "y48", ""), ("U1.8 C5.2 D3.1 L1.1", "y50", ""), ("L1.2 R4.1 C8.1 C9.1 C10.1", "y50", "R"), ("R4.2 R5.1", "x59", "mid"),
    ("C7.1 R6.1", "y60", "L"), ("R6.2 C6.1", "x38", ""), ("U1.7 U1.9", "y56", "mid"),
    ("U2.5 U2.4 C11.1", "y48", "L"), ("U2.1 C12.1", "y48", ""), ("U2.6 C12.2 D4.1 L2.1", "y50", ""), ("L2.2 R7.1 C13.1", "y50", "R"), ("R7.2 R8.1", "x141", "mid"),
    ("C14.1 U3.3 U3.1", "y87", "L"), ("U3.5 C15.1", "y87", "R"), ("U4.6 R28.1", "y87", "R"), ("R9.1 U4.3", "y89", "L"), ("R10.2 R11.1 C16.1", "y89", "R"),
    ("U5.1 U5.16 U5.32 U5.48 U5.64", "y29", "L"), ("U5.15 U5.27", "y71", "L"), ("C28.1 Y1.1", "y44", "L"), ("Y1.3 C29.1", "y44", "R"), ("R12.2 C30.1", "x19", "mid"),
    ("R14.2 D10.2", "x22", ""), ("R15.2 D11.2", "x30", ""), ("R16.2 D12.2", "x38", ""), ("R17.2 TH1.1 C31.1", "y93", "R"),
    ("C20.1 C21.1 C22.1 C23.1 C24.1 C25.1 FB2.1", "y15", "L"), ("FB2.2 C26.1 C27.1", "y15", "R"), ("C20.2 C21.2 C22.2 C23.2 C24.2 C25.2 C26.2 C27.2", "y21", "L"),
    ("U7.7 L3.1", "y29", ""), ("U7.6 L3.2", "y31", ""), ("L3.4 JP1.2 D5.1", "y20", "R"), ("L3.3 JP2.1", "y46", "R"), ("JP1.1 R22.1", "x58", ""),
    ("R22.2 R23.1 C36.1", "y32", ""), ("R23.2 JP2.2", "x58", ""), ("C33.1 C34.1", "y13", "L"),
    ("R25.2 Q2.1 R26.1", "y48", ""), ("C37.1 C38.1", "y15", "L"),
    ("C41.1 C42.1 U9.8 U9.7", "y26", "L"), ("U9.14 C43.1 R27.1", "y24", ""), ("R27.2 L4.1", "x135", ""), ("U9.11 L4.2 D6.2 J5.1", "y40", ""),
]
STUB = {"J2.1": 5, "J2.3": 5, "J4.3": 5, "J3.3": 5, "J3.9": 5, "J3.4": 5, "J3.10": 5, "U9.6": 3}

BOARD = (95.0, 62.0)

# --------------------------------------------------------------- copper pours
# net, layer, polygon (None = whole board), priority, solid pad connection
POURS = [
    ("GND", "F", None, 0, False), ("GND", "GND", None, 0, False), ("+3V3", "PWR", None, 0, False), ("GND", "B", None, 0, False),
    ("VIN_12V", "F", [(1, 7.4), (17.5, 7.4), (17.5, 10.6), (5, 10.6), (5, 19.4), (8.3, 19.4), (8.3, 25.6), (1, 25.6)], 5, True),
    ("VIN_F", "F", [(18.6, 7.4), (32.8, 7.4), (32.8, 12.8), (21, 12.8), (21, 18), (15, 18), (15, 11.6), (18.6, 11.6)], 5, True),
    ("VPROT", "F", [(32.4, 2), (50, 2), (50, 7.8), (46, 9), (33.4, 9), (32.4, 6.6)], 5, True),
    ("VSW_IN", "F", [(50.8, 4.6), (54.8, 4.6), (54.8, 6.1), (65, 6.1), (66.2, 7.8), (68.4, 7.8), (68.4, 9), (65, 9.6), (55.8, 9.6), (55.8, 12), (53.4, 12), (53.4, 8.6), (50.8, 7.6)], 5, True),
    ("SW1", "F", [(71.9, 6.4), (74.6, 6.4), (74.6, 4.3), (79.8, 4.3), (79.8, 17), (76.6, 17), (76.6, 9.6), (74, 7.8), (71.9, 7.8)], 5, True),
    ("VMODEM", "F", [(80.4, 10.6), (88, 10.6), (88, 35), (80.3, 35), (80.3, 25), (83.4, 25), (83.4, 20.4), (75.3, 20.4), (75.3, 18.2), (80.4, 18.2)], 5, True),
]
# net class: track, via, drill, nets
CLASSES = {
    "Power": (0.6, 0.8, 0.4, ["VIN_12V", "VIN_F", "VPROT", "VSW_IN", "SW1", "VMODEM"]),
    "Supply": (0.35, 0.6, 0.3, ["+5V", "SW2", "VCC_GNSS", "+3V3A"]),
    "RF": (0.35, 0.6, 0.3, ["GNSS_RF"]),
}
TEXTS = [("AUTOMOTIVE TCU  REV A1", 47.5, 60.4, {"size": 1.2})]
NOT_ON_PCB = {"MOD1"}
FLAGS = {"power": ["VIN_12V", "GND", "VSW_IN", "+5V", "VMODEM"], "mcu": ["+3V3A"], "radio": ["VIO_MDM"]}


def nets():
    out = {}
    for p in PARTS:
        for pin, n in p.nets.items():
            if n:
                out.setdefault(n, []).append((p.ref, pin))
    return out


if __name__ == "__main__":
    one = {n: c for n, c in nets().items() if len(c) < 2}
    refs = [p.ref for p in PARTS]
    assert len(refs) == len(set(refs)), "duplicate reference"
    print(len(PARTS), "parts,", len(nets()), "nets; single-pin nets:", one)
    for p in PARTS:
        if p.lib == "Device:R":
            print(p.ref, p.value, p.mpn, end="; ")

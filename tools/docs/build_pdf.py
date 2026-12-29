#!/usr/bin/env python3
"""Writes the PDF documents: block diagram, architecture, test report, failure analysis."""
import collections
import datetime
import json
import pathlib
import re
import sys

from reportlab.graphics.shapes import Drawing, Line, Polygon, Rect, String
from reportlab.lib import colors
from reportlab.lib.enums import TA_CENTER
from reportlab.lib.pagesizes import A3, A4, landscape
from reportlab.lib.styles import ParagraphStyle
from reportlab.lib.units import mm
from reportlab.pdfbase.pdfmetrics import stringWidth
from reportlab.platypus import BaseDocTemplate, Frame, Image, KeepTogether, PageBreak, PageTemplate, Paragraph, Spacer, Table, TableStyle

ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from tools.docs import content as C                             # noqa: E402

EV = json.loads((ROOT / "08_Validation/Test_Results/evidence.json").read_text())
COV = json.loads((ROOT / "08_Validation/Test_Results/coverage.json").read_text())
VAL = json.loads((ROOT / "build/calc.json").read_text())
INK, HEAD, MUTED, GRID = colors.HexColor("#1F2937"), colors.HexColor("#1F3A5F"), colors.HexColor("#5B6472"), colors.HexColor("#D5D9E0")
C_PWR, C_LOGIC, C_COM, C_EXT = (colors.HexColor(x) for x in ("#FCE9D4", "#DCE9F8", "#DDF1E4", "#F0F1F3"))
DATE = "2026-12-29"
S = {
    "b": ParagraphStyle("b", fontName="Helvetica", fontSize=9.5, leading=13.5, textColor=INK, spaceAfter=6),
    "h1": ParagraphStyle("h1", fontName="Helvetica-Bold", fontSize=15, leading=19, textColor=HEAD, spaceBefore=10, spaceAfter=6, keepWithNext=1),
    "h2": ParagraphStyle("h2", fontName="Helvetica-Bold", fontSize=11.5, leading=15, textColor=HEAD, spaceBefore=8, spaceAfter=4, keepWithNext=1),
    "t": ParagraphStyle("t", fontName="Helvetica", fontSize=8.2, leading=10.4, textColor=INK),
    "th": ParagraphStyle("th", fontName="Helvetica-Bold", fontSize=8.2, leading=10.4, textColor=colors.white),
    "title": ParagraphStyle("title", fontName="Helvetica-Bold", fontSize=22, leading=27, textColor=HEAD, spaceAfter=4),
    "sub": ParagraphStyle("sub", fontName="Helvetica", fontSize=10.5, leading=14, textColor=MUTED, spaceAfter=12),
    "cap": ParagraphStyle("cap", fontName="Helvetica", fontSize=8.5, leading=11, textColor=MUTED, alignment=TA_CENTER, spaceAfter=8),
}
esc = lambda s: str(s).replace("&", "&amp;").replace("<", "&lt;").replace(">", "&gt;")


def P(t, s="b"):
    return Paragraph(t, S[s])


def doc(path, title, story, size=A4, margin=18 * mm):
    path.parent.mkdir(parents=True, exist_ok=True)
    w, h = size

    def frame(c, d):
        c.setFont("Helvetica", 8)
        c.setFillColor(MUTED)
        c.drawString(margin, 9 * mm, f"Automotive TCU   {title}   Revision A1   {DATE}")
        c.drawRightString(w - margin, 9 * mm, f"Page {d.page}")
    d = BaseDocTemplate(str(path), pagesize=size, title=title, author="Automotive TCU Development", invariant=1)
    d.addPageTemplates(PageTemplate(frames=[Frame(margin, 15 * mm, w - 2 * margin, h - 15 * mm - margin, 0, 0, 0, 0)], onPage=frame))
    d.build(story)


def table(head, rows, widths, colour=None):
    data = [[P(x, "th") for x in head]] + [[x if not isinstance(x, (str, int, float)) else P(esc(x), "t") for x in r] for r in rows]
    st = [("BACKGROUND", (0, 0), (-1, 0), HEAD), ("GRID", (0, 0), (-1, -1), 0.4, GRID), ("VALIGN", (0, 0), (-1, -1), "TOP"),
          ("TOPPADDING", (0, 0), (-1, -1), 3), ("BOTTOMPADDING", (0, 0), (-1, -1), 3), ("LEFTPADDING", (0, 0), (-1, -1), 4), ("RIGHTPADDING", (0, 0), (-1, -1), 4)]
    return Table(data, [w * mm for w in widths], repeatRows=1, style=TableStyle(st + (colour or [])))


# ------------------------------------------------------------------ drawings
class Canvas:
    """Boxes and right-angled connections in millimetres, origin top left."""

    def __init__(self, w, h):
        self.d, self.h = Drawing(w * mm, h * mm), h

    def box(self, x, y, w, h, title, lines=(), fill=C_LOGIC, size=9):
        self.d.add(Rect(x * mm, (self.h - y - h) * mm, w * mm, h * mm, rx=4, ry=4, fillColor=fill, strokeColor=HEAD, strokeWidth=0.8))
        n = len(lines)
        ls = size * 1.28
        top = (self.h - y - h / 2) * mm + (n * ls) / 2 - size * 0.3
        self.d.add(String((x + w / 2) * mm, top, title, fontName="Helvetica-Bold", fontSize=size, fillColor=INK, textAnchor="middle"))
        for i, t in enumerate(lines, 1):
            self.d.add(String((x + w / 2) * mm, top - i * ls, t, fontName="Helvetica", fontSize=size - 1.5, fillColor=INK, textAnchor="middle"))
            assert stringWidth(t, "Helvetica", size - 1.5) < w * mm - 4, f"text too wide: {t}"

    def group(self, x, y, w, h, title):
        self.d.add(Rect(x * mm, (self.h - y - h) * mm, w * mm, h * mm, rx=6, ry=6, fillColor=None, strokeColor=MUTED, strokeWidth=0.8, strokeDashArray=[4, 3]))
        self.d.add(String((x + 3) * mm, (self.h - y - 5) * mm, title, fontName="Helvetica-Bold", fontSize=10, fillColor=MUTED))

    def line(self, *pts, label="", at=None, both=False, colour=HEAD, width=1.1, plain=False):
        q = [(x * mm, (self.h - y) * mm) for x, y in pts]
        for a, b in zip(q, q[1:]):
            self.d.add(Line(*a, *b, strokeColor=colour, strokeWidth=width))

        def tip(a, b):
            dx, dy = (b[0] > a[0]) - (b[0] < a[0]), (b[1] > a[1]) - (b[1] < a[1])
            x, y, s = b[0], b[1], 5
            self.d.add(Polygon([x, y, x - dx * s - dy * s / 2, y - dy * s - dx * s / 2, x - dx * s + dy * s / 2, y - dy * s + dx * s / 2], fillColor=colour, strokeColor=colour))
        if not plain:
            tip(q[-2], q[-1])
            if both:
                tip(q[1], q[0])
        if label:
            x, y = at
            self.d.add(String(x * mm, (self.h - y) * mm, label, fontName="Helvetica", fontSize=7.8, fillColor=MUTED, textAnchor="middle"))


def block_diagram():
    c = Canvas(384, 238)
    R = colors.HexColor("#B45309")
    c.box(2, 26, 38, 26, "Vehicle battery", ["12 V, terminal 30"], C_EXT, 10)
    c.box(2, 118, 38, 34, "Vehicle CAN", ["ECM, ABS, BCM, IPC", "500 kbit/s", "Diagnostic tester"], C_EXT, 10)
    c.group(56, 4, 236, 192, "TCU")
    # power
    c.box(64, 24, 44, 30, "Input protection", ["F1 fuse 3 A", "D1 TVS 33 V", "Q1 P-MOSFET 100 V"], C_PWR)
    c.box(120, 24, 36, 30, "EMC filter", ["FB1, C1 to C4"], C_PWR)
    c.box(178, 14, 48, 24, "Modem converter", ["U1 TPS54360B", "3.8 V, 3 A, switched"], C_PWR)
    c.box(178, 48, 48, 24, "Converter 5 V", ["U2 LMR16006Y", "0.6 A, always on"], C_PWR)
    c.box(240, 48, 44, 24, "Regulator 3.3 V", ["U3 TLV75533", "always on"], C_PWR)
    # logic
    c.box(64, 118, 44, 34, "CAN interface", ["L3 choke, D5 ESD", "JP1/JP2 termination", "U7 MCP2562FD"], C_COM)
    c.box(134, 98, 78, 74, "STM32G431RB", ["Cortex-M4F, 160 MHz", "128 KB flash, 32 KB RAM", "", "Boot loader and application", "FDCAN1, USART1, USART3, SPI2", "ADC: supply, temperature", "Independent watchdog", "RTC wake-up"], C_LOGIC, 11)
    c.box(236, 88, 48, 26, "Level shifter", ["U8 TXS0102", "Q2 PWRKEY"], C_COM)
    c.box(236, 126, 48, 22, "GNSS receiver", ["U9 MAX-M10S", "supply by U4"], C_COM)
    c.box(236, 160, 48, 22, "OTA flash", ["U6 W25Q16, 2 MB"], C_LOGIC)
    c.box(64, 168, 44, 20, "Service", ["SWD, console, 3 LEDs"], C_LOGIC)
    # outside
    c.box(308, 58, 72, 40, "LTE module SIM7600G-H", ["Carrier board with SIM card", "MQTT and HTTP client", "Main and diversity antenna"], C_EXT, 10)
    c.box(308, 126, 60, 22, "GNSS antenna", ["active, U.FL connector J5"], C_EXT, 10)
    c.group(56, 202, 324, 34, "Cloud")
    c.box(64, 211, 60, 20, "MQTT broker", ["tcu/<VIN>/..."], C_EXT)
    c.box(142, 211, 66, 20, "Backend", ["checks, commands, OTA"], C_EXT)
    c.box(226, 211, 54, 20, "Database", ["SQLite"], C_EXT)
    c.box(298, 211, 76, 20, "Dashboard", ["live values, route, faults"], C_EXT)
    # connections: power
    c.line((40, 39), (64, 39), label="12 V", at=(50, 37), colour=R)
    c.line((108, 39), (120, 39), colour=R)
    c.line((156, 39), (167, 39), (167, 26), (178, 26), colour=R)
    c.line((167, 39), (167, 60), (178, 60), colour=R)
    c.line((226, 60), (240, 60), label="5 V", at=(233, 58), colour=R)
    c.line((226, 26), (344, 26), (344, 58), label="3.8 V, 2 A peak", at=(270, 24), colour=R)
    c.line((262, 72), (262, 80), (190, 80), (190, 98), label="3.3 V", at=(226, 78), colour=R)
    c.line((202, 72), (202, 76), (86, 76), (86, 118), label="5 V", at=(140, 74), colour=R)
    # data
    c.line((40, 135), (64, 135), label="CAN", at=(48, 133), both=True)
    c.line((108, 135), (134, 135), label="FDCAN", at=(121, 133), both=True)
    c.line((212, 104), (236, 104), label="UART", at=(224, 102), both=True)
    c.line((284, 94), (308, 94), label="AT", at=(301, 92), both=True)
    c.line((212, 137), (236, 137), label="NMEA", at=(224, 135), both=True)
    c.line((308, 137), (284, 137), label="RF", at=(301, 135))
    c.line((212, 166), (236, 166), label="SPI", at=(224, 164), both=True)
    c.line((134, 162), (120, 162), (120, 178), (108, 178), both=True)
    c.line((376, 98), (376, 199), (94, 199), (94, 211), label="LTE: MQTT, HTTP", at=(340, 197), both=True)
    c.line((124, 221), (142, 221), both=True)
    c.line((208, 221), (226, 221), both=True)
    c.line((175, 231), (175, 234), (336, 234), (336, 231), both=True)
    doc(ROOT / "02_System_Architecture/Block_Diagram.pdf", "Block diagram",
        [P("Automotive TCU: block diagram", "title"), P("Orange lines: supply. Blue lines: data. The dashed frame is the custom board.", "sub"), c.d], landscape(A3), 15 * mm)


def software_diagram():
    c = Canvas(174, 92)
    c.box(2, 2, 170, 16, "Application", ["tcu_app: operating modes, telemetry, commands, fault monitoring"], C_LOGIC)
    for i, (t, l) in enumerate([("CAN", ["can_manager", "vehicle_can", "isotp"]), ("GNSS", ["gnss", "nmea"]), ("LTE", ["modem", "at_client"]), ("Diagnostics", ["uds", "dtc"]), ("OTA", ["ota", "boot_core"])]):
        c.box(2 + i * 34.5, 22, 32, 26, t, l, C_COM)
    c.box(2, 52, 170, 14, "Common", ["nvm, sha256 and HMAC, crc, strbuf, configuration"], C_LOGIC)
    for i, (t, l) in enumerate([("STM32G431", ["target, HAL"]), ("Blue Pill", ["Wokwi, Arduino"]), ("PC", ["test bench"])]):
        c.box(2 + i * 57.5, 74, 55, 16, t, l, C_EXT)
    c.d.add(String(87 * mm, (92 - 71.5) * mm, "tcu_port.h: the only interface to the hardware", fontName="Helvetica-Bold", fontSize=8, fillColor=MUTED, textAnchor="middle"))
    return c.d


def state_diagram():
    c = Canvas(174, 44)
    for x, t, l in [(2, "Start", ["read memory"]), (46, "Drive", ["telemetry 5 s"]), (90, "Parked", ["telemetry 60 s"]), (134, "Sleep", ["modem, GNSS off"])]:
        c.box(x, 12, 32, 18, t, l, C_LOGIC)
    c.line((34, 21), (46, 21))
    c.line((78, 18), (90, 18), label="ign. off", at=(84, 16))
    c.line((90, 25), (78, 25), label="ign. on", at=(84, 29))
    c.line((122, 21), (134, 21), label="120 s", at=(128, 19))
    c.line((150, 30), (150, 38), (62, 38), (62, 30), label="ignition on or engine running (CAN activity wakes the processor to check)", at=(106, 42))
    return c.d


def flash_diagram():
    c = Canvas(174, 34)
    c.d.add(String(2 * mm, 30 * mm, "Internal flash, 128 KB", fontName="Helvetica-Bold", fontSize=8.5, fillColor=INK))
    for x, w, t, l, f in [(2, 26, "Boot loader", ["16 KB"], C_PWR), (28, 100, "Application", ["104 KB, 37 KB used"], C_LOGIC), (128, 22, "Memory", ["2 x 2 KB"], C_COM), (150, 22, "Reserve", ["4 KB"], C_EXT)]:
        c.box(x, 5, w, 11, t, l, f, 8)
    c.d.add(String(2 * mm, 15 * mm, "", fontSize=8))
    c.box(2, 20, 70, 11, "OTA flash slot A: new image", ["loaded and checked"], C_COM, 8)
    c.box(76, 20, 70, 11, "OTA flash slot B: backup", ["previous version for the rollback"], C_COM, 8)
    return c.d


def architecture():
    st = [P("System architecture", "title"), P("Automotive Telematics Control Unit, revision A1", "sub"),
          P("1 Purpose", "h1"),
          P("The TCU connects a vehicle to a cloud server. It reads vehicle signals from CAN, determines the position by GNSS, and sends both over LTE. It finds faults in its surroundings, stores them as diagnostic trouble codes, and allows remote diagnostics and software updates."),
          P("<b>State of the project.</b> Firmware, cloud platform and all interfaces between them are tested in simulation. Schematic and board are complete and free of rule errors, but no board has been built. The hardware values in this document are therefore calculated."),
          P("2 Parts of the system", "h1"),
          table(["Part", "Task", "Realisation"], [
              ("Vehicle", "Supply and CAN signals", "In simulation: vehicle model with the CAN matrix vehicle.dbc"),
              ("TCU hardware", "Protection, supply, interfaces", "95 x 62 mm board with 4 layers, STM32G431"),
              ("Firmware", "Signals, position, connection, diagnostics, update", "Portable C99, no dynamic memory, 37 KB"),
              ("Broker", "Exchange of messages", "Any MQTT 3.1.1 broker, for example Mosquitto"),
              ("Backend", "Checks, stores, commands, firmware release", "Python, FastAPI, SQLite"),
              ("Dashboard", "Display and operation", "HTML and JavaScript without libraries")], (30, 58, 86)),
          Spacer(1, 6), P("The complete block diagram is in Block_Diagram.pdf."),
          P("3 Software", "h1"), software_diagram(), P("Layers of the firmware", "cap"),
          P("The same source files run on the target, in Wokwi and in the test bench. Only the thin layer behind tcu_port.h differs. All functions are called from one loop with a period of about 1 ms. Nothing waits: every driver is a state machine. Interrupts only fill ring buffers."),
          P("3.1 Operating modes", "h2"), state_diagram(), P("Operating modes", "cap"),
          P("3.2 Way of one sample", "h2"),
          P("Every 5 s the application copies all valid signals into the ring buffer (120 samples, 10 min). The link manager publishes the oldest sample with QoS 1 and removes it only after the broker has confirmed it. Without network the samples stay in the buffer and are marked as sent later. A signal whose message is missing, damaged or stuck is left out. The cloud never receives a replacement value."),
          P("3.3 Faults", "h2"),
          P("19 trouble codes cover CAN, GNSS, LTE, cloud, supply, temperature, memory, update and watchdog. A counter for each fault prevents reactions to single disturbances. Confirmed faults are stored in flash with a freeze frame. They can be read by a tester on CAN (UDS service 19), by the cloud, and in the dashboard."),
          P("4 Update over the air", "h1"), flash_diagram(), P("Use of the flash memories (not to scale)", "cap"),
          table(["Step", "Action", "Protection"], [
              ("1", "The backend sends version, size, address, hash and signature", "Wrong signature, older version or oversize: refused before the download"),
              ("2", "The TCU loads the image in blocks into slot A while the vehicle is in use", "An interrupted download continues; the hash is checked at the end"),
              ("3", "Vehicle parked: restart into the boot loader", "Not while driving"),
              ("4", "Boot loader copies the old version to slot B, then installs slot A", "Every step can be repeated after a power loss"),
              ("5", "Trial start", "Confirmed only after contact with the cloud, otherwise the old version returns after three trials")], (12, 88, 74)),
          P("5 Hardware", "h1"),
          table(["Block", "Decision", "Reason"], [
              ("Input", "33 V TVS, 100 V P-MOSFET, 60 V converters", "Load dump 35 V without current in the TVS; clamping voltage 53.3 V below all ratings"),
              ("Modem rail", "Own 3.8 V converter that can be switched off", "Peaks of 2 A do not disturb the logic; hard reset of a blocked modem"),
              ("Always-on rail", "5 V converter with 28 uA own current, then LDO", f"Calculated sleep current {VAL['s_tot']:.0f} uA, limit 1000 uA"),
              ("CAN", "CAN on PA11 and PA12, not on PB8", "PB8 is also BOOT0: an idle bus would start the ROM boot loader"),
              ("Layers", "Signal, GND, 3.3 V, signal", "Unbroken GND plane below all signals and the antenna trace"),
              ("Modem", "Plug-in module", "RF layout and SIM holder are already tested; the level shifter allows 1.8 V and 3.3 V modules")], (28, 66, 80)),
          Spacer(1, 6), Image(str(ROOT / "03_Electronic_Design/PCB/Renders/top.png"), 120 * mm, 84 * mm), P("Board, top side (rendered from the KiCad file)", "cap"),
          P("5.1 Important calculated values", "h2"),
          table(["Quantity", "Value", "Limit"], [
              ("Input current at 12 V, data transfer", f"{VAL['iin12']:.2f} A", "-"), ("Input current at 9 V, peak", f"{VAL['iin9p']:.2f} A", "fuse 3 A"),
              ("Modem rail, lowest value at a load step", f"{VAL['vmin1']:.2f} V", "min. 3.4 V"), ("Sleep current", f"{VAL['s_tot']:.0f} uA", "max. 1000 uA"),
              ("Junction of the 3.3 V regulator at 85 degC, maximum load", f"{VAL['tj3e']:.0f} to {VAL['tj3j']:.0f} degC, depending on the copper", "max. 125 degC: open point, test HW-11")], (84, 50, 40)),
          Spacer(1, 4), P("The complete calculation is in Electrical_Calculations.xlsx."),
          P("6 Security", "h1"),
          table(["Interface", "Now", "Before use in real vehicles"], [
              ("Broker", "Local, without encryption", "TLS, a client certificate per vehicle, access rules (acl.example)"),
              ("Commands", "List of allowed services in the TCU and in the backend", "Audit log outside of the backend"),
              ("Update", "HMAC with a shared demo key", "Asymmetric signature (ECDSA), private key in an HSM, secure boot, read protection of the flash"),
              ("Diagnostics", "Seed and key for writing", "Certificate-based authentication (UDS service 29)"),
              ("Dashboard", "Token, local computer only", "TLS, user accounts, data protection concept for positions")], (26, 62, 86))]
    doc(ROOT / "02_System_Architecture/System_Architecture.pdf", "System architecture", st)


def test_report():
    by = collections.defaultdict(list)
    for t in EV["tests"]:
        by[t["dvp"]].append(t)
    n, ok = len(EV["tests"]), sum(t["result"] == "passed" for t in EV["tests"])
    lines = [sum(v[k] for v in COV.values()) for k in ("lines", "lines_hit", "branches", "branches_hit")]
    st = [P("Test report: software in the loop", "title"), P("Automated tests of firmware 1.2.0 and of the cloud platform", "sub"),
          table(["Item", "Value"], [
              ("Result", f"{ok} of {n} test cases passed"), ("Date", EV["date"].replace("T", " ")), ("Environment", EV["environment"]),
              ("Method", "The firmware is compiled for the PC. A vehicle model sends CAN frames and GNSS sentences, a modem model answers the AT commands. Time is simulated in steps of 1 ms. Test CLD-06 uses a real MQTT broker and the real backend."),
              ("Code coverage", f"{100 * lines[1] / lines[0]:.1f} % of {lines[0]} lines, {100 * lines[3] / lines[2]:.1f} % of {lines[2]} branches (portable firmware, without the platform layers)"),
              ("Not covered", "Electrical properties, real radio networks, timing of the processor, temperature, EMC. These tests are planned in TCU_DVPR.xlsx and have not been done."),
              ("Repeat", "make test; for this report: pytest --evidence 08_Validation/Test_Results/evidence.json, then make docs")], (34, 140)),
          P("Measured values", "h1"), P("Times are simulated time. Limits come from the requirements.")]
    rows = []
    for i, title, *_ in C.SIL:
        for t in by[i]:
            for m in t["measurements"]:
                lim = " to ".join(f"{x:g}" for x in (m["lo"], m["hi"]) if x is not None)
                lim = lim if m["lo"] is not None and m["hi"] is not None else ("min. " if m["lo"] is not None else "max. ") + lim if lim else "-"
                rows.append((i, m["name"], f"{m['value']:g} {m['unit']}", lim, "ok" if m["ok"] else "NOT OK"))
    st += [table(["Test", "Quantity", "Value", "Limit", "Check"], rows, (18, 84, 28, 28, 16)), PageBreak(), P("All test cases", "h1")]
    rows = []
    for i, title, method, acc in C.SIL:
        for t in by[i]:
            name = t["test"].split("::")[1]
            text = t["title"] or re.sub(r"\[.*", "", name)[5:].replace("_", " ").capitalize() + "."
            par = re.search(r"\[(.{1,28})", name)
            rows.append((i, text + (f" ({par[1].rstrip(']')})" if par else ""), t["result"], f"{t['duration']:.2f} s"))
    st += [table(["Test", "Case", "Result", "Run time"], rows, (18, 118, 20, 18))]
    doc(ROOT / "07_DVPR/Test_Reports/SIL_Test_Report.pdf", "Test report SIL", st)


def failure_analysis():
    res = collections.defaultdict(lambda: True)
    for t in EV["tests"]:
        res[t["dvp"]] &= t["result"] == "passed"
    st = [P("Failure analysis", "title"), P("Defects found during development, in the form of an 8D report", "sub"),
          P("All seven defects are real defects of this project. They were found by tests, by calculation or by review before a board was built or software was released. No failure of hardware is reported, because no hardware has been tested.")]
    for i, title, by_, d2, d3, d4, d5, tests, d7 in C.FAILURES:
        proof = ", ".join(f"{t} {'passed' if res[t] else 'FAILED'}" for t in tests) if tests else "Calculation: all limits kept (sheet Input protection). Test HW-03 planned."
        st.append(KeepTogether([P(f"{i}  {title}", "h2"), table(["Step", "Content"], [
            ("Found by", by_), ("D2 Problem", d2), ("D3 Immediate action", d3), ("D4 Cause", d4), ("D5, D6 Correction", d5), ("Retest", proof), ("D7 Prevention", d7)], (36, 138)), Spacer(1, 6)]))
    doc(ROOT / "08_Validation/Failure_Analysis/Failure_Analysis_Report.pdf", "Failure analysis", st)


if __name__ == "__main__":
    block_diagram()
    architecture()
    test_report()
    failure_analysis()
    print("PDF documents written", datetime.datetime.now().strftime("%H:%M:%S"))

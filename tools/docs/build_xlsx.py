#!/usr/bin/env python3
"""Writes all workbooks from content.py, calc.py, design.py and the test evidence."""
import collections
import json
import pathlib
import re
import subprocess
import sys
import tempfile

from openpyxl import load_workbook

ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from tools.docs import calc, content as C                      # noqa: E402
from tools.docs.xl import FILL, Alignment, FormulaRule, book, header, row, section, sheet, status_colours    # noqa: E402
from tools.kicad import design as D                             # noqa: E402

EVID = json.loads((ROOT / "08_Validation/Test_Results/evidence.json").read_text())
BY = collections.defaultdict(list)
for t in EVID["tests"]:
    BY[t["dvp"]].append(t)
ALL_IDS = [t[0] for t in C.SIL] + [t[0] for t in C.BENCH]


def verdict(i):
    if i in BY:
        return "PASSED" if all(t["result"] == "passed" for t in BY[i]) else "FAILED"
    return "PLANNED"


def values(i):
    """The decisive measured values, the worst of each name."""
    out = {}
    for t in BY.get(i, []):
        for m in t["measurements"]:
            k = re.sub(r"^[A-Z]\d{4}(-\w\w)? ", "", m["name"])
            old = out.get(k)
            if old is None or (m["value"] < old["value"] if m["hi"] is None and m["lo"] is not None else m["value"] > old["value"]):
                out[k] = m
    return "; ".join(f"{k}: {m['value']:g} {m['unit']}".strip() for k, m in out.items())


def check():
    req = {r[0] for _, rs in C.SYSTEM for r in rs}
    used = {v for _, rs in C.SYSTEM for r in rs for v in r[5]}
    assert used <= set(ALL_IDS), used - set(ALL_IDS)
    assert set(BY) - {None} == {t[0] for t in C.SIL}, set(BY) ^ {t[0] for t in C.SIL}
    for f in C.DFMEA:
        assert set(f[12]) <= set(ALL_IDS), f
        assert set(re.findall(r"SYS-\d{3}", f[1])) <= req, f[1]
    for f in C.FAILURES:
        assert set(f[7]) <= set(ALL_IDS)


def requirements():
    wb = book()
    head = ["ID", "Title", "Requirement", "Source, reason", "Priority", "Verified by", "Status"]
    ws = sheet(wb, "System requirements", "System requirements", "Status: verified = all tests passed; partly = simulation passed, hardware test open; open = hardware test open", (10, 20, 66, 34, 9, 20, 11))
    header(ws, 5, head)
    r, stat = 6, collections.Counter()
    for sec, rows in C.SYSTEM:
        section(ws, r, sec, 7); r += 1
        for i, t, text, src, prio, ver in rows:
            v = {verdict(x) for x in ver}
            s = "failed" if "FAILED" in v else "verified" if v == {"PASSED"} else "open" if v == {"PLANNED"} else "partly"
            stat[s] += 1
            row(ws, r, [i, t, text, src, prio, ", ".join(ver), s], center=(5, 7)); r += 1
    status_colours(ws, f"G6:G{r}", good=["verified"], warn=["partly"], bad=["failed"], grey=["open"])
    ws.auto_filter.ref = f"A5:G{r - 1}"

    tr = sheet(wb, "Traceability", "Traceability matrix", "x = the test verifies the requirement", (10, 24) + (4.2,) * len(ALL_IDS))
    header(tr, 5, ["ID", "Title"] + ALL_IDS)
    for c in range(3, 3 + len(ALL_IDS)):
        tr.cell(5, c).alignment = Alignment(text_rotation=90, horizontal="center")
    tr.row_dimensions[5].height = 52
    k = 6
    for _, rows in C.SYSTEM:
        for i, t, *_x, ver in rows:
            row(tr, k, [i, t] + ["x" if a in ver else None for a in ALL_IDS], center=range(3, 3 + len(ALL_IDS))); k += 1
    row(tr, k, ["", "Result"] + [{"PASSED": "ok", "PLANNED": "-", "FAILED": "!"}[verdict(a)] for a in ALL_IDS], True, "sec", range(3, 3 + len(ALL_IDS)))
    wb.save(ROOT / "01_Requirements/System_Requirements.xlsx")

    wb = book()
    ws = sheet(wb, "Interfaces", "Interface requirements", "All external and internal interfaces of the TCU", (8, 20, 14, 14, 48, 50, 32, 30))
    header(ws, 5, ["ID", "Interface", "From", "To", "Electrical", "Protocol", "Fault reaction", "Connector"])
    for n, x in enumerate(C.INTERFACE, 6):
        row(ws, n, x)
    ws = sheet(wb, "CAN matrix", "CAN matrix", "Source: 04_Embedded_Software/CAN/vehicle.dbc, 500 kbit/s, Intel byte order", (12, 16, 16, 16, 8, 8, 10, 10, 22, 10, 12))
    header(ws, 5, ["Identifier", "Message", "Sender", "Signal", "Start bit", "Length", "Factor", "Offset", "Range", "Unit", "Cycle"])
    cyc = {"ENGINE_1": "20 ms", "SPEED_1": "20 ms", "BODY_1": "100 ms", "ODO_1": "100 ms", "TCU_STATUS": "500 ms"}
    msg, n = None, 6
    for ln in (ROOT / "04_Embedded_Software/CAN/vehicle.dbc").read_text().splitlines():
        if m := re.match(r"BO_ (\d+) (\w+): \d+ (\w+)", ln):
            msg = m
        elif m := re.match(r' SG_ (\w+) : (\d+)\|(\d+)@1\+ \(([\d.]+),(-?[\d.]+)\) \[([^\]]*)\] "([^"]*)"', ln):
            row(ws, n, [f"0x{int(msg[1]):03X}", msg[2], msg[3], m[1], int(m[2]), int(m[3]), float(m[4]), float(m[5]), m[6].replace("|", " to "), m[7], cyc.get(msg[2], "on request")]); n += 1
    ws = sheet(wb, "Cloud messages", "Cloud messages (JSON)", "Topic: tcu/<VIN>/<name>. Missing signals are left out, never replaced by a default value.", (14, 26, 52, 18, 30))
    header(ws, 5, ["Name", "Field", "Meaning", "Unit", "Left out when"])
    for n, x in enumerate(C.CLOUD, 6):
        row(ws, n, x)
    ws = sheet(wb, "Connector J1", "Vehicle connector J1", "Molex Micro-Fit 3.0, 8 pins, 43045-0812; mating housing 43025-0800", (8, 14, 50, 20))
    header(ws, 5, ["Pin", "Signal", "Description", "Current"])
    j1 = next(p for p in D.PARTS if p.ref == "J1")
    desc = {"VIN_12V": ("Permanent supply, 12 V", "up to 2 A"), "GND": ("Ground", "up to 2 A"), "CANH_EXT": ("CAN high", "< 0.1 A"), "CANL_EXT": ("CAN low", "< 0.1 A")}
    for n, (pin, net) in enumerate(sorted(j1.nets.items()), 6):
        row(ws, n, [int(pin), (net or "not used").replace("_EXT", ""), *desc.get(net, ("Reserved", "-"))])
    wb.save(ROOT / "01_Requirements/Interface_Requirements.xlsx")
    return stat


def natural(ref):
    m = re.match(r"([A-Z]+)(\d+)", ref)
    return m[1], int(m[2])


def bom():
    wb = book()
    ws = sheet(wb, "BOM", "Bill of materials", "Quantities for one unit. Prices and stock are not included: request them from the suppliers. Check every number against the current data sheet before ordering.",
               (6, 30, 6, 16, 44, 18, 26, 26, 30, 28, 36))
    header(ws, 5, ["Pos.", "References", "Qty", "Value", "Specification", "Manufacturer", "Part number", "Package", "Suppliers", "Qualification", "Alternative"])
    groups = collections.OrderedDict()
    for p in D.PARTS:
        if p.mpn:
            groups.setdefault((p.mfr, p.mpn), []).append(p)
    order = ["U", "Q", "D", "L", "FB", "Y", "F", "J", "MOD", "C", "R", "TH"]
    n = 6
    for (mfr, mpn), ps in sorted(groups.items(), key=lambda g: (order.index(natural(g[1][0].ref)[0]), natural(g[1][0].ref)[1])):
        p = ps[0]
        row(ws, n, [n - 5, ", ".join(q.ref for q in sorted(ps, key=lambda q: natural(q.ref))), len(ps), p.value, p.desc, mfr, mpn, p.fp.split(":")[-1] or "Module",
                    "SIMCom distributor" if p.ref == "MOD1" else "Digi-Key, Mouser, Farnell, LCSC", p.aec or "-", p.alt or "-"], center=(1, 3)); n += 1
    row(ws, n, ["", "Total", f"=SUM(C6:C{n - 1})"] + [""] * 8, True, "sec", (3,))
    ws.auto_filter.ref = f"A5:K{n - 1}"
    ext = sheet(wb, "Accessories", "Parts outside the board", "", (34, 6, 60))
    header(ext, 5, ["Part", "Qty", "Purpose"])
    for k, x in enumerate([("Active GNSS antenna, 3.3 V, U.FL or SMA with adapter", 1, "Position"), ("LTE antenna 698 to 2690 MHz", 2, "Main and diversity antenna at the module"), ("SIM card with data tariff", 1, "Cellular network"),
                           ("Molex 43025-0800 with contacts 43030", 1, "Mating connector for J1"), ("Nucleo-G431RB with MCP2562FD board", 1, "Development before the custom board is available")], 6):
        row(ext, k, x)
    wb.save(ROOT / "03_Electronic_Design/BOM.xlsx")
    return n - 6, sum(len(g) for g in groups.values())


SELECT = [
 ("Microcontroller", [("Flash for application and boot loader", 3), ("CAN FD controller", 5), ("UART count", 4), ("Supply current", 3), ("Free tools, Nucleo board", 4)],
  [("STM32G431RB", (4, 5, 5, 4, 5), "One FDCAN, 128 KB, 170 MHz, Nucleo board"), ("STM32F103C8", (2, 2, 3, 4, 4), "Only classic CAN, 64 KB; used for the Wokwi simulation"), ("NXP S32K144", (5, 5, 4, 3, 3), "Automotive qualified, better for series production"), ("ESP32", (5, 2, 4, 2, 4), "Classic CAN only, wireless not needed")],
  "STM32G431RB. For series production S32K144 or an AEC-Q100 STM32 should be compared again."),
 ("CAN transceiver", [("CAN FD 5 Mbit/s", 4), ("Separate logic supply (VIO)", 4), ("Standby with wake-up", 5), ("Robust against bus faults", 4)],
  [("MCP2562FD", (5, 5, 5, 4), "Required by info.md; the FD version keeps CAN FD possible"), ("TJA1051T/3", (5, 5, 2, 5), "No standby with wake-up"), ("TCAN1042HGV", (5, 5, 5, 5), "Very good second source"), ("SN65HVD230", (1, 3, 2, 2), "3.3 V, classic CAN only")],
  "MCP2562FD-E/SN, second source TCAN1042HGV."),
 ("Cellular modem", [("LTE with 2G/3G fallback", 4), ("MQTT and HTTPS in the module", 5), ("Documentation of AT commands", 4), ("Module on carrier board available", 4)],
  [("SIM7600G-H", (5, 5, 4, 5), "Worldwide bands, required by info.md"), ("Quectel EG25-G", (5, 5, 5, 4), "Second source, other AT commands for MQTT"), ("SIM7080G", (2, 4, 3, 4), "LTE-M and NB-IoT only, lower current"), ("SIM800L", (0, 2, 3, 5), "2G only, networks are being switched off")],
  "SIM7600G-H on a carrier board: SIM holder, antennas and RF layout are already tested."),
 ("GNSS receiver", [("Sensitivity and constellations", 5), ("Supply current", 4), ("NMEA by UART", 4), ("Small module", 3)],
  [("MAX-M10S", (5, 5, 5, 5), "Four constellations, low current"), ("NEO-6M", (2, 2, 5, 3), "Old, GPS only, very common on boards"), ("L76K", (4, 4, 5, 4), "Low price"), ("GNSS of the SIM7600", (4, 2, 3, 5), "No position while the modem is off")],
  "MAX-M10S. The firmware also works with any other receiver that sends NMEA at 9600 baud."),
 ("Modem converter", [("60 V input", 5), ("3 A output", 5), ("Enable input", 4), ("Efficiency", 3)],
  [("TPS54360B-Q1", (5, 5, 5, 3), "3.5 A, Q1 version available"), ("LMR14030-Q1", (3, 4, 5, 3), "40 V only"), ("LM2596", (2, 4, 3, 1), "Large, 150 kHz"), ("LMR33630-Q1", (2, 4, 5, 5), "36 V, synchronous")],
  "TPS54360B-Q1: the input protection clamps at 53.3 V, so a 60 V part is needed."),
 ("Reverse-polarity protection", [("Voltage drop", 4), ("Voltage rating", 5), ("Own current in sleep", 4), ("Cost and simplicity", 3)],
  [("P-MOSFET SQD40P10-40L", (4, 5, 5, 4), "100 V, 40 mOhm, no own current"), ("Schottky diode", (1, 4, 5, 5), "0.5 V drop and heat"), ("Ideal-diode controller LM74700", (5, 4, 3, 2), "Best drop, more parts and own current")],
  "P-MOSFET. The drop at 1.3 A is below 0.1 V."),
]


def selection():
    wb = book()
    ws = sheet(wb, "Selection", "Component selection", "Points 0 (not suitable) to 5 (very good) times weight. The points are engineering judgement; they can be changed and the result is calculated again.", (30, 10, 10, 10, 10, 10, 11, 60))
    r = 5
    for name, crit, opts, res in SELECT:
        header(ws, r, [name] + [c for c, _ in crit] + [""] * (5 - len(crit)) + ["Result", "Remark"]); ws.row_dimensions[r].height = 56
        row(ws, r + 1, ["Weight"] + [w for _, w in crit] + [""] * (5 - len(crit)) + [f"=SUM(B{r + 1}:F{r + 1})*5", "Best possible result"], fill="sec", center=range(2, 8))
        for k, (o, pts, rem) in enumerate(opts, r + 2):
            row(ws, k, [o] + list(pts) + [""] * (5 - len(pts)) + [f"=SUMPRODUCT(B{r + 1}:F{r + 1},B{k}:F{k})", rem], center=range(2, 8))
        e = r + 1 + len(opts)
        ws.conditional_formatting.add(f"G{r + 2}:G{e}", FormulaRule(formula=[f"G{r + 2}=MAX(G${r + 2}:G${e})"], fill=FILL["good"]))
        row(ws, e + 1, ["Decision: " + res] + [""] * 7, True)
        ws.merge_cells(start_row=e + 1, start_column=1, end_row=e + 1, end_column=8)
        ws.row_dimensions[e + 1].height = 18
        r = e + 4
    ws.freeze_panes = None
    ws.print_title_rows = None
    wb.save(ROOT / "03_Electronic_Design/Component_Selection.xlsx")


def calculations():
    wb = book()
    cell, where = {}, []
    for s, rows in calc.CALC:
        for n, x in enumerate(rows, 6):
            if x[0]:
                cell[x[0]] = (s, n)
    for s, rows in calc.CALC:
        ws = sheet(wb, s, "Electrical calculation: " + s.lower(), "Yellow cells are inputs and can be changed. Everything else is calculated from them.", (52, 14, 12, 16, 10, 62))
        header(ws, 5, ["Quantity", "Value", "Unit", "Limit", "Check", "Remark"])
        for n, x in enumerate(rows, 6):
            name, label, v, unit, note = x[:5]
            lim = x[5] if len(x) > 5 else None
            if name is None:
                section(ws, n, label, 6)
                continue
            if isinstance(v, str):
                v = re.sub(r"\{(\w+)\}", lambda m: f"B{cell[m[1]][1]}" if cell[m[1]][0] == s else f"'{cell[m[1]][0]}'!B{cell[m[1]][1]}", v)
            text = chk = ""
            if lim:
                text = f"{lim[1]:g} to {lim[2]:g}" if lim[0] == "between" else f"{'max.' if lim[0] == '<=' else 'min.'} {lim[1]:g}"
                chk = f'=IF(AND(B{n}>={lim[1]},B{n}<={lim[2]}),"ok","NOT OK")' if lim[0] == "between" else f'=IF(B{n}{lim[0]}{lim[1]},"ok","NOT OK")'
            row(ws, n, [label, v, unit, text, chk, note], center=(5,))
            ws.cell(n, 2).number_format = "0.00" if isinstance(v, str) else "General"
            if name in ("r_cu", "rho", "r_q1", "r_con"):
                ws.cell(n, 2).number_format = "0.0000"
            if not isinstance(v, str):
                ws.cell(n, 2).fill = FILL["input"]
        status_colours(ws, f"E6:E{n}", good=["ok"], bad=["NOT OK"])
    wb.save(ROOT / "03_Electronic_Design/Electrical_Calculations.xlsx")

    # measurement record: calculated values are copied as numbers after LibreOffice has calculated them
    return cell


def dfmea():
    wb = book()
    w = (5, 24, 26, 24, 26, 5, 28, 30, 5, 28, 5, 7, 36, 24, 14, 5, 5, 5, 7)
    ws = sheet(wb, "DFMEA", "Design FMEA of the TCU", "Method: AIAG & VDA FMEA Handbook 2019. S, O, D from 1 to 10; AP = action priority (H, M, L), calculated. Values after the action are given only when the action is proven.", w)
    header(ws, 5, ["No.", "Element", "Function, requirement", "Failure mode", "Effect", "S", "Cause", "Prevention", "O", "Detection", "D", "AP", "Action", "Status", "Tests", "S new", "O new", "D new", "AP new"])

    def ap(s, o, d):
        return (f'=IF({s}="","",IF({s}>=9,IF({o}>=6,"H",IF({o}>=4,IF({d}>=2,"H","M"),IF({o}>=2,IF({d}>=7,"H",IF({d}>=5,"M","L")),"L"))),'
                f'IF({s}>=7,IF({o}>=8,"H",IF({o}>=6,IF({d}>=2,"H","M"),IF({o}>=4,IF({d}>=7,"H","M"),IF({o}>=2,IF({d}>=5,"M","L"),"L")))),'
                f'IF({s}>=4,IF({o}>=8,IF({d}>=5,"H","M"),IF({o}>=6,IF({d}>=2,"M","L"),IF({o}>=4,IF({d}>=7,"M","L"),"L"))),'
                f'IF({s}>=2,IF({o}>=8,IF({d}>=5,"M","L"),"L"),"L")))))')
    for n, f in enumerate(C.DFMEA, 6):
        new = f[13] or ("", "", "")
        row(ws, n, [n - 5, *f[:4], f[4], f[5], f[6], f[7], f[8], f[9], ap(f"F{n}", f"I{n}", f"K{n}"), f[10], f[11], ", ".join(f[12]), *new, ap(f"P{n}", f"Q{n}", f"R{n}")],
            center=(1, 6, 9, 11, 12, 16, 17, 18, 19))
    for col in "LS":
        status_colours(ws, f"{col}6:{col}{n}", good=["L"], warn=["M"], bad=["H"])
    ws.auto_filter.ref = f"A5:S{n}"
    sm = sheet(wb, "Summary", "Summary", "Counts are calculated from the sheet DFMEA", (44, 14, 14))
    header(sm, 5, ["Action priority", "First rating", "After proven actions"])
    for k, x in enumerate("HML", 6):
        row(sm, k, [{"H": "High", "M": "Medium", "L": "Low"}[x], f"=COUNTIF(DFMEA!L6:L{n},\"{x}\")", f'=COUNTIFS(DFMEA!S6:S{n},"{x}")+COUNTIFS(DFMEA!L6:L{n},"{x}",DFMEA!S6:S{n},"")'], center=(2, 3))
    rt = sheet(wb, "Rating", "Rating scales (short form)", "The complete tables are in the AIAG & VDA handbook", (8, 50, 50, 50))
    header(rt, 5, ["Points", "Severity", "Occurrence", "Detection"])
    for k, x in enumerate([("9-10", "Danger for persons, other control units or legal conformity", "No experience, no proven prevention", "No test planned, or detection unlikely"), ("7-8", "TCU without function", "Little experience, prevention not proven", "Test planned, method not proven"),
                           ("4-6", "Reduced function: no position, no connection, wrong data", "Known design, prevention partly proven", "Test with proven method after design freeze"), ("2-3", "Small disturbance", "Proven design, calculated and tested", "Automatic test before every release"), ("1", "No effect", "Failure excluded by prevention", "Failure cannot occur or is always detected")], 6):
        row(rt, k, x, center=(1,))
    wb.save(ROOT / "06_DFMEA/TCU_DFMEA.xlsx")


def dvpr():
    wb = book()
    ws = sheet(wb, "DVP&R", "Design verification plan and report", "PASSED = executed and proven by evidence.json (software in the loop, no hardware). PLANNED = needs hardware, not executed.",
               (9, 28, 24, 40, 42, 8, 22, 13, 12, 46, 34))
    header(ws, 5, ["Test", "Title", "Requirements", "Method, set-up", "Acceptance", "Samples", "Equipment", "Date", "Result", "Measured", "Evidence, remark"])
    req = collections.defaultdict(list)
    for _, rows in C.SYSTEM:
        for r in rows:
            for v in r[5]:
                req[v].append(r[0])
    n = 6
    section(ws, n, "Automated tests: firmware on the PC with virtual vehicle, modem and cloud", 11); n += 1
    for i, t, m, a in C.SIL:
        row(ws, n, [i, t, ", ".join(req[i]), m, a, 1, "Software in the loop", EVID["date"][:10], verdict(i), values(i) or f"{len(BY[i])} test case(s) passed", "07_DVPR/Test_Reports/SIL_Test_Report.pdf"], center=(6, 8, 9)); n += 1
    section(ws, n, "Tests with hardware: not executed, no sample exists yet", 11); n += 1
    for i, t, spec, m, a, s, eq in C.BENCH:
        row(ws, n, [i, t, ", ".join(req[i]), f"{spec}\n{m}", a, s, eq, "", "PLANNED", "", "Enter date, result, measured values and report here"], center=(6, 8, 9)); n += 1
    status_colours(ws, f"I6:I{n}", good=["PASSED"], bad=["FAILED"], grey=["PLANNED"])
    ws.auto_filter.ref = f"A5:K{n - 1}"
    sm = sheet(wb, "Summary", "Summary", "Calculated from the sheet DVP&R", (30, 12))
    header(sm, 5, ["Result", "Tests"])
    for k, x in enumerate(("PASSED", "FAILED", "PLANNED"), 6):
        row(sm, k, [x, f"=COUNTIF('DVP&R'!I6:I{n},\"{x}\")"], center=(2,))
    wb.save(ROOT / "07_DVPR/TCU_DVPR.xlsx")


def measurements(calculated):
    wb = book()
    ws = sheet(wb, "Measurements", "Measurement record", "No measurement has been made yet: no board exists. Fill in the yellow cells. Calculated values come from Electrical_Calculations.xlsx.", (8, 34, 46, 26, 13, 9, 13, 13, 13, 12, 30))
    header(ws, 5, ["No.", "Quantity", "Condition", "Measuring point", "Calculated", "Unit", "Sample 1", "Sample 2", "Sample 3", "Deviation", "Instrument, date, name"])
    for n, (i, q, ref, unit, cond, pt) in enumerate(calc.MEASURE, 6):
        v = calculated.get(ref) if ref else None
        row(ws, n, [i, q, cond, pt, round(v, 3 if abs(v) < 10 else 0) if v is not None else "", unit, None, None, None, f'=IF(OR(E{n}="",COUNT(G{n}:I{n})=0),"",AVERAGE(G{n}:I{n})/E{n}-1)', None], center=(5, 6, 10))
        ws.cell(n, 10).number_format = "0 %"
        for c in (7, 8, 9, 11):
            ws.cell(n, c).fill = FILL["input"]
    wb.save(ROOT / "08_Validation/Measurements/Measurement_Record.xlsx")


def main():
    check()
    s = requirements()
    b = bom()
    selection()
    cell = calculations()
    dfmea()
    dvpr()
    with tempfile.TemporaryDirectory() as t:
        subprocess.run(["soffice", f"-env:UserInstallation=file://{t}/p", "--headless", "--convert-to", "xlsx", "--outdir", t, str(ROOT / "03_Electronic_Design/Electrical_Calculations.xlsx")], check=True, capture_output=True)
        wb = load_workbook(f"{t}/Electrical_Calculations.xlsx", data_only=True)
        val = {k: wb[s_].cell(n, 2).value for k, (s_, n) in cell.items()}
        bad = [(ws.title, ws.cell(r, 1).value, ws.cell(r, 2).value) for ws in wb for r in range(6, ws.max_row + 1) if ws.cell(r, 5).value == "NOT OK"]
    measurements(val)
    (ROOT / "build").mkdir(exist_ok=True)
    (ROOT / "build/calc.json").write_text(json.dumps(val, indent=1))
    print("requirements:", dict(s), " BOM lines/parts:", b, "\nchecks not ok:", bad)
    print({k: round(v, 3) for k, v in val.items() if k in ("iin12", "iin9p", "dv", "vo1", "fsw", "ripple1", "fco", "dip", "vmin1", "vo2", "tj3t", "tj3e", "tj3j", "tj1", "tj2", "tjq", "s_tot", "days", "fuse_use", "i33", "i33_max")})


if __name__ == "__main__":
    main()

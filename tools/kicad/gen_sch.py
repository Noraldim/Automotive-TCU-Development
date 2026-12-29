#!/usr/bin/env python3
"""Generates the hierarchical KiCad 9 schematic from design.py."""
import copy
import json
import os
import math
import pathlib
import shutil
import sys
import uuid

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[2]))
from tools.kicad import design as D                      # noqa: E402
from tools.kicad.sexpr import Q, dump                    # noqa: E402
from tools.kicad.symlib import library, pins, symbol     # noqa: E402

G = 2.54
OUT = pathlib.Path(__file__).resolve().parents[2] / "03_Electronic_Design/KiCad"
NAME, NS = "tcu", uuid.UUID("6f2f3e0a-1111-4c55-9b0e-7c0f00000001")
POWER = {"GND", "+3V3", "+5V"}
ROOT = str(uuid.uuid5(NS, "root"))
DATE = "2026-12-29"


def uid(*k):
    return Q(uuid.uuid5(NS, "/".join(map(str, k))))


def effects(size=1.27, justify=None, hide=False):
    e = ["effects", ["font", ["size", size, size]]]
    if justify:
        e.append(["justify", *justify.split()])
    if hide:
        e.append(["hide", "yes"])
    return e


def prop(name, val, x, y, ang=0, **k):
    return ["property", Q(name), Q(val), ["at", round(x, 3), round(y, 3), ang], effects(**k)]


def turn(x, y, a):
    r = math.radians(a)
    return x * math.cos(r) - y * math.sin(r), x * math.sin(r) + y * math.cos(r)


class Sheet:
    def __init__(self, key, title, paper, page):
        self.key, self.title, self.paper, self.page = key, title, paper, page
        self.uuid = str(uid("sheet", key)) if key else ROOT
        self.path = f"/{ROOT}" + (f"/{self.uuid}" if key else "")
        self.libs, self.items, self.n = {}, [], 0
        self.pin = {}

    def use(self, lib_id):
        """Registers a symbol and returns its name in the project library."""
        local = "tcu:" + lib_id.split(":")[1]
        if local not in self.libs:
            s = copy.deepcopy(symbol(lib_id))
            s[1] = Q(local)
            self.libs[local] = s
        return local

    def text(self, t, x, y, size=2.0, bold=False):
        f = ["font", ["size", size, size]] + ([["bold", "yes"]] if bold else [])
        self.items.append(["text", Q(t), ["exclude_from_sim", "no"], ["at", x, y, 0], ["effects", f, ["justify", "left", "bottom"]], ["uuid", uid(self.key, "text", x, y)]])

    def wire(self, a, b):
        self.items.append(["wire", ["pts", ["xy", *a], ["xy", *b]], ["stroke", ["width", 0], ["type", "default"]], ["uuid", uid(self.key, "wire", a, b)]])

    def symbol(self, lib, ref, value, x, y, rot, footprint="", props=(), hide_ref=False, dnp=False, ref_at=None, val_at=None, just="left", board=True, bom=True):
        local = self.use(lib)
        ta = 90 if rot in (90, 270) else 0          # keeps the texts of rotated symbols horizontal
        just = "right" if rot == 90 and just else just
        ps = [prop("Reference", ref, *(ref_at or (x, y - 3)), ta, justify=just, hide=hide_ref),
              prop("Value", value, *(val_at or (x, y + 3)), ta, justify=just, hide=hide_ref and lib.endswith("PWR_FLAG")),
              prop("Footprint", "tcu:" + footprint.split(":")[1] if footprint else "", x, y, hide=True), prop("Datasheet", "", x, y, hide=True), prop("Description", "", x, y, hide=True)]
        ps += [prop(k, v, x, y, hide=True) for k, v in props if v]
        self.items.append(["symbol", ["lib_id", Q(local)], ["at", x, y, rot], ["unit", 1], ["exclude_from_sim", "no"], ["in_bom", "yes" if bom else "no"],
                           ["on_board", "yes" if board else "no"], ["dnp", "yes" if dnp else "no"], ["uuid", uid("sym", ref)], *ps,
                           *[["pin", Q(n), ["uuid", uid("pin", ref, n)]] for n in dict.fromkeys(p[0] for p in pins(lib))],
                           ["instances", ["project", Q(NAME), ["path", Q(self.path), ["reference", Q(ref)], ["unit", 1]]]]])

    def power(self, net, x, y, d):
        """d: direction the wire leaves the part, in schematic coordinates."""
        self.n += 1
        up = net != "GND"
        rot = {(0, -1): 0 if up else 180, (0, 1): 180 if up else 0, (1, 0): 270 if up else 90, (-1, 0): 90 if up else 270}[d]
        vx, vy = x + d[0] * 5.0, y + d[1] * 3.8
        self.symbol(f"power:{net}", f"#PWR{self.page}{self.n:02d}", net, x, y, rot, hide_ref=True, ref_at=(x, y),
                    val_at=(vx - (1.2 if d[0] == 0 else 0.5), vy + (0.4 if d[1] < 0 else 0)), just=None, board=True)

    def label(self, net, x, y, d, glob):
        ang, just = {(1, 0): (0, "left"), (0, -1): (90, "left"), (-1, 0): (180, "right"), (0, 1): (270, "right")}[d]
        it = ["global_label" if glob else "label", Q(net)] + ([["shape", "bidirectional"]] if glob else [])
        it += [["at", x, y, ang], effects(justify=just if glob else just + " bottom"), ["uuid", uid(self.key, "lab", net, x, y)]]
        if glob:
            it.append(["property", Q("Intersheetrefs"), Q("${INTERSHEET_REFS}"), ["at", x, y, 0], effects(hide=True)])
        self.items.append(it)

    def tail(self, net, at, d, multi):
        if net in POWER:
            self.power(net, *at, d)
        else:
            self.label(net, *at, d, net in multi)

    def write(self, f):
        doc = ["kicad_sch", ["version", "20250114"], ["generator", Q("tcu_gen_sch")], ["generator_version", Q("9.0")], ["uuid", Q(self.uuid if not self.key else str(uid("file", self.key)))],
               ["paper", Q(self.paper)],
               ["title_block", ["title", Q(f"Automotive TCU - {self.title}")], ["date", Q(DATE)], ["rev", Q("A1")], ["company", Q("Automotive TCU Development")],
                ["comment", 1, Q("Generated from tools/kicad/design.py")]],
               ["lib_symbols", *self.libs.values()], *self.items]
        if not self.key:
            doc += [["sheet_instances", ["path", Q("/"), ["page", Q("1")]]], ["embedded_fonts", "no"]]
        f.write_text(dump(doc) + "\n")


def place(s, p, multi):
    x, y = round(p.at[0] * G, 3), round(p.at[1] * G, 3)
    props = [("MPN", p.mpn), ("Manufacturer", p.mfr)]
    if p.ref in D.NOT_ON_PCB or p.lib.startswith("Mechanical"):
        s.symbol(p.lib, p.ref, p.value, x, y, 0, p.fp, props, ref_at=(x + 3, y - 1), val_at=(x + 3, y + 1.5), board=p.ref not in D.NOT_ON_PCB, bom=bool(p.mpn))
        return
    pp = pins(p.lib)
    pos = {}
    for num, name, typ, px, py, ang, ln, hid in pp:
        rx, ry = turn(px, py, p.rot)
        ox, oy = turn(*turn(-1, 0, ang), p.rot)
        pos[num] = (round(x + rx, 3), round(y - ry, 3), (round(ox), round(-oy)), typ)
    xs, ys = [v[0] for v in pos.values()], [v[1] for v in pos.values()]
    small = len(pos) <= 2
    vertical = small and max(ys) - min(ys) > max(xs) - min(xs)
    tops = [v[0] for v in pos.values() if v[2] == (0, -1)]
    if p.lib.endswith("TestPoint"):
        ra, va = (x + 2, y - 3.5), (x + 2, y - 1.2)
    elif vertical:
        ra, va = (x + 2.6, y - 1.3), (x + 2.6, y + 1.3)
    elif small:
        ra, va = (x - 2.5, y - 5.2), (x - 2.5, y - 2.9)
    elif len(pos) == 3 or p.ref in ("D5", "L3"):
        ra, va = (x + 4.2, y + 2.2), (x + 4.2, y + 4.6)
        if p.ref == "Q1":
            ra, va = (x - 3, y - 7.6), (x - 3, y - 5.2)
        if p.ref == "L3":
            ra, va = (x - 3.5, y + 6.5), (x - 3.5, y + 8.9)
        if p.lib.startswith("Connector_Generic"):
            ra, va = (x - 1, min(ys) - 5.2), (x - 1, min(ys) - 2.9)
    elif tops:
        ra, va = (max(tops) + 4.5, min(ys) + 0.8), (max(tops) + 4.5, min(ys) + 3.1)
    else:
        ra, va = (min(xs) + 3.5, min(ys) - 6.0), (min(xs) + 3.5, min(ys) - 3.7)
    s.symbol(p.lib, p.ref, p.value, x, y, p.rot, p.fp, props, dnp=p.dnp, ref_at=ra, val_at=va, bom=bool(p.mpn))
    done = set()
    for num, (px, py, d, typ) in pos.items():
        net = p.nets.get(num)
        s.pin[f"{p.ref}.{num}"] = (px, py, d, net)
        if (px, py) in done or f"{p.ref}.{num}" in WIRED:
            done.add((px, py))
            continue
        done.add((px, py))
        if net is None:
            if typ != "no_connect":
                s.items.append(["no_connect", ["at", px, py], ["uuid", uid("nc", p.ref, num)]])
            continue
        n = D.STUB.get(f"{p.ref}.{num}", 1) * G
        e = (round(px + d[0] * n, 3), round(py + d[1] * n, 3))
        s.wire((px, py), e)
        s.tail(net, e, d, multi)


WIRED = {x for w in D.WIRES for x in w[0].split()}


def bus(s, spec, line, end, multi):
    """Draws a net as one straight line with a branch to every pin."""
    pts = [s.pin[k] for k in spec.split()]
    net = pts[0][3]
    assert net and all(q[3] == net for q in pts), f"{spec}: different nets"
    hor, c = line[0] == "y", round(float(line[1:]) * G, 3)
    on = []                                         # positions along the line
    ends = []
    for px, py, d, _ in pts:
        along, across = (px, py) if hor else (py, px)
        if abs(across - c) < 0.01:
            on.append(along)
            ends.append((along, True))
            continue
        side = d[0] if hor else d[1]                # pin leaves parallel to the line: step out first
        if side:
            q = round(along + side * G, 3)
            s.wire((px, py), (q, across) if hor else (across, q))
            along = q
        s.wire((along, across) if hor else (across, along), (along, c) if hor else (c, along))
        on.append(along)
        ends.append((along, False))
    lo, hi = min(on), max(on)
    tail = {"R": (hi, (1, 0)), "L": (lo, (-1, 0)), "up": (lo, (0, -1)), "down": (hi, (0, 1))}.get(end)
    stops = set(on)
    if tail:
        t = round(tail[0] + (tail[1][0] + tail[1][1]) * G, 3)
        stops.add(t)
    if end == "mid":
        t = round(round((lo + hi) / 2 / 1.27) * 1.27, 3)
        stops.add(t)
        tail = (t, (0, 1) if hor else (1, 0))
    seq = sorted(stops)
    for a, b in zip(seq, seq[1:]):
        s.wire((a, c) if hor else (c, a), (b, c) if hor else (c, b))
    for v in seq:
        n = sum(1 for e in ends if e[0] == v) + (v != seq[0]) + (v != seq[-1])
        if n > 2:
            s.items.append(["junction", ["at", *((v, c) if hor else (c, v))], ["diameter", 0], ["color", 0, 0, 0, 0], ["uuid", uid(s.key, "j", net, v, c)]])
    if tail:
        s.tail(net, (t, c) if hor else (c, t), tail[1], multi)
    else:                                           # name on the wire
        a, b = max(zip(seq, seq[1:]), key=lambda q: q[1] - q[0])
        a = min(round(a + 1.27, 3), b)
        s.label(net, *((a, c) if hor else (c, b)), (1, 0) if hor else (0, -1), net in multi)


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    used = {}
    for p in D.PARTS:
        for n in p.nets.values():
            if n:
                used.setdefault(n, set()).add(p.sheet)
    multi = {n for n, s in used.items() if len(s) > 1}
    sheets = {k: Sheet(k, t, paper, i + 2) for i, (k, (t, paper)) in enumerate(D.SHEETS.items())}
    for p in D.PARTS:
        place(sheets[p.sheet], p, multi)
    where = {p.ref: p.sheet for p in D.PARTS}
    for spec, line, end in D.WIRES:
        bus(sheets[where[spec.split(".")[0]]], spec, line, end, multi)

    s = sheets["power"]
    for t, x, y in [("12 V input, fuse, TVS, reverse-polarity protection, EMC filter", 12, 9), ("Modem rail 3.8 V / 3 A, switched by MDM_EN", 12, 37),
                    ("Always-on 5 V (CAN transceiver, 3.3 V LDO)", 98, 37), ("3.3 V logic supply", 12, 80), ("Switched GNSS supply", 48, 80),
                    ("Battery sense 11:1, test points", 84, 77)]:
        s.text(t, x * G, y * G, 2.5, True)
    k = 0
    for key, names in D.FLAGS.items():
        sh, y = sheets[key], {"A3": 106, "A4": 74}[sheets[key].paper] * G
        for i, n in enumerate(names):
            k, x = k + 1, (14 + i * 9) * G
            sh.symbol("power:PWR_FLAG", f"#FLG{k:02d}", "PWR_FLAG", x, y, 0, hide_ref=True)
            sh.wire((x, y), (x, y + G))
            if n in POWER:
                sh.power(n, x, round(y + G, 3), (0, 1))
            else:
                sh.label(n, x, round(y + G, 3), (0, 1), n in multi)
        sh.text("ERC power flags", 12 * G, y - 3 * G, 1.8)
    m = sheets["mcu"]
    for t, x, y in [("Reset, SWD", 12, 11), ("Crystal", 14, 37), ("Decoupling", 90, 11), ("Status LEDs", 18, 60), ("Board temperature", 48, 83), ("OTA staging flash", 88, 71)]:
        m.text(t, x * G, y * G, 2.5, True)
    m.text("PB8 is BOOT0 at reset, therefore CAN uses PA11/PA12", 97 * G, 60 * G, 1.6)
    c = sheets["can"]
    c.text("CAN FD transceiver, common-mode choke, split termination, ESD protection", 10 * G, 8 * G, 2.5, True)
    c.text("The TCU is normally a stub node. Cut JP1 and JP2 when both bus ends are already terminated.", 10 * G, 60 * G, 1.6)
    r = sheets["radio"]
    for t, x, y in [("Modem UART level shifter", 12, 9), ("SIM7600 carrier module", 56, 9), ("PWRKEY", 48, 42), ("GNSS receiver and active antenna", 88, 11)]:
        r.text(t, x * G, y * G, 2.5, True)

    root = Sheet("", "Overview", "A4", 1)
    root.text("Automotive Telematics Control Unit", 25.4, 27, 5, True)
    root.text("12 V input  >  protection  >  3.8 V modem rail, 5 V and 3.3 V always-on\\nSTM32G431 with CAN FD, SIM7600 LTE modem and MAX-M10S GNSS".replace("\\n", "\n"), 25.4, 40, 2.2)
    for i, (k, sh) in enumerate(sheets.items()):
        x, y, w, h = 25.4 + (i % 2) * 114.3, 58.42 + (i // 2) * 50.8, 91.44, 30.48
        root.items.append(["sheet", ["at", x, y], ["size", w, h], ["exclude_from_sim", "no"], ["in_bom", "yes"], ["on_board", "yes"], ["dnp", "no"],
                           ["stroke", ["width", 0.3], ["type", "solid"]], ["fill", ["color", 0, 0, 0, 0.0]], ["uuid", Q(sh.uuid)],
                           ["property", Q("Sheetname"), Q(sh.title), ["at", x, y - 0.8, 0], effects(2.2, "left bottom")],
                           ["property", Q("Sheetfile"), Q(f"{k}.kicad_sch"), ["at", x, y + h + 0.8, 0], effects(1.27, "left top")],
                           ["instances", ["project", Q(NAME), ["path", Q(f"/{ROOT}"), ["page", Q(str(i + 2))]]]]])
        sh.write(OUT / f"{k}.kicad_sch")
    root.write(OUT / f"{NAME}.kicad_sch")

    # project-local symbol library, so the project opens without the KiCad libraries
    libs = {}
    for sh in sheets.values():
        libs.update(sh.libs)
    lib = ["kicad_symbol_lib", ["version", "20241209"], ["generator", Q("tcu_gen_sch")], ["generator_version", Q("9.0")]]
    for k, v in sorted(libs.items()):
        v = copy.deepcopy(v)
        v[1] = Q(k.split(":")[1])
        lib.append(v)
    (OUT / "tcu.kicad_sym").write_text(dump(lib) + "\n")
    (OUT / "sym-lib-table").write_text('(sym_lib_table\n  (version 7)\n  (lib (name "tcu")(type "KiCad")(uri "${KIPRJMOD}/tcu.kicad_sym")(options "")(descr "Symbols of this project"))\n)\n')
    (OUT / "fp-lib-table").write_text('(fp_lib_table\n  (version 7)\n  (lib (name "tcu")(type "KiCad")(uri "${KIPRJMOD}/tcu.pretty")(options "")(descr "Footprints of this project"))\n)\n')
    (OUT / "tcu.pretty").mkdir(exist_ok=True)
    src = pathlib.Path(os.environ.get("KICAD9_FOOTPRINT_DIR", "/usr/share/kicad/footprints"))
    for fp in {p.fp for p in D.PARTS if p.fp}:
        a, b = fp.split(":")
        shutil.copy(src / f"{a}.pretty" / f"{b}.kicad_mod", OUT / "tcu.pretty" / f"{b}.kicad_mod")
    print(sum(len(sh.items) for sh in sheets.values()), "items on", len(sheets), "sheets;", len(libs), "symbols")
    write_project()


def full_names():
    """Net name in the netlist for every design net: local labels carry the sheet name."""
    used = {}
    for p in D.PARTS:
        for n in p.nets.values():
            if n:
                used.setdefault(n, set()).add(p.sheet)
    return {n: n if len(s) > 1 or n in POWER else f"/{D.SHEETS[next(iter(s))][0]}/{n}" for n, s in used.items()}


def write_project():
    names = full_names()
    base = {"clearance": 0.15, "microvia_diameter": 0.3, "microvia_drill": 0.1, "diff_pair_width": 0.2, "diff_pair_gap": 0.2, "diff_pair_via_gap": 0.25,
            "wire_width": 6, "bus_width": 12, "line_style": 0, "pcb_color": "rgba(0, 0, 0, 0.000)", "schematic_color": "rgba(0, 0, 0, 0.000)"}
    classes = [{"name": "Default", "track_width": 0.2, "via_diameter": 0.6, "via_drill": 0.3, **base, "priority": 2147483647}]
    patterns = []
    for i, (c, (w, v, d, ns)) in enumerate(D.CLASSES.items()):
        classes.append({"name": c, "track_width": w, "via_diameter": v, "via_drill": d, **base, "priority": i})
        patterns += [{"netclass": c, "pattern": names[n]} for n in ns]
    cfg = {"meta": {"filename": f"{NAME}.kicad_pro", "version": 3},
           "board": {"design_settings": {"defaults": {}, "rules": {
               "min_clearance": 0.15, "min_track_width": 0.15, "min_via_diameter": 0.5, "min_through_hole_diameter": 0.2, "min_via_annular_width": 0.1,
               "min_copper_edge_clearance": 0.3, "min_hole_to_hole": 0.25, "min_hole_clearance": 0.2, "min_resolved_spokes": 1, "min_text_height": 0.7, "min_text_thickness": 0.1},
               "track_widths": [0.0, 0.2, 0.35, 0.6], "via_dimensions": [{"diameter": 0.0, "drill": 0.0}, {"diameter": 0.6, "drill": 0.3}]}},
           "net_settings": {"classes": classes, "meta": {"version": 4}, "netclass_assignments": None, "netclass_patterns": patterns},
           "schematic": {"legacy_lib_dir": "", "legacy_lib_list": []}, "sheets": [], "text_variables": {}}
    (OUT / f"{NAME}.kicad_pro").write_text(json.dumps(cfg, indent=2) + "\n")


if __name__ == "__main__":
    main()

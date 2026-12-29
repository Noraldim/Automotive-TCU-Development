#!/usr/bin/env python3
"""Builds the 4-layer board from design.py with the KiCad Python API (system python3).

  gen_pcb.py place            board with parts, outline and pours, plus tcu.dsn for the router
  gen_pcb.py route FILE.ses   imports the routed session, adds stitching vias, fills the pours
"""
import math
import pathlib
import re
import subprocess
import sys
import tempfile
import uuid

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[2]))
import pcbnew as K                                      # noqa: E402
from tools.kicad import design as D                     # noqa: E402
from tools.kicad.gen_sch import full_names, write_project    # noqa: E402
from tools.kicad.sexpr import every, find, parse        # noqa: E402

OUT = pathlib.Path(__file__).resolve().parents[2] / "03_Electronic_Design/KiCad"
NS = uuid.UUID("6f2f3e0a-1111-4c55-9b0e-7c0f00000001")
W, H = D.BOARD
OX, OY = 100.0, 60.0                                    # board origin on the sheet
F, B, G1, P2 = K.F_Cu, K.B_Cu, K.In1_Cu, K.In2_Cu


def uid(*k):
    return str(uuid.uuid5(NS, "/".join(k)))


def pt(x, y):
    return K.VECTOR2I(K.FromMM(OX + x), K.FromMM(OY + y))


def shape(b, layer, kind, a, c, width):
    s = K.PCB_SHAPE(b, kind)
    s.SetLayer(layer)
    s.SetWidth(K.FromMM(width))
    s.SetStart(pt(*a))
    s.SetEnd(pt(*c))
    b.Add(s)
    return s


def outline(b, r=3.0):
    for a, c in [((r, 0), (W - r, 0)), ((W, r), (W, H - r)), ((W - r, H), (r, H)), ((0, H - r), (0, r))]:
        shape(b, K.Edge_Cuts, K.SHAPE_T_SEGMENT, a, c, 0.1)
    q = r * (1 - 2 ** -0.5)
    for a, m, c in [((0, r), (q, q), (r, 0)), ((W - r, 0), (W - q, q), (W, r)), ((W, H - r), (W - q, H - q), (W - r, H)), ((r, H), (q, H - q), (0, H - r))]:
        s = K.PCB_SHAPE(b, K.SHAPE_T_ARC)
        s.SetLayer(K.Edge_Cuts)
        s.SetWidth(K.FromMM(0.1))
        s.SetArcGeometry(pt(*a), pt(*m), pt(*c))
        b.Add(s)


def pour(b, net, layer, pts, prio, clearance=0.2, solid=False):
    z = K.ZONE(b)
    z.SetLayer(layer)
    z.SetNet(b.FindNet(net))
    z.SetZoneName(f"{net}_{b.GetLayerName(layer)}")
    z.SetAssignedPriority(prio)
    z.SetLocalClearance(K.FromMM(clearance))
    z.SetMinThickness(K.FromMM(0.2))
    z.SetThermalReliefGap(K.FromMM(0.25))
    z.SetThermalReliefSpokeWidth(K.FromMM(0.4))
    z.SetPadConnection(K.ZONE_CONNECTION_FULL if solid else K.ZONE_CONNECTION_THERMAL)
    z.SetIslandRemovalMode(K.ISLAND_REMOVAL_MODE_ALWAYS)
    o = z.Outline()
    o.NewOutline()
    for x, y in pts:
        o.Append(pt(x, y))
    o.Outline(0).SetClosed(True)
    b.Add(z)
    return z


def text(b, t, x, y, size=1.0, layer=K.F_SilkS, ang=0, thick=None):
    s = K.PCB_TEXT(b)
    s.SetText(t)
    s.SetPosition(pt(x, y))
    s.SetLayer(layer)
    s.SetTextSize(K.VECTOR2I(K.FromMM(size), K.FromMM(size)))
    s.SetTextThickness(K.FromMM(thick or size * 0.15))
    s.SetTextAngleDegrees(ang)
    s.SetMirrored(layer == K.B_SilkS)
    b.Add(s)


def rect(x0, y0, x1, y1):
    return [(x0, y0), (x1, y0), (x1, y1), (x0, y1)]


def full(m=0.5):
    return rect(m, m, W - m, H - m)


def read_netlist():
    """(reference, pin) -> net name, exported from the schematic."""
    with tempfile.TemporaryDirectory() as t:
        subprocess.run(["kicad-cli", "sch", "export", "netlist", str(OUT / "tcu.kicad_sch"), "-o", f"{t}/n"], check=True, capture_output=True)
        nl = parse(pathlib.Path(f"{t}/n").read_text())
    return {(str(find(k, "ref")[1]), str(find(k, "pin")[1])): str(find(n, "name")[1]) for n in every(find(nl, "nets"), "net") for k in every(n, "node")}


def place_references(b):
    """Puts every reference next to its part where it covers no pad, text or part outline."""
    mm = K.FromMM
    pads = [p.GetBoundingBox() for f in b.GetFootprints() for p in f.Pads()]
    taken = []
    for d in b.GetDrawings():
        if d.GetLayer() == K.F_SilkS:
            taken.append(d.GetBoundingBox())
    body = []
    for f in b.GetFootprints():
        body += [g.GetBoundingBox() for g in f.GraphicalItems() if g.GetLayer() == K.F_SilkS]
    edge = K.BOX2I(pt(0.6, 0.6), K.VECTOR2I(mm(W - 1.2), mm(H - 1.2)))
    bad = []
    for f in sorted(b.GetFootprints(), key=lambda f: len(list(f.Pads()))):
        r = f.Reference()
        if f.GetReference().startswith("H"):
            r.SetVisible(False)
            continue
        f.BuildCourtyardCaches()
        c = f.GetCourtyard(K.F_CrtYd).BBox()
        r.SetKeepUpright(True)
        best = None
        for ang in (0, 90):
            r.SetTextAngleDegrees(ang)
            r.SetPosition(pt(0, 0))
            q = r.GetBoundingBox()
            hw, hh = q.GetWidth() // 2, q.GetHeight() // 2
            cx, cy = c.Centre().x, c.Centre().y
            cand = []
            for extra in (0.0, 0.4, 0.8, 1.3, 1.9):
                e = mm(extra) - mm(0.15)
                for t in (0, .3, -.3, .6, -.6, .9, -.9):
                    dx, dy = int(c.GetWidth() / 2 * t), int(c.GetHeight() / 2 * t)
                    cand += [(cx + dx, c.GetTop() - hh - e), (cx + dx, c.GetBottom() + hh + e), (c.GetLeft() - hw - e, cy + dy), (c.GetRight() + hw + e, cy + dy)]
            cand.append((cx, cy))
            for i, (x, y) in enumerate(cand):
                r.SetPosition(K.VECTOR2I(int(x), int(y)))
                q = r.GetBoundingBox()
                if not edge.Contains(q):
                    continue
                grown = K.BOX2I(q.GetPosition(), q.GetSize())
                grown.Inflate(mm(0.08))
                hit = sum(3 for o in pads + taken if grown.Intersects(o)) + sum(1 for o in body if grown.Intersects(o))
                score = hit * 100 + i + ang / 90 * 8
                if best is None or score < best[0]:
                    best = (score, x, y, ang)
        r.SetTextAngleDegrees(best[3])
        r.SetPosition(K.VECTOR2I(int(best[1]), int(best[2])))
        taken.append(r.GetBoundingBox())
        if best[0] >= 100:
            bad.append(f.GetReference())
    print("references without a free place:", bad)


def track(b, a, c, layer, width, net):
    t = K.PCB_TRACK(b)
    t.SetStart(a)
    t.SetEnd(c)
    t.SetLayer(layer)
    t.SetWidth(K.FromMM(width))
    t.SetNet(net)
    b.Add(t)


def via(b, c, net, d=0.6, h=0.3):
    v = K.PCB_VIA(b)
    v.SetPosition(c)
    v.SetWidth(K.FromMM(d))
    v.SetDrill(K.FromMM(h))
    v.SetNet(net)
    b.Add(v)


def fan_out(b):
    """Connects every SMD pad of GND and +3V3 to its plane with a short track and a via."""
    mm = K.FromMM
    pads = [(p, p.GetEffectiveShape(F), p.GetNetname()) for f in b.GetFootprints() for p in f.Pads()]
    vias, tracks, failed = [], [], []
    gap = mm(0.17)
    order = sorted((q for q in pads if q[2] in ("GND", "+3V3") and q[0].GetAttribute() == K.PAD_ATTRIB_SMD and q[0].GetNumber()),
                   key=lambda q: min(q[0].GetBoundingBox().GetWidth(), q[0].GetBoundingBox().GetHeight()))
    for p, _, net in order:
        if p.GetParentFootprint().GetReference() == "U1" and p.GetNumber() == "9":
            continue                                    # exposed pad has its own thermal vias
        c, box = p.GetPosition(), p.GetBoundingBox()
        w = min(0.4, K.ToMM(min(box.GetWidth(), box.GetHeight())))
        w = 0.2 if w < 0.36 else w
        near = [q for q in pads if (q[0].GetPosition() - c).EuclideanNorm() < mm(12)]
        vn = [q for q in vias if (q[0] - c).EuclideanNorm() < mm(5)]
        tn = [q for q in tracks if q[0].Distance(c) < mm(5)]
        fc = p.GetParentFootprint().GetPosition()
        best = None
        for deg in range(0, 360, 15):
            ux, uy = math.cos(math.radians(deg)), math.sin(math.radians(deg))
            for r in [x * 0.1 for x in range(5, 34)]:
                v = K.VECTOR2I(int(c.x + ux * mm(r)), int(c.y + uy * mm(r)))
                if box.Contains(v):
                    continue
                if not (mm(OX + .8) < v.x < mm(OX + W - .8) and mm(OY + .8) < v.y < mm(OY + H - .8)):
                    continue
                seg = K.SEG(c, v)
                ok = all((v - q).EuclideanNorm() > (mm(0.6) + gap if n != net else mm(0.55)) for q, n in vn)
                ok = ok and all(n == net or (sg.Distance(v) > mm(0.3) + gap + ww // 2 and sg.Distance(seg) > gap + ww // 2 + mm(w / 2)) for sg, ww, n in tn)
                ok = ok and all(n == net or seg.Distance(q) > mm(0.3 + w / 2) + gap for q, n in vn)
                if ok:
                    for q, sh, n in near:
                        if q is p or (q.GetPosition() - v).EuclideanNorm() > mm(9):
                            continue
                        if n == net and not sh.Collide(K.SEG(v, v), mm(0.3) + mm(0.02)):
                            continue
                        if sh.Collide(K.SEG(v, v), mm(0.3) + gap) or (n != net and sh.Collide(seg, mm(w / 2) + gap)):
                            ok = False
                            break
                if ok:
                    # prefer short, away from the part, and on a right angle
                    away = (v - fc).EuclideanNorm() < (c - fc).EuclideanNorm()
                    score = r + (0.5 if away else 0) + (0 if deg % 90 == 0 else 0.15 if deg % 45 == 0 else 0.4)
                    if best is None or score < best[0]:
                        best = (score, v)
        if not best:
            failed.append(f"{p.GetParentFootprint().GetReference()}.{p.GetNumber()}")
            continue
        v = best[1]
        n = p.GetNet()
        track(b, c, v, F, w, n)
        via(b, v, n)
        vias.append((v, net))
        tracks.append((K.SEG(c, v), mm(w), net))
    print("plane connections:", len(vias), "without via:", failed)


def place():
    f = OUT / "tcu.kicad_pcb"
    f.unlink(missing_ok=True)
    b = K.NewBoard(str(f))
    b.SetCopperLayerCount(4)
    ds = b.GetDesignSettings()
    ds.SetBoardThickness(K.FromMM(1.6))
    ds.m_TrackMinWidth = K.FromMM(0.15)
    ds.m_MinClearance = K.FromMM(0.15)
    ds.m_ViasMinSize = K.FromMM(0.5)
    ds.m_CopperEdgeClearance = K.FromMM(0.3)
    b.SetLayerName(G1, "GND.Cu")
    b.SetLayerName(P2, "PWR.Cu")
    b.SetLayerType(G1, K.LT_POWER)
    b.SetLayerType(P2, K.LT_POWER)
    tb = b.GetTitleBlock()
    tb.SetTitle("Automotive TCU")
    tb.SetRevision("A1")
    tb.SetDate("2026-12-29")
    b.SetTitleBlock(tb)

    names = full_names()
    netlist = read_netlist()
    nets = {}
    for n in sorted(set(netlist.values())):
        nets[n] = K.NETINFO_ITEM(b, n)
        b.Add(nets[n])
    for p in D.PARTS:
        if p.ref in D.NOT_ON_PCB:
            continue
        lib, name = p.fp.split(":")
        fp = K.FootprintLoad(str(OUT / "tcu.pretty"), name)
        assert fp, p.fp
        fp.SetFPID(K.LIB_ID("tcu", name))
        fp.SetReference(p.ref)
        fp.SetValue(p.value)
        x, y, rot, _ = p.pcb
        fp.SetPosition(pt(x, y))
        fp.SetOrientationDegrees(rot)
        fp.SetPath(K.KIID_PATH(f"/{uid('sheet', p.sheet)}/{uid('sym', p.ref)}"))
        fp.SetSheetname(f"/{D.SHEETS[p.sheet][0]}/")
        fp.SetSheetfile(f"{p.sheet}.kicad_sch")
        attr = fp.GetAttributes()
        if not p.mpn:
            attr |= K.FP_EXCLUDE_FROM_BOM
        fp.SetAttributes(attr)
        for k, v in (("MPN", p.mpn), ("Manufacturer", p.mfr)):
            if v:
                fp.SetField(k, v)
                fp.GetFieldByName(k).SetVisible(False)
        r = fp.Reference()
        r.SetTextSize(K.VECTOR2I(K.FromMM(0.7), K.FromMM(0.7)))
        r.SetTextThickness(K.FromMM(0.11))
        b.Add(fp)
        for pad in fp.Pads():
            n = netlist.get((p.ref, pad.GetNumber()))
            if n:
                pad.SetNet(nets[n])
    b.BuildConnectivity()
    outline(b)
    for net, layer, poly, prio, solid in D.POURS:
        pour(b, names[net], layer_id(layer), poly or full(), prio, solid=solid)
    for t in D.TEXTS:
        text(b, *t[:3], **t[3])
    place_references(b)
    K.SaveBoard(str(f), b)
    write_project()                                     # saving the board overwrites the project
    b = K.LoadBoard(str(f))                             # loads the net classes and rules
    fan_out(b)
    K.ZONE_FILLER(b).Fill(b.Zones())
    K.SaveBoard(str(f), b)
    write_project()
    for z in list(b.Zones()):                           # the router only needs the inner planes
        if z.GetLayer() in (F, B) and not z.GetIsRuleArea():
            b.Delete(z)
    ok = K.ExportSpecctraDSN(b, sys.argv[2] if len(sys.argv) > 2 else str(OUT / "tcu.dsn"))
    # GND and +3V3 are finished; without their pins the router sees them as obstacles only
    dsn = pathlib.Path(sys.argv[2] if len(sys.argv) > 2 else OUT / "tcu.dsn")
    dsn.write_text(re.sub(r'\(net (GND|"?\+3V3"?)\s*\(pins[^)]*\)\s*\)', r'(net \1)', dsn.read_text()))
    print("placed", len(b.GetFootprints()), "footprints,", b.GetNetCount(), "nets, DSN", ok)


def layer_id(n):
    return {"F": F, "GND": G1, "PWR": P2, "B": B}[n]


def route(ses):
    f = OUT / "tcu.kicad_pcb"
    b = K.LoadBoard(str(f))
    for t in list(b.GetTracks()):                       # the session contains every track again
        b.Delete(t)
    assert K.ImportSpecctraSES(b, ses), "session import failed"
    gnd = b.FindNet("GND")
    K.ZONE_FILLER(b).Fill(b.Zones())
    # stitching: a via wherever both outer pours are GND and nothing is close
    fills = [z for z in b.Zones() if z.GetNetname() == "GND" and z.GetLayer() in (F, B)]
    others = [i for i in list(b.GetTracks()) + [p for q in b.GetFootprints() for p in q.Pads()]]
    n = 0
    for iy in range(int(H / 4)):
        for ix in range(int(W / 4)):
            c = pt(2 + ix * 4, 2 + iy * 4)
            need = K.FromMM(0.55)
            if any(i.HitTest(c, need) for i in others):
                continue
            probe = [c + K.VECTOR2I(K.FromMM(dx), K.FromMM(dy)) for dx in (-.4, 0, .4) for dy in (-.4, 0, .4)]
            if not all(any(z.GetLayer() == la and z.HitTestFilledArea(la, q) for z in fills) for la in (F, B) for q in probe):
                continue
            via(b, c, gnd)
            n += 1
    # remove stubs the router left behind
    removed = 0
    while True:
        b.BuildConnectivity()
        con = b.GetConnectivity()
        loose = [t for t in b.GetTracks() if t.Type() == K.PCB_TRACE_T and con.TestTrackEndpointDangling(t, False)]
        if not loose or removed > 50:
            break
        for t in loose:
            b.Delete(t)
            removed += 1
    print("router stubs removed:", removed)
    K.ZONE_FILLER(b).Fill(b.Zones())
    K.SaveBoard(str(f), b)
    write_project()
    print("tracks", len(b.GetTracks()), "stitching vias", n, "unrouted", b.GetConnectivity().GetUnconnectedCount(True))


if __name__ == "__main__":
    place() if sys.argv[1] == "place" else route(sys.argv[2])

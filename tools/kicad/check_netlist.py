#!/usr/bin/env python3
"""Compares the netlist exported by KiCad with design.py, pin by pin."""
import pathlib
import sys

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[2]))
from tools.kicad import design as D                     # noqa: E402
from tools.kicad.sexpr import every, find, parse        # noqa: E402

nl = parse(pathlib.Path(sys.argv[1]).read_text())
got = {}
for n in every(find(nl, "nets"), "net"):
    c = {(str(find(k, "ref")[1]), str(find(k, "pin")[1])) for k in every(n, "node")}
    got[str(find(n, "name")[1]).rsplit("/", 1)[-1]] = c
want = {n: set(c) for n, c in D.nets().items()}
bad = [(n, sorted(want[n] ^ got.get(n, set()))) for n in want if want[n] != got.get(n)]
extra = [n for n in got if n not in want and not n.startswith("unconnected-")]
for b in bad:
    print("MISMATCH", *b)
print(f"{len(want)} nets, {sum(map(len, want.values()))} pins compared, {len(bad)} mismatches, unexpected nets: {extra}")
sys.exit(bool(bad or extra))

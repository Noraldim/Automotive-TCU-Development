"""Loads symbols from the KiCad libraries and flattens 'extends'."""
import copy
import functools
import os
import pathlib

from .sexpr import Q, every, find, parse

DIR = pathlib.Path(os.environ.get("KICAD9_SYMBOL_DIR", "/usr/share/kicad/symbols"))


@functools.lru_cache(None)
def library(name):
    return {s[1]: s for s in every(parse((DIR / f"{name}.kicad_sym").read_text()), "symbol")}


@functools.lru_cache(None)
def symbol(lib_id):
    lib, name = lib_id.split(":")
    s = library(lib)[name]
    ext = find(s, "extends")
    if ext:
        base = copy.deepcopy(symbol(f"{lib}:{ext[1]}"))
        props = {p[1]: p for p in every(s, "property")}
        for i, e in enumerate(base):
            if isinstance(e, list) and e[0] == "property" and e[1] in props:
                base[i] = copy.deepcopy(props[e[1]])
            if isinstance(e, list) and e[0] == "symbol":
                e[1] = Q(name + e[1][len(ext[1]):] if e[1].startswith(ext[1]) else e[1])
        s = base
    s = copy.deepcopy(s)
    s[1] = Q(lib_id)
    return s


def pins(lib_id):
    """[(number, name, type, x, y, angle, length, hidden)]"""
    out = []
    for u in every(symbol(lib_id), "symbol"):
        if u[1].rsplit("_", 1)[1] not in ("0", "1"):
            continue
        for p in every(u, "pin"):
            at = find(p, "at")
            hid = "hide" in p or (find(p, "hide") or [0, "no"])[1] == "yes"
            out.append((str(find(p, "number")[1]), str(find(p, "name")[1]), p[1], float(at[1]), float(at[2]), int(float(at[3])), float(find(p, "length")[1]), hid))
    return out

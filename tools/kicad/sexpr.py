"""Small S-expression reader/writer for KiCad files."""
import re

TOKEN = re.compile(r'\s*(?:(\()|(\))|"((?:\\.|[^"\\])*)"|([^\s()"]+))')


class Q(str):
    """A string that is written with quotes."""


def parse(text):
    stack, pos = [[]], 0
    text = text.strip()
    while pos < len(text):
        m = TOKEN.match(text, pos)
        pos = m.end()
        if m[1]:
            stack.append([])
        elif m[2]:
            done = stack.pop()
            stack[-1].append(done)
        elif m[3] is not None:
            stack[-1].append(Q(re.sub(r"\\(.)", lambda e: {"n": "\n"}.get(e[1], e[1]), m[3])))
        else:
            stack[-1].append(m[4])
    return stack[0][0]


def dump(x, ind=0):
    if isinstance(x, Q):
        return '"' + x.replace("\\", "\\\\").replace('"', '\\"').replace("\n", "\\n") + '"'
    if isinstance(x, float):
        return f"{x:.4f}".rstrip("0").rstrip(".")
    if not isinstance(x, list):
        return str(x)
    if any(isinstance(i, list) for i in x) and x[0] not in ("at", "size", "font", "pts", "stroke", "fill"):
        t = "\t" * (ind + 1)
        head = [dump(i) for i in x if not isinstance(i, list)]
        return "(" + " ".join(head) + "".join("\n" + t + dump(i, ind + 1) for i in x if isinstance(i, list)) + "\n" + "\t" * ind + ")"
    return "(" + " ".join(dump(i, ind) for i in x) + ")"


def find(x, key):
    return next((i for i in x if isinstance(i, list) and i and i[0] == key), None)


def every(x, key):
    return [i for i in x if isinstance(i, list) and i and i[0] == key]

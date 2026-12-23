"""Reads placement data from the KiCad board so the case is built from the real coordinates.

Board-local frame used everywhere in the case code: origin at the board's top-left corner as seen
from the component side, x to the right, y DOWN (same as KiCad). The CAD code flips y itself.
"""
import math
import re
from pathlib import Path

PCB_FILE = Path(__file__).resolve().parents[1] / "pcb" / "kicad" / "SixEyes_v1.3.kicad_pcb"
ORIGIN = (124.0, 100.0)  # board top-left in KiCad sheet coordinates (board is 52 x 60 mm)

_TOK = re.compile(r'\(|\)|"(?:\\.|[^"\\])*"|[^\s()]+')


def _parse(text):
    stack, cur = [], []
    for t in _TOK.findall(text):
        if t == "(":
            stack.append(cur)
            cur = []
        elif t == ")":
            done = cur
            cur = stack.pop()
            cur.append(done)
        else:
            cur.append(t[1:-1] if t.startswith('"') else t)
    return cur[0]


def _find(node, key):
    return [c for c in node if isinstance(c, list) and c and c[0] == key]


def load():
    root = _parse(PCB_FILE.read_text(encoding="utf8"))
    fps = []
    for fp in _find(root, "footprint"):
        layer = _find(fp, "layer")[0][1]
        at = _find(fp, "at")[0]
        fx, fy = float(at[1]), float(at[2])
        ang = float(at[3]) if len(at) > 3 else 0.0
        ref = "?"
        for p in _find(fp, "property"):
            if p[1] == "Reference":
                ref = p[2]
        c, s = math.cos(math.radians(ang)), math.sin(math.radians(ang))
        pads = []
        for pad in _find(fp, "pad"):
            kind = pad[2]
            pat = _find(pad, "at")[0]
            px, py = float(pat[1]), float(pat[2])
            size = _find(pad, "size")[0]
            drill = _find(pad, "drill")
            # KiCad: positive angles turn counter-clockwise on screen, y points down.
            wx = fx + px * c + py * s
            wy = fy - px * s + py * c
            pad_ang = float(pat[3]) if len(pat) > 3 else 0.0
            dd = drill[0] if drill else None
            if dd and len(dd) > 1 and dd[1] == "oval":
                dw, dh = float(dd[2]), float(dd[3])
            elif dd and len(dd) > 1:
                dw = dh = float(dd[1])
            else:
                dw = dh = 0.0
            pads.append(dict(kind=kind, x=wx - ORIGIN[0], y=wy - ORIGIN[1], ang=pad_ang,
                             w=float(size[1]), h=float(size[2]), drill=max(dw, dh), drill_w=dw, drill_h=dh))
        fps.append(dict(ref=ref, layer=layer, x=fx - ORIGIN[0], y=fy - ORIGIN[1], pads=pads))
    return fps


def through_hole_pads(fps):
    out = []
    for f in fps:
        if f["layer"] != "F.Cu":
            continue
        for p in f["pads"]:
            if p["kind"] == "thru_hole":
                out.append((f["ref"], p))
    return out


def footprint_bbox(fp, margin=0.0):
    xs, ys = [], []
    for p in fp["pads"]:
        xs += [p["x"] - p["w"] / 2, p["x"] + p["w"] / 2]
        ys += [p["y"] - p["h"] / 2, p["y"] + p["h"] / 2]
    return (min(xs) - margin, min(ys) - margin, max(xs) + margin, max(ys) + margin)


if __name__ == "__main__":
    fps = load()
    print(len(fps), "footprints")
    for f in fps:
        if f["layer"] == "F.Cu" and f["pads"]:
            b = footprint_bbox(f)
            print(f"{f['ref']:9s} x {b[0]:6.1f}..{b[2]:6.1f}  y {b[1]:6.1f}..{b[3]:6.1f}")

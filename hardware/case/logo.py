"""Turns the traced Studio Sanka logo (brand/sanka-logo.svg, made by potrace from the website's PNG)
into CadQuery faces, one per glyph, in millimetres and centred on the origin."""
import re
from pathlib import Path

import cadquery as cq

SVG = Path(__file__).resolve().parent / "brand" / "sanka-logo.svg"
V = cq.Vector


def _subpaths(d):
    """Yield lists of segments ('l', p0, p1) / ('c', p0, p1, p2, p3) in potrace units (y up)."""
    toks = re.findall(r"[MmLlCcZz]|-?\d+(?:\.\d+)?", d)
    i, cur, start, segs = 0, None, None, []
    cmd = None
    while i < len(toks):
        t = toks[i]
        if t.isalpha():
            cmd = t
            i += 1
            if cmd in "Zz":
                if segs and cur != start:
                    segs.append(("l", cur, start))
                if segs:
                    yield segs
                segs = []
                cur = start
            continue
        if cmd in "Mm":
            x, y = float(toks[i]), float(toks[i + 1]); i += 2
            cur = (x, y) if cmd == "M" or cur is None else (cur[0] + x, cur[1] + y)
            start = cur
            cmd = "L" if cmd == "M" else "l"          # further pairs are line-tos
        elif cmd in "Ll":
            x, y = float(toks[i]), float(toks[i + 1]); i += 2
            nxt = (x, y) if cmd == "L" else (cur[0] + x, cur[1] + y)
            segs.append(("l", cur, nxt)); cur = nxt
        elif cmd in "Cc":
            v = [float(k) for k in toks[i:i + 6]]; i += 6
            if cmd == "c":
                p1, p2, p3 = (cur[0] + v[0], cur[1] + v[1]), (cur[0] + v[2], cur[1] + v[3]), (cur[0] + v[4], cur[1] + v[5])
            else:
                p1, p2, p3 = (v[0], v[1]), (v[2], v[3]), (v[4], v[5])
            segs.append(("c", cur, p1, p2, p3)); cur = p3
    if segs:
        yield segs


def _poly(segs, n=10):
    pts = []
    for s in segs:
        if s[0] == "l":
            pts.append(s[1])
        else:
            p0, p1, p2, p3 = s[1:]
            for k in range(n):
                t = k / n
                a, b, c, d = (1 - t) ** 3, 3 * t * (1 - t) ** 2, 3 * t * t * (1 - t), t ** 3
                pts.append((a * p0[0] + b * p1[0] + c * p2[0] + d * p3[0], a * p0[1] + b * p1[1] + c * p2[1] + d * p3[1]))
    return pts


def _area(p):
    return 0.5 * sum(p[i][0] * p[(i + 1) % len(p)][1] - p[(i + 1) % len(p)][0] * p[i][1] for i in range(len(p)))


def _inside(pt, poly):
    x, y, c = pt[0], pt[1], False
    for i in range(len(poly)):
        x1, y1 = poly[i]; x2, y2 = poly[(i + 1) % len(poly)]
        if (y1 > y) != (y2 > y) and x < (x2 - x1) * (y - y1) / (y2 - y1) + x1:
            c = not c
    return c


def _wire(segs, f):
    P = lambda p: V(p[0] * f[0] + f[2], p[1] * f[1] + f[3], 0)
    edges = []
    for s in segs:
        if s[0] == "l":
            if s[1] != s[2]:
                edges.append(cq.Edge.makeLine(P(s[1]), P(s[2])))
        else:
            edges.append(cq.Edge.makeBezier([P(q) for q in s[1:]]))
    return cq.Wire.assembleEdges(edges)


def glyph_faces(width_mm):
    paths = re.findall(r'<path d="([^"]+)"', SVG.read_text(), re.S)
    allsub = [list(_subpaths(p)) for p in paths]
    xs = [pt[0] for subs in allsub for sp in subs for pt in _poly(sp)]
    ys = [pt[1] for subs in allsub for sp in subs for pt in _poly(sp)]
    k = width_mm / (max(xs) - min(xs))
    # potrace units are 0.1 px, so one factor covers x and y; centre on the origin
    f = (k, k, -k * (min(xs) + max(xs)) / 2, -k * (min(ys) + max(ys)) / 2)
    faces = []
    for subs in allsub:
        polys = [_poly(sp) for sp in subs]
        areas = [_area(p) for p in polys]
        outer_i = max(range(len(subs)), key=lambda i: abs(areas[i]))
        outer_sign = areas[outer_i] > 0
        holes = [i for i in range(len(subs)) if i != outer_i and (areas[i] > 0) != outer_sign]
        faces.append(cq.Face.makeFromWires(_wire(subs[outer_i], f), [_wire(subs[i], f) for i in holes]))
    return faces, (max(ys) - min(ys)) * k


if __name__ == "__main__":
    fs, h = glyph_faces(32.0)
    print(len(fs), "glyphs, height", round(h, 2), "mm")
    for f in fs:
        bb = f.BoundingBox(); print(f"  area {f.Area():7.2f}  x {bb.xmin:6.2f}..{bb.xmax:6.2f}  y {bb.ymin:5.2f}..{bb.ymax:5.2f}  holes {len(f.innerWires())}")

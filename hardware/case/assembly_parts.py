"""Places the 3D models referenced by the KiCad board into the case coordinate frame
(z = 0 PCB back face, PCB front face z = 1.6, x right, y up seen from the component side)."""
import itertools
import math
from pathlib import Path

import cadquery as cq
import numpy as np

import pcb_data as P

KICAD_DIR = P.PCB_FILE.parent
ORIGIN = P.ORIGIN
SHEET_BOTTOM = ORIGIN[1] + 60.0


def resolve(path):
    """Return an existing STEP file for a KiCad model path, or None."""
    p = path.replace("${KIPRJMOD}", str(KICAD_DIR))
    if "${" in p:
        return None
    f = (KICAD_DIR / p).resolve() if not Path(p).is_absolute() else Path(p)
    for cand in (f, f.with_suffix(".step"), f.with_suffix(".stp")):
        if cand.exists() and cand.suffix.lower() in (".step", ".stp"):
            return cand
    # file names with non-ASCII characters (the "x" in D5.0xH7.0) come through the parser mangled
    stem = f.stem.replace("\ufffd", "*")
    hits = list(f.parent.glob(stem.replace("\ufffd", "?") + ".step")) if f.parent.exists() else []
    if not hits:
        pat = "".join("?" if ord(c) > 126 or c == "\ufffd" else c for c in f.stem) + ".step"
        hits = list(f.parent.glob(pat))
    return hits[0] if hits else None


def models():
    root = P._parse(P.PCB_FILE.read_text(encoding="utf8"))
    out = []
    for fp in P._find(root, "footprint"):
        ref = [p[2] for p in P._find(fp, "property") if p[1] == "Reference"][0]
        layer = P._find(fp, "layer")[0][1]
        at = P._find(fp, "at")[0]
        ang = float(at[3]) if len(at) > 3 else 0.0
        for m in P._find(fp, "model"):
            out.append(dict(ref=ref, layer=layer, x=float(at[1]), y=float(at[2]), ang=ang, path=m[1],
                            off=[float(v) for v in P._find(m, "offset")[0][1][1:]],
                            scale=[float(v) for v in P._find(m, "scale")[0][1][1:]],
                            rot=[float(v) for v in P._find(m, "rotate")[0][1][1:]]))
    return out


def rz(a):
    c, s = math.cos(math.radians(a)), math.sin(math.radians(a))
    return np.array([[c, -s, 0, 0], [s, c, 0, 0], [0, 0, 1, 0], [0, 0, 0, 1.0]])


def rx(a):
    c, s = math.cos(math.radians(a)), math.sin(math.radians(a))
    return np.array([[1, 0, 0, 0], [0, c, -s, 0], [0, s, c, 0], [0, 0, 0, 1.0]])


def ry(a):
    c, s = math.cos(math.radians(a)), math.sin(math.radians(a))
    return np.array([[c, 0, s, 0], [0, 1, 0, 0], [-s, 0, c, 0], [0, 0, 0, 1.0]])


def tr(x, y, z):
    m = np.eye(4); m[:3, 3] = (x, y, z); return m


def matrix(m, off_y_sign=1, rz_sign=1):
    """Model frame -> case frame for a front-side part."""
    S = np.diag(list(m["scale"]) + [1.0])
    R = rz(rz_sign * m["rot"][2]) @ ry(m["rot"][1]) @ rx(m["rot"][0])
    O = tr(m["off"][0], off_y_sign * m["off"][1], m["off"][2])
    F = tr(m["x"] - ORIGIN[0], SHEET_BOTTOM - m["y"], 1.6) @ rz(m["ang"])
    return F @ O @ R @ S


def place(shape, M, nonuniform=False):
    R = np.round(M, 9)
    if nonuniform:
        return shape.transformGeometry(cq.Matrix(R[:3, :4].tolist()))
    from OCP.gp import gp_Trsf
    t = gp_Trsf()
    t.SetValues(*[float(v) for v in R[:3, :4].flatten()])
    return cq.Shape.cast(shape.wrapped.Moved(cq.Location(t).wrapped))


def load(path):
    return cq.importers.importStep(str(path)).val()

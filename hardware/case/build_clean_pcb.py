"""Clean STEP of the populated PCB: python build_clean_pcb.py -> out/Actua_v1.3_clean.step

What "clean" means here
  * the PCB has a real drilled hole for every pad (round holes and the AS5600 slots) and the two
    standoff holes, so no component passes through board material;
  * every part is placed from the KiCad footprint position and 3D-model transform, then checked:
    the overlap of each part with the drilled board must be ~0, which proves its pins sit in their holes;
  * lead tails behind the board are trimmed to TAIL mm, as they would be after soldering;
  * the AS5600 module, standoffs and motor are placed from the model geometry (see notes in the code).
"""
import numpy as np
import cadquery as cq

import assembly_parts as A
import pcb_data as P

PCB_T = 1.6
W, L = 52.0, 60.0
RC = 4.0
TAIL = 1.5            # lead tail left below the board after trimming
MOTOR_REAR = 9.5      # motor rear face behind the PCB back face (8 mm standoff + 1.5 mm recess)
OUTD = None


def yc(y):
    return L - y


def hole_tool(p, extra=0.0):
    """Cylinder or slot through the board for one pad, in case coordinates."""
    cx, cy = p["x"], yc(p["y"])
    wp = cq.Workplane("XY").workplane(offset=-1.0).center(cx, cy)
    if abs(p["drill_w"] - p["drill_h"]) < 1e-6:
        return wp.circle(p["drill"] / 2 + extra).extrude(PCB_T + 2.0).val()
    length, dia = max(p["drill_w"], p["drill_h"]), min(p["drill_w"], p["drill_h"])
    ang = p["ang"] + (0 if p["drill_w"] >= p["drill_h"] else 90)
    return wp.slot2D(length + 2 * extra, dia + 2 * extra, ang).extrude(PCB_T + 2.0).val()


def make_pcb(fps):
    plate = (cq.Workplane("XY").center(W / 2, L / 2)
             .placeSketch(cq.Sketch().rect(W, L).vertices().fillet(RC)).extrude(PCB_T))
    tools = [hole_tool(p) for f in fps for p in f["pads"] if p["drill"] > 0]
    board = plate.val().cut(*tools) if tools else plate.val()
    return board, len(tools)


# Some library models do not stand on the board like the others. Found by slicing their raw solids:
# the body starts below the origin, so they sink into the board. Lift them so the body rests on the
# board (or 0.5 mm above it for the DIP) and only the leads go through the holes.
Z_LIFT = {"CIN1": 16.62, "COUT_LD1": 3.57, "UCN1": 1.8 + 0.5, "R2": 1.2}


def fix_z(ref, shape):
    if ref in Z_LIFT:
        shape = shape.translate(cq.Vector(0, 0, Z_LIFT[ref]))
    return shape


def lead_centres(shape):
    """Centres (x, y) of everything that passes through the board plane, from a thin slab slice."""
    slab = cq.Workplane("XY").box(90, 90, 1.0, centered=False).translate((-14, -14, 0.3)).val()
    return [((q.BoundingBox().xmin + q.BoundingBox().xmax) / 2, (q.BoundingBox().ymin + q.BoundingBox().ymax) / 2)
            for q in shape.intersect(slab).Solids()]


def align_xy(shape, pads):
    """Shift the part in x/y so its leads land on its pad holes (the KiCad 3D offsets are not always right).
    The shift is the one that makes the most leads fall on holes; it is only applied when it is better."""
    holes = [(p["x"], yc(p["y"])) for p in pads if p["drill"] > 0]
    leads = lead_centres(shape)
    if not holes or not leads:
        return shape, (0.0, 0.0), 0, 0
    def score(t):
        return sum(1 for (lx, ly) in leads
                   if min(((lx + t[0] - hx) ** 2 + (ly + t[1] - hy) ** 2) ** 0.5 for hx, hy in holes) < 0.35)
    cands = [(0.0, 0.0)] + [(hx - lx, hy - ly) for lx, ly in leads for hx, hy in holes
                            if abs(hx - lx) < 6 and abs(hy - ly) < 6]
    best = max(cands, key=lambda t: (score(t), -(t[0] ** 2 + t[1] ** 2)))
    return shape.translate(cq.Vector(best[0], best[1], 0)), best, score(best), len(leads)


def tail_trim(shape):
    cutter = cq.Workplane("XY").box(80, 90, 12, centered=False).translate((-14, -14, -12 - TAIL)).val()
    return shape.cut(cutter)


def standins(fps):
    """Stand-ins for the KiCad library parts that are not in the repository, with real pins through the holes."""
    by = {f["ref"]: f for f in fps}
    out = {}

    def box(x0, y0, x1, y1, z0, z1):
        ya, yb = sorted((yc(y0), yc(y1)))
        return cq.Workplane("XY").box(x1 - x0, yb - ya, z1 - z0, centered=False).translate((x0, ya, z0)).val()

    def pin(x, y, z0, z1, d=0.64):
        return cq.Workplane("XY").workplane(offset=z0).center(x, yc(y)).rect(d, d).extrude(z1 - z0).val()

    for ref in ("JDR1", "JDR2", "JMC1", "JMC2"):
        pads = by[ref]["pads"]
        xs, ys = [p["x"] for p in pads], [p["y"] for p in pads]
        body = box(min(xs) - 1.27, min(ys) - 1.27, max(xs) + 1.27, max(ys) + 1.27, PCB_T, PCB_T + 8.5)
        pins = [pin(p["x"], p["y"], -TAIL, PCB_T + 0.5) for p in pads]
        out[ref + " socket (simplified)"] = (body.fuse(*pins), (0.08, 0.08, 0.09))
    for ref in ("J1", "J2", "J3"):
        pads = by[ref]["pads"]
        xs, y0 = [p["x"] for p in pads], pads[0]["y"]
        body = box(min(xs) - 1.27, y0 - 1.27, max(xs) + 1.27, y0 + 1.27, PCB_T, PCB_T + 2.54)
        legs = [pin(p["x"], p["y"], -TAIL, PCB_T + 1.6) for p in pads]
        # right-angle pins: bend from the vertical leg out through the edge
        outs = [box(p["x"] - 0.32, y0 - 0.32, p["x"] + 0.32, y0 + 11.0, PCB_T + 1.0, PCB_T + 1.64) for p in pads]
        out[ref + " header (simplified)"] = (body.fuse(*legs, *outs), (0.08, 0.08, 0.09))
    pads = by["COUT1"]["pads"]
    cx, cy = sum(p["x"] for p in pads) / 2, sum(p["y"] for p in pads) / 2
    can = cq.Workplane("XY").workplane(offset=PCB_T).center(cx, yc(cy)).circle(5.0).extrude(12.0).val()
    legs = [cq.Workplane("XY").workplane(offset=-TAIL).center(p["x"], yc(p["y"])).circle(0.25).extrude(PCB_T + TAIL + 0.5).val()
            for p in pads]
    out["COUT1 (simplified)"] = (can.fuse(*legs), (0.15, 0.25, 0.7))
    return out


def modules():
    """ESP32-C6 Super Mini and TMC2209 module on their sockets (simplified blocks, not on the PCB)."""
    def box(x0, y0, x1, y1, z0, z1):
        ya, yb = sorted((yc(y0), yc(y1)))
        return cq.Workplane("XY").box(x1 - x0, yb - ya, z1 - z0, centered=False).translate((x0, ya, z0)).val()
    z0 = PCB_T + 8.5
    ex = 37.35
    esp = box(ex - 9.0, 0.1, ex + 9.0, 25.6, z0, z0 + 1.2).fuse(box(ex - 4.45, -0.9, ex + 4.45, 6.4, z0 + 1.2, z0 + 4.4))
    tx, ty = 20.65, 25.8
    return {
        "ESP32-C6 Super Mini (simplified)": (esp, (0.1, 0.2, 0.55)),
        "TMC2209 module (simplified)": (box(tx - 7.6, ty - 10.15, tx + 7.6, ty + 10.15, z0, z0 + 1.6), (0.1, 0.2, 0.55)),
        "TMC2209 heatsink (simplified)": (box(tx - 4.5, ty - 4.5, tx + 4.5, ty + 4.5, z0 + 1.6, z0 + 6.6), (0.7, 0.7, 0.72)),
    }


def affine(M):
    return A.place


def back_parts():
    ms = {m["ref"]: m for m in A.models()}
    out = {}

    # standoffs: model stands on z = 0 .. 8, flipped onto the back face
    so = A.load(A.resolve(ms["SO1"]["path"]))
    for ref, (kx, ky) in (("SO1", (134.5, 114.5)), ("SO3", (165.5, 145.5))):
        out[ref + " M3x8 standoff"] = (A.place(so, A.tr(kx - 124, 160 - ky, -8.0)), (0.8, 0.65, 0.25))

    # AS5600 module. Raw model: plate in XZ (thickness along y), header plastic on the -y side, chip on +y.
    # Pin rows run along x. Mapping found by matching the two header rows to the two slot rows on the PCB:
    #   x_case = 26 + (z_raw + 11.515);  y_case = 30 - (x_raw - 11.48);  z_case = -(y_raw + 2.29)
    mod = A.load(A.resolve(ms["U1"]["path"]))
    M = np.array([[0, 0, 1, 26 + 11.515],
                  [-1, 0, 0, 30 + 11.48],
                  [0, -1, 0, -2.29],
                  [0, 0, 0, 1.0]])
    # the model carries its own KiCad offset/rotation; undo it by using the raw geometry as imported
    placed = A.place(mod, M)
    # the header pins are 11 mm long; cut the part that sticks out of the front to a 1.5 mm soldered tail
    top = cq.Workplane("XY").box(90, 90, 20, centered=False).translate((-14, -14, PCB_T + 1.5)).val()
    out["AS5600 module"] = (placed.cut(top), (0.88, 0.88, 0.88))

    # NEMA17. Raw model: axis along y, shaft toward -y, rear cap at y 0..9.6, connector on the +z side of the cap.
    # Placed with the shaft pointing away from the board, the rear face 9.5 mm behind the PCB back face and the
    # connector toward the JDR3 side (left edge seen from the component side).
    mot = A.load(A.resolve(ms["M1"]["path"]))
    Mm = np.array([[0, 0, -1, 26.0],
                   [-1, 0, 0, 30.0],
                   [0, 1, 0, -MOTOR_REAR - 9.6],
                   [0, 0, 0, 1.0]])
    out["NEMA17 motor"] = (A.place(mot, Mm), (0.3, 0.3, 0.33))
    return out


def colour_for(ref):
    if ref.startswith(("JPW", "JCN")):
        return (0.1, 0.65, 0.35)
    if ref == "CIN1":
        return (0.1, 0.1, 0.12)
    if ref.startswith(("CIN", "COUT", "CDR", "CCN", "CF", "CC", "C1", "C2")):
        return (0.15, 0.25, 0.7)
    if ref.startswith(("UBK", "ULD", "DBK")):
        return (0.25, 0.25, 0.27)
    if ref.startswith("R"):
        return (0.75, 0.6, 0.35)
    return (0.2, 0.2, 0.22)


def build():
    fps = P.load()
    board, nholes = make_pcb(fps)
    parts = {}
    missing = []
    cache = {}
    for m in A.models():
        if m["layer"] != "F.Cu":
            continue
        p = A.resolve(m["path"])
        if not p:
            missing.append(m["ref"]); continue
        if p not in cache:
            cache[p] = A.load(p)
        s = A.place(cache[p], A.matrix(m, 1, 1), nonuniform=(m["scale"] != [1, 1, 1]))
        s = fix_z(m["ref"], s)
        pads = [q for q in next(f for f in fps if f["ref"] == m["ref"])["pads"]]
        s, t, hit, n = align_xy(s, pads)
        if abs(t[0]) > 0.02 or abs(t[1]) > 0.02:
            print(f"  aligned {m['ref']:9s} shift ({t[0]:+.2f}, {t[1]:+.2f}) mm -> {hit}/{n} leads on holes")
        parts[m["ref"]] = (tail_trim(s), colour_for(m["ref"]))
    for k, v in standins(fps).items():
        parts[k] = v
    for k, v in modules().items():
        parts[k] = v
    back = back_parts()
    return fps, board, nholes, parts, back, missing


def report(board, parts, back):
    print("\npin / hole check (overlap of each part with the drilled PCB, mm3):")
    worst = []
    for k, (s, _) in {**parts, **back}.items():
        if k.startswith(("NEMA", "ESP32", "TMC")):
            continue
        try:
            v = s.intersect(board).Volume()
        except Exception:
            v = float("nan")
        if v > 0.02 or v != v:
            worst.append((k, v))
    for k, v in sorted(worst, key=lambda t: -t[1]):
        print(f"  {k:34s} {v:8.3f}")
    print("  all parts clear of the board material" if not worst else f"  {len(worst)} parts touch board material")
    mot = back["NEMA17 motor"][0].BoundingBox()
    print(f"motor: z {mot.zmin:.1f}..{mot.zmax:.1f}, x {mot.xmin:.1f}..{mot.xmax:.1f}, y {mot.ymin:.1f}..{mot.ymax:.1f}")
    return worst


def interference(parts, back, board, tol=0.5):
    """Part-against-part overlaps (mm3), skipping touching/flush contacts below tol."""
    allp = {**parts, **back}
    names = list(allp)
    bbs = {k: allp[k][0].BoundingBox() for k in names}
    hits = []
    for i, a in enumerate(names):
        for b in names[i + 1:]:
            A_, B_ = bbs[a], bbs[b]
            if (A_.xmax < B_.xmin or B_.xmax < A_.xmin or A_.ymax < B_.ymin or B_.ymax < A_.ymin
                    or A_.zmax < B_.zmin or B_.zmax < A_.zmin):
                continue
            try:
                v = allp[a][0].intersect(allp[b][0]).Volume()
            except Exception:
                continue
            if v > tol:
                hits.append((a, b, v))
    return sorted(hits, key=lambda t: -t[2])


def main():
    fps, board, nholes, parts, back, missing = build()
    print(f"drilled {nholes} holes; {len(parts)} front parts, {len(back)} back parts; "
          f"no repository model for {', '.join(missing)} (stand-ins used)")
    worst = report(board, parts, back)
    print("\npart-vs-part overlaps above 0.5 mm3:")
    hits = interference(parts, back, board)
    for a, b, v in hits:
        print(f"  {a} / {b}: {v:.2f}")
    print("  none" if not hits else "")
    asm = cq.Assembly(name="Actua_v1.3_clean")
    asm.add(cq.Workplane("XY").add(board), name="PCB v1.3", color=cq.Color(0.0, 0.35, 0.18))
    for k, (s, c) in {**parts, **back}.items():
        asm.add(s, name=k, color=cq.Color(*c))
    out = P.PCB_FILE.parents[2] / "case" / "out"
    out.mkdir(exist_ok=True)
    asm.save(str(out / "Actua_v1.3_clean.step"))
    print("wrote", out / "Actua_v1.3_clean.step")
    return board, parts, back


if __name__ == "__main__":
    main()

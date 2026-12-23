"""Actua two-piece case: parametric CadQuery model, checks and exports.

    python build_case.py            # build, check, write out/*.stl and out/*.step

Frame (CAD) used here: z = 0 is the BACK face of the PCB (motor side), the PCB is 0..1.6,
the front (component) face is z = 1.6. x runs right and y runs UP when looking at the
component side, so a KiCad-local point (x, y_down) becomes (x, 60 - y_down).

Two parts
  frame : low ring behind the PCB (z -7..0). Printed with the PCB face on the bed.
  cover : one shell over the components. Printed roof-down on the bed.
Both are designed to print without supports (see check_overhangs).
"""
from pathlib import Path

import cadquery as cq
import math

import numpy as np

import logo
import pcb_data

OUT = Path(__file__).resolve().parent / "out"

# ---------------------------------------------------------------- parameters
W, L = 52.0, 60.0          # PCB outline
CX, CY = W / 2, L / 2
RC = 4.0                   # PCB corner radius (read off the render, check on the real board)
PCB_T = 1.6
WALL = 2.0                 # cover wall and roof thickness
GAP = 0.3                  # PCB edge to cover inner face
R_OUT = GAP + WALL         # PCB edge to cover outer face = 2.3
H = 30.0                   # roof height above the PCB front face. OVERESTIMATE, see README.
Z_TOP = PCB_T + H
FRAME_BACK = 7.0           # frame depth behind the PCB (motor face is 9.5 mm behind it)
FIT = 0.15                 # frame ring to cover skirt clearance
SEAT_GAP = 0.1             # vertical gap between cover bevel and frame seat
RING_W = 1.8               # frame ring width under the PCB
TOP_FILLET = 2.5
LOGO_W = 32.0              # width of the Studio Sanka logo on the roof, mm
PANEL_D = 0.8              # groove depth around the letters
MOAT = 1.0                 # groove width around the letters

ARM_W = 12.0               # snap arm width
ARM_YS = (14.0, 46.0)      # snap arm centres, KiCad-local y
ARM_TOP = 11.0             # slits run from the skirt end up to this z
BARB_W = 8.0
GROOVE_W = 13.0

# Clamp pads: small 45 degree gussets inside the walls whose flat face presses on the PCB front face, so the
# board is held between them and the frame ring and cannot slide up or down in the case. Spots are free of
# components and pads on the real parts (checked in build_clean_pcb.py), y is CAD y (up, component side view).
CLAMP_DEPTH = 1.4          # how far the pad reaches over the board edge
CLAMP_Z = PCB_T - 0.05     # contact face, 0.05 mm of preload
CLAMP_SPOTS = (("L", 10.0, 18.0), ("L", 42.0, 50.0), ("R", 21.0, 27.5))   # (side, y0, y1) in KiCad-local y_down


def yc(y_local):
    return L - y_local


def rr(r, z0, h, taper=0.0):
    """Rounded-rectangle prism whose outline is the PCB outline grown by r."""
    sk = cq.Sketch().rect(W + 2 * r, L + 2 * r).vertices().fillet(max(RC + r, 0.4))
    return (cq.Workplane("XY").workplane(offset=z0).center(CX, CY)
            .placeSketch(sk).extrude(h, taper=taper))


def wall_profile(side, y_center, width, pts):
    """Extrude an (r, z) polygon along a left/right wall. r is measured outward from the PCB edge."""
    if side == "R":
        poly = [(W + r, z) for r, z in pts]
    else:
        poly = [(-r, z) for r, z in pts]
    s = cq.Workplane("XZ").polyline(poly).close().extrude(width / 2, both=True)
    return s.translate((0, y_center, 0))


# ---------------------------------------------------------------- frame
def make_frame():
    lower_h = 1.4                       # straight part, z -7 .. -5.6
    body = rr(R_OUT, -FRAME_BACK, lower_h)
    seat_top = -4.0
    seat_start = -FRAME_BACK + lower_h  # -5.6
    seat_r0 = FIT                       # outline radius at the top of the 45 degree seat
    seat_r1 = seat_r0 + (seat_top - seat_start)  # radius at the bottom of the seat
    body = body.union(rr(seat_r1, seat_start, seat_top - seat_start, taper=45.0))
    body = body.union(rr(FIT, seat_top, -seat_top))                    # upper ring, z -4 .. 0
    body = body.cut(rr(-RING_W, -FRAME_BACK - 1, FRAME_BACK + 2))      # open the middle

    # catch grooves for the snap barbs, with a 45 degree lower face so they print unsupported
    groove = [(0.6, -4.15), (-0.55, -3.0), (-0.55, -1.9), (0.6, -1.9)]
    for side in ("L", "R"):
        for y in ARM_YS:
            body = body.cut(wall_profile(side, yc(y), GROOVE_W, groove))

    # pockets for through-hole lead tails that land on the ring
    pockets = []
    for ref, p in pcb_data.through_hole_pads(PADS_SRC):
        d_edge = min(p["x"], W - p["x"], p["y"], L - p["y"])
        r_pad = max(p["w"], p["h"]) / 2
        if d_edge - r_pad < RING_W + 0.4:
            pockets.append((ref, p["x"], yc(p["y"]), r_pad + 0.5))
    for ref, x, y, r in pockets:
        body = body.cut(cq.Workplane("XY").workplane(offset=-FRAME_BACK - 0.5).center(x, y).circle(r)
                        .extrude(FRAME_BACK + 1.0))   # through, so untrimmed lead tails (up to ~5.5 mm) clear
    return body, pockets


# ---------------------------------------------------------------- cover
def notch(side, u0, u1, z_top, fillet=2.0):
    """Rim-open cut-out in a wall, from the skirt end up to z_top, between u0 and u1 along the wall."""
    z0, dz = -7.0, z_top + 7.0
    depth = 8.0
    if side in ("T", "B"):
        y0 = L - 2.0 if side == "T" else -depth + 2.0
        b = cq.Workplane("XY").box(u1 - u0, depth, dz, centered=False).translate((u0, y0, z0))
        b = b.faces(">Z").edges("|Y").fillet(min(fillet, (u1 - u0) / 2 - 0.1))
    else:
        x0 = -depth + 2.0 if side == "L" else W - 2.0
        # u runs along y in CAD coordinates
        b = cq.Workplane("XY").box(depth, u1 - u0, dz, centered=False).translate((x0, u0, z0))
        b = b.faces(">Z").edges("|X").fillet(min(fillet, (u1 - u0) / 2 - 0.1))
    return b


NOTCHES = [  # (side, u0, u1, z_top) in CAD wall coordinates, used to find the edges to round
    ("T", 2.5, 22.5, PCB_T + 13.0), ("T", 30.35, 44.35, PCB_T + 21.0),
    ("B", 2.5, 22.5, PCB_T + 13.0), ("B", 21.0, 51.0, PCB_T + 9.0),
    ("L", L - 40.0, L - 20.0, PCB_T + 13.0),
]
EDGE_R = 0.8


def soften(cover):
    """Round the outer and inner edges around every connector opening, one opening at a time,
    with the largest radius the CAD kernel accepts."""
    m = 0.25
    for side, u0, u1, zt in NOTCHES:
        if side in ("T", "B"):
            y0, y1 = (L - 0.6, L + R_OUT + m) if side == "T" else (-R_OUT - m, 0.6)
            box = (u0 - m, y0, u1 + m, y1, -5.0, zt + m)
        else:
            box = (-R_OUT - m, u0 - m, 0.6, u1 + m, -5.0, zt + m)
        edges = [e for e in cover.edges().vals()
                 if (lambda bb: bb.xmin >= box[0] and bb.xmax <= box[2] and bb.ymin >= box[1] and bb.ymax <= box[3]
                     and bb.zmin >= box[4] and bb.zmax <= box[5])(e.BoundingBox())]
        for r in (EDGE_R, 0.7, 0.6, 0.5, 0.4, 0.3):
            try:
                out = cover.newObject(edges).fillet(r)
                if out.val().isValid():
                    cover = out
                    print(f"opening {side} {u0:.1f}-{u1:.1f}: {len(edges)} edges rounded, R{r}")
                    break
            except Exception:
                pass
        else:
            print(f"opening {side} {u0:.1f}-{u1:.1f}: left sharp")
    return cover


def make_cover():
    skirt_end_z = -5.5
    outer = rr(R_OUT, skirt_end_z, Z_TOP - skirt_end_z)
    outer = outer.faces(">Z").edges().fillet(TOP_FILLET)

    cavity = rr(GAP, -6.0, (Z_TOP - WALL) + 6.0)
    bevel = rr(R_OUT - 0.55, skirt_end_z, 1.45, taper=45.0)   # 45 degree skirt end, matches the frame seat
    cover = outer.cut(cavity).cut(bevel)
    # relief in the right wall: the TO-220 body of UBK1 overhangs the PCB edge by 0.5 mm
    cover = cover.cut(cq.Workplane("XY").box(0.9, 12.0, 16.0, centered=False)
                      .translate((W + GAP - 0.1, yc(49.5), PCB_T)))

    # --- clamp pads on the PCB front face
    for side, y0, y1 in CLAMP_SPOTS:
        d, h = CLAMP_DEPTH + GAP, CLAMP_DEPTH + GAP + 0.3
        prof = [(-GAP - 0.2, CLAMP_Z), (CLAMP_DEPTH, CLAMP_Z), (-GAP - 0.2, CLAMP_Z + CLAMP_DEPTH + GAP + 0.2)]
        if side == "R":
            prof = [(W - x, z) for x, z in prof]
        pad = (cq.Workplane("XZ").polyline(prof).close().extrude(-(y1 - y0)).translate((0, yc(y1), 0)))
        cover = cover.union(pad)

    # --- snap arms: two slits and a stress-relief hole each, plus the barb
    barb = [(0.6, -3.4), (0.3, -3.4), (-0.4, -2.7), (-0.4, -2.3), (0.3, -1.6), (0.6, -1.6)]
    for side in ("L", "R"):
        for y in ARM_YS:
            for s in (-1, 1):
                if side == "L" and ((y == ARM_YS[0] and s == -1) or (y == ARM_YS[1] and s == 1)):
                    continue  # this slit is the motor-lead opening itself
                ys = yc(y) + s * (ARM_W / 2 + 0.7)
                # slot with a round closed end: no horizontal hole, so nothing overhangs when printed
                x0 = -R_OUT - 0.5 if side == "L" else W + GAP - 0.5
                slit = (cq.Workplane("YZ").workplane(offset=x0).center(ys, (ARM_TOP + 0.7 - 8.0) / 2)
                        .slot2D(ARM_TOP + 0.7 + 8.0, 1.4, 90).extrude(WALL + 1.0))
                cover = cover.cut(slit)
            cover = cover.union(wall_profile(side, yc(y), BARB_W, barb))

    # --- connector openings (KiCad-local x / y, board top edge = "T")
    cover = cover.cut(notch("T", 2.5, 22.5, PCB_T + 13.0))             # JPW1 + JCN2: 24 V and CAN in
    cover = cover.cut(notch("T", 30.35, 44.35, PCB_T + 21.0))          # USB-C of the ESP32 module
    cover = cover.cut(notch("B", 2.5, 22.5, PCB_T + 13.0))             # JPW2 + JCN1: 24 V and CAN out
    cover = cover.cut(notch("B", 21.0, 51.0, PCB_T + 9.0))             # servo plugs on J1..J3 (right angle)
    cover = cover.cut(notch("L", yc(40.0), yc(20.0), PCB_T + 13.0))  # motor lead on JDR3, runs right up to the clip arms
    cover = soften(cover)

    # --- roof: TMC2209 window (countersunk so it prints unsupported) and vents over the buck regulator
    wx, wy = 20.65, yc(25.8)
    win_sk = cq.Sketch().rect(16, 24).vertices().fillet(3)   # long: the heatsink can sit anywhere along the module
    win = (cq.Workplane("XY").workplane(offset=Z_TOP - WALL - 0.01).center(wx, wy)
           .placeSketch(win_sk).extrude(WALL + 1.0, taper=-40.0))
    cover = cover.cut(win)
    for x in (39.5, 43.0, 46.5):
        v = (cq.Workplane("XY").workplane(offset=Z_TOP - WALL - 0.5).center(x, yc(42.0))
             .slot2D(12, 2.2, 90).extrude(WALL + 1.5))
        cover = cover.cut(v)

    # --- Studio Sanka logo: the letters stand flush with the roof, outlined by a thin groove so they read as raised.
    # (Letters proud of the roof would hang below the bed on a roof-down print, so the surround is lowered instead.)
    try:
        px, py = CX, yc(55.0)
        z0 = Z_TOP - PANEL_D
        faces, _h = logo.glyph_faces(LOGO_W)
        place = cq.Location(cq.Vector(px, py, z0 - 0.3))
        letters = [cq.Solid.extrudeLinear(f.moved(place), cq.Vector(0, 0, PANEL_D + 0.3)) for f in faces]
        base = cq.Workplane("XY").add(letters[0].fuse(*letters[1:]).clean())
        pieces = []
        for f in faces:
            ow = f.moved(cq.Location(cq.Vector(px, py, z0))).outerWire().offset2D(MOAT, "arc")[0]
            pieces.append(cq.Solid.extrudeLinear(cq.Face.makeFromWires(ow), cq.Vector(0, 0, PANEL_D + 1.0)))
        moat = cq.Workplane("XY").add(pieces[0].fuse(*pieces[1:]).clean()).cut(base)
        cover = cover.cut(moat)
    except Exception as e:  # pragma: no cover
        print("logo skipped:", e)
    return cover


# ---------------------------------------------------------------- reference solids and checks
def box(x0, y0, x1, y1, z0, z1):
    """KiCad-local rectangle (y down) to a CAD box."""
    ya, yb = sorted((yc(y0), yc(y1)))
    return cq.Workplane("XY").box(x1 - x0, yb - ya, z1 - z0, centered=False).translate((x0, ya, z0))


def component_boxes(fps):
    """Keep-out boxes in front of the PCB. Heights are deliberate OVERESTIMATES (no real assembly to measure)."""
    zf = PCB_T
    named = {
        "CIN1": (34.5, 25.0, 47.5, 38.5, 21.0),
        "COUT1": (13.8, 38.8, 24.8, 49.8, 16.0),
        "CDR1": (13.6, 7.1, 22.7, 16.1, 13.0),
        "UBK1+heatsink": (40.0, 37.5, 51.5, 49.0, 28.0),
        "ULD1": (44.0, 17.0, 51.0, 28.0, 18.0),
        "DBK1": (41.5, 50.0, 51.5, 55.0, 18.0),
        "TMC2209 module+heatsink": (12.0, 14.5, 29.3, 36.5, 22.0),
        "ESP32-C6 module": (27.0, 0.0, 47.7, 25.5, 14.0),
        "JPW1": (2.8, 0.2, 13.8, 14.8, 12.0),
        "JCN2": (14.3, 0.2, 21.8, 7.5, 11.5),
        "JPW2": (2.8, 45.2, 13.8, 59.8, 12.0),
        "JCN1": (14.3, 52.5, 21.8, 59.8, 11.5),
        "JDR3 XH + lead": (3.0, 24.0, 11.0, 36.0, 12.0),
        "J1..J3 right-angle pins": (21.5, 55.5, 50.5, 70.0, 8.0),
    }
    skip = {"CIN1", "COUT1", "CDR1", "UBK1", "ULD1", "DBK1", "JDR1", "JDR2", "JMC1", "JMC2",
            "JPW1", "JPW2", "JCN1", "JCN2", "JDR3", "J1", "J2", "J3"}
    out = {k: box(v[0], v[1], v[2], v[3], zf, zf + v[4]) for k, v in named.items()}
    for f in fps:
        if f["layer"] != "F.Cu" or not f["pads"] or f["ref"] in skip:
            continue
        b = pcb_data.footprint_bbox(f, margin=0.5)
        b = (max(b[0], 0.0), max(b[1], 0.0), min(b[2], W), min(b[3], L))  # parts do not overhang the board
        h = 8.0 if f["ref"] in ("LBK1", "CC1", "CC1", "C1", "C2", "CCN1", "CCN2") else 6.0
        out[f["ref"]] = box(b[0], b[1], b[2], b[3], zf, zf + h)
    return out


def overlap_volume(a, b):
    try:
        return a.intersect(b).val().Volume()
    except Exception:
        return 0.0


def check_overhangs(shape, name):
    """Print orientation = rotate 180 degrees about X (cover: roof down; frame: PCB face down)."""
    verts, tris = shape.val().tessellate(0.02, 0.2)
    v = np.array([(p.x, p.y, p.z) for p in verts])
    v[:, 1] *= -1
    v[:, 2] *= -1
    v[:, 2] -= v[:, 2].min()
    t = np.array(tris)
    a, b, c = v[t[:, 0]], v[t[:, 1]], v[t[:, 2]]
    n = np.cross(b - a, c - a)
    area = 0.5 * np.linalg.norm(n, axis=1)
    nz = np.divide(n[:, 2], 2 * area, out=np.zeros_like(area), where=area > 1e-12)
    zmax = np.maximum(np.maximum(a[:, 2], b[:, 2]), c[:, 2])
    on_bed = zmax < 0.03
    bad = (nz < -0.72) & ~on_bed & (area > 1e-9)
    flat = (nz < -0.99) & ~on_bed
    print(f"[{name}] triangles facing down steeper than 45 deg: {bad.sum()}  area {area[bad].sum():.2f} mm2"
          f"   (flat ceilings: {flat.sum()}, area {area[flat].sum():.2f} mm2)")
    if bad.any():
        cen = (a + b + c)[bad] / 3
        zs = np.round(cen[:, 2], 1)
        print(f"    of which in the first 0.8 mm (bed-edge fillet): {area[bad][cen[:, 2] < 0.8].sum():.1f} mm2")
        for z in [z for z in sorted(set(zs)) if z >= 0.8][:12]:
            m = zs == z
            print(f"    z_print={z:5.1f}  area {area[bad][m].sum():7.2f} mm2  x {cen[m,0].min():.1f}..{cen[m,0].max():.1f}"
                  f"  y {cen[m,1].min():.1f}..{cen[m,1].max():.1f}")
    return area[bad].sum()


def export_print(shape, name):
    s = shape.rotate((0, 0, 0), (1, 0, 0), 180)
    bb = s.val().BoundingBox()
    s = s.translate((-bb.xmin, -bb.ymin, -bb.zmin))
    cq.exporters.export(s, str(OUT / f"{name}_print.stl"), tolerance=0.02, angularTolerance=0.1)


if __name__ == "__main__":
    OUT.mkdir(exist_ok=True)
    PADS_SRC = pcb_data.load()
    frame, pockets = make_frame()
    cover = make_cover()
    print("pad pockets in the frame ring:", ", ".join(sorted({p[0] for p in pockets})) or "none")

    for nm, s in (("cover", cover), ("frame", frame)):
        v = s.val()
        print(f"{nm}: valid={v.isValid()} solids={len(v.Solids())} volume={v.Volume()/1000:.1f} cm3 "
              f"bbox={v.BoundingBox().xlen:.1f} x {v.BoundingBox().ylen:.1f} x {v.BoundingBox().zlen:.1f} mm")

    # --- fit checks
    pcb = cq.Workplane("XY").center(CX, CY).placeSketch(
        cq.Sketch().rect(W, L).vertices().fillet(RC)).extrude(PCB_T)
    motor = cq.Workplane("XY").workplane(offset=-9.5).center(CX, CY).rect(42.3, 42.3).extrude(-30)
    standoffs = None
    for x, y in ((134.5 - 124, 114.5 - 100), (165.5 - 124, 145.5 - 100)):
        so = cq.Workplane("XY").workplane(offset=-8.0).center(x, yc(y)).polygon(6, 4.7 / 0.866).extrude(8.0)
        standoffs = so if standoffs is None else standoffs.union(so)
    print("\nfit checks (mm3 of overlap, want 0):")
    for nm, a, b in (("cover vs PCB", cover, pcb), ("frame vs PCB", frame, pcb), ("cover vs frame", cover, frame),
                     ("frame vs motor", frame, motor), ("frame vs standoffs", frame, standoffs),
                     ("cover vs motor", cover, motor)):
        print(f"  {nm:20s} {overlap_volume(a, b):8.3f}")
    bad = 0
    for nm, bx in component_boxes(PADS_SRC).items():
        ov = overlap_volume(cover, bx)
        if ov > 0.01:
            bad += 1
            print(f"  COLLISION cover vs {nm}: {ov:.2f} mm3")
    print(f"  cover vs components: {bad} collisions (heights are overestimates)")

    # lead tails (1 mm, 2.5 mm long) behind the PCB against the frame
    tails = None
    for ref, p in pcb_data.through_hole_pads(PADS_SRC):
        t = cq.Workplane("XY").workplane(offset=-2.5).center(p["x"], yc(p["y"])).circle(0.55).extrude(2.5)
        tails = t if tails is None else tails.union(t)
    print(f"  frame vs lead tails  {overlap_volume(frame, tails):8.3f}")

    print("\nprint orientation checks:")
    check_overhangs(cover, "cover")
    check_overhangs(frame, "frame")

    export_print(cover, "cover")
    export_print(frame, "frame")
    asm = cq.Assembly()
    asm.add(frame, name="frame", color=cq.Color(0.15, 0.15, 0.17))
    asm.add(cover, name="cover", color=cq.Color(0.85, 0.85, 0.82))
    asm.add(pcb, name="pcb_reference", color=cq.Color(0.0, 0.35, 0.15))
    asm.save(str(OUT / "assembly.step"))
    cq.exporters.export(cover, str(OUT / "cover.step"))
    cq.exporters.export(frame, str(OUT / "frame.step"))
    print("\nwrote", ", ".join(sorted(p.name for p in OUT.iterdir())))

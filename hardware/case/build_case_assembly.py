"""Cover + frame around the clean populated PCB: python build_case_assembly.py -> out/Actua_v1.3_in_case.step"""
import cadquery as cq

import build_case as BC
import build_clean_pcb as C
import pcb_data


def main(with_motor=True):
    BC.PADS_SRC = pcb_data.load()
    frame, _ = BC.make_frame()
    cover = BC.make_cover()
    fps, board, _n, parts, back, _missing = C.build()
    if not with_motor:
        back = {k: v for k, v in back.items() if k != "NEMA17 motor"}
    cv, fv = cover.val(), frame.val()
    print("\ncase vs populated PCB (mm3 of overlap):")
    print(f"  cover vs frame {cv.intersect(fv).Volume():.2f}   (barb preload)")
    print(f"  cover vs bare PCB {cv.intersect(board).Volume():.2f}   (clamp pad preload, 0.05 mm)")
    print(f"  frame vs bare PCB {fv.intersect(board).Volume():.2f}")
    bad = []
    for k, (s, _) in {**parts, **back}.items():
        for nm, c in (("cover", cv), ("frame", fv)):
            b1, b2 = s.BoundingBox(), c.BoundingBox()
            if (b1.xmax < b2.xmin or b2.xmax < b1.xmin or b1.ymax < b2.ymin or b2.ymax < b1.ymin
                    or b1.zmax < b2.zmin or b2.zmax < b1.zmin):
                continue
            v = s.intersect(c).Volume()
            if v > 0.05:
                bad.append((k, nm, v))
    for k, nm, v in sorted(bad, key=lambda t: -t[2]):
        print(f"  {k} / {nm}: {v:.2f}")
    print("  no component touches the case" if not bad else f"  {len(bad)} contacts listed above")
    asm = cq.Assembly(name="Actua_v1.3_in_case" + ("" if with_motor else "_no_motor"))
    asm.add(cq.Workplane("XY").add(board), name="PCB v1.3", color=cq.Color(0.0, 0.35, 0.18))
    for k, (s, c) in {**parts, **back}.items():
        asm.add(s, name=k, color=cq.Color(*c))
    asm.add(cover, name="case cover", color=cq.Color(0.93, 0.93, 0.9, 0.45))
    asm.add(frame, name="case frame", color=cq.Color(0.93, 0.93, 0.9))
    name = "Actua_v1.3_in_case" + ("" if with_motor else "_no_motor") + ".step"
    asm.save(str(BC.OUT / name))
    print("wrote", BC.OUT / name)


if __name__ == "__main__":
    import sys
    main(with_motor="--no-motor" not in sys.argv)

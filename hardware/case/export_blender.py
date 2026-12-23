"""Export every part of the in-case assembly (no motor) as a mesh for Blender.
   python export_blender.py            -> out/blender/meshes/*.stl + parts.json
   then: blender -b -P make_blend.py   -> out/Actua_v1.3_in_case.blend
"""
import json
import re

import cadquery as cq

import build_case as BC
import build_clean_pcb as C
import pcb_data

MESH = BC.OUT / "blender" / "meshes"


def slug(name):
    return re.sub(r"[^A-Za-z0-9]+", "_", name).strip("_")


def main():
    MESH.mkdir(parents=True, exist_ok=True)
    BC.PADS_SRC = pcb_data.load()
    frame, _ = BC.make_frame()
    cover = BC.make_cover()
    fps, board, _n, parts, back, _m = C.build()
    back = {k: v for k, v in back.items() if "motor" not in k}
    items = {"PCB": (board, (0.0, 0.35, 0.18), "pcb"),
             "Case cover": (cover.val(), (0.93, 0.93, 0.9), "cover"),
             "Case frame": (frame.val(), (0.93, 0.93, 0.9), "frame")}
    for k, (s, c) in {**parts, **back}.items():
        kind = "metal" if ("standoff" in k or "heatsink" in k) else "part"
        items[k] = (s, c, kind)
    meta = []
    for k, (s, c, kind) in items.items():
        f = MESH / (slug(k) + ".stl")
        cq.exporters.export(cq.Workplane("XY").add(s), str(f), tolerance=0.03, angularTolerance=0.15)
        meta.append({"name": k, "file": f.name, "color": list(c), "kind": kind})
    (BC.OUT / "blender" / "parts.json").write_text(json.dumps(meta, indent=1))
    print(len(meta), "meshes written to", MESH)


if __name__ == "__main__":
    main()

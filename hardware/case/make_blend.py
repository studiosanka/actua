"""Run inside Blender: blender -b -P make_blend.py
Builds out/Actua_v1.3_in_case.blend from the meshes written by export_blender.py (millimetres -> metres)."""
import json
import math
import os

import bpy
from mathutils import Vector

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "out")
MESH = os.path.join(OUT, "blender", "meshes")
S = 0.001
CENTRE = Vector((26.0, 30.0, 0.0))   # board centre in mm

bpy.ops.wm.read_factory_settings(use_empty=True)
scene = bpy.context.scene
meta = json.load(open(os.path.join(OUT, "blender", "parts.json")))


def principled(name, rgb, rough=0.5, metal=0.0, **kw):
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    b = m.node_tree.nodes["Principled BSDF"]
    b.inputs["Base Color"].default_value = (*rgb, 1)
    b.inputs["Roughness"].default_value = rough
    b.inputs["Metallic"].default_value = metal
    for k, v in kw.items():
        if k in b.inputs:
            b.inputs[k].default_value = v
    return m


mats = {
    "pcb": principled("PCB solder mask", (0.0, 0.22, 0.10), 0.35),
    "metal": principled("Brass / aluminium", (0.8, 0.65, 0.35), 0.3, 1.0),
    "frame": principled("Frame plastic", (0.75, 0.75, 0.73), 0.45),
    # Frosted translucent cover so the board shows through. IOR 1.0 keeps the view straight through the walls.
    # For an opaque cover, set Transmission Weight to 0 on this material.
    "cover": principled("Cover plastic (translucent)", (0.8, 0.8, 0.78), 0.3,
                        **{"Transmission Weight": 0.85, "IOR": 1.0}),
}

cols = {n: bpy.data.collections.new(n) for n in ("Case", "Board", "Parts")}
for c in cols.values():
    scene.collection.children.link(c)

for p in meta:
    path = os.path.join(MESH, p["file"])
    before = set(bpy.data.objects)
    if hasattr(bpy.ops.wm, "stl_import"):
        bpy.ops.wm.stl_import(filepath=path)
    else:
        bpy.ops.import_mesh.stl(filepath=path)
    ob = (set(bpy.data.objects) - before).pop()
    ob.name = p["name"]
    ob.data.transform(__import__("mathutils").Matrix.Translation(-CENTRE))
    ob.scale = (S, S, S)
    bpy.context.view_layer.objects.active = ob
    ob.select_set(True)
    bpy.ops.object.transform_apply(location=False, rotation=False, scale=True)
    ob.select_set(False)
    kind = p["kind"]
    if kind == "part":
        r, g, b = p["color"]
        mat = principled("Part " + p["name"], (r, g, b), 0.5)
    else:
        mat = mats[{"cover": "cover", "frame": "frame"}.get(kind, kind)]
    ob.data.materials.append(mat)
    for poly in ob.data.polygons:
        poly.use_smooth = True
    for c in ob.users_collection:
        c.objects.unlink(ob)
    cols["Case" if kind in ("cover", "frame") else "Board" if kind == "pcb" else "Parts"].objects.link(ob)

# smooth shading with a crease angle so flat faces stay flat
for ob in bpy.data.objects:
    if ob.type == "MESH":
        mod = ob.modifiers.new("AutoSmooth", "WEIGHTED_NORMAL") if False else None
        try:
            bpy.context.view_layer.objects.active = ob
            ob.select_set(True)
            bpy.ops.object.shade_auto_smooth(angle=math.radians(35))
            ob.select_set(False)
        except Exception:
            pass

# floor
bpy.ops.mesh.primitive_plane_add(size=2.0, location=(0, 0, -7.0 * S))
floor = bpy.context.object
floor.name = "Floor"
floor.data.materials.append(principled("Floor", (0.35, 0.36, 0.38), 0.6))

# lights, camera, world
world = bpy.data.worlds.new("World")
scene.world = world
world.use_nodes = True
bg = world.node_tree.nodes["Background"]
bg.inputs["Color"].default_value = (0.85, 0.87, 0.9, 1)
bg.inputs["Strength"].default_value = 0.25


def area(name, loc, energy, size):
    d = bpy.data.lights.new(name, "AREA")
    d.energy, d.size = energy, size
    o = bpy.data.objects.new(name, d)
    scene.collection.objects.link(o)
    o.location = loc
    direction = Vector((0, 0, 0.01)) - Vector(loc)
    o.rotation_euler = direction.to_track_quat("-Z", "Y").to_euler()


area("Key", (0.18, -0.2, 0.25), 12, 0.2)
area("Fill", (-0.25, -0.1, 0.12), 4, 0.3)
area("Rim", (0.0, 0.25, 0.15), 8, 0.2)

cam_d = bpy.data.cameras.new("Camera")
cam_d.lens = 70
cam = bpy.data.objects.new("Camera", cam_d)
scene.collection.objects.link(cam)
cam.location = (0.19, -0.24, 0.17)
cam.rotation_euler = (Vector((0, 0, 0.012)) - cam.location).to_track_quat("-Z", "Y").to_euler()
scene.camera = cam

scene.view_settings.exposure = -2.0
scene.render.engine = "CYCLES"
scene.cycles.samples = 128
scene.cycles.use_denoising = True
scene.render.resolution_x, scene.render.resolution_y = 1920, 1080

bpy.ops.wm.save_as_mainfile(filepath=os.path.join(OUT, "Actua_v1.3_in_case.blend"))
print("saved", os.path.join(OUT, "Actua_v1.3_in_case.blend"), "objects:", len(bpy.data.objects))

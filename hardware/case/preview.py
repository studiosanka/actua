"""Quick shaded preview of the assembly (matplotlib, no GPU): python preview.py -> out/preview.png"""
import sys
import cadquery as cq
import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
import numpy as np
from mpl_toolkits.mplot3d.art3d import Poly3DCollection

def tris(shape, tol=0.08):
    v, t = shape.val().tessellate(tol, 0.3)
    v = np.array([(p.x, p.y, p.z) for p in v]); return v[np.array(t)]

def draw(ax, T, color, light=(0.4, -0.5, 0.75)):
    n = np.cross(T[:, 1] - T[:, 0], T[:, 2] - T[:, 0]); n /= np.linalg.norm(n, axis=1, keepdims=True) + 1e-12
    sh = np.abs(n @ (np.array(light) / np.linalg.norm(light))) * 0.7 + 0.3
    col = np.outer(sh, color); col = np.c_[col, np.ones(len(col))]
    ax.add_collection3d(Poly3DCollection(T, facecolors=col, edgecolors="none"))

if __name__ == "__main__":
    import build_case as bc, pcb_data
    bc.PADS_SRC = pcb_data.load()
    frame, _ = bc.make_frame(); cover = bc.make_cover()
    fig = plt.figure(figsize=(21, 7.5), dpi=100)
    for i, (el, az, title) in enumerate(((28, -58, "iso, USB side"), (28, 125, "iso, servo side"), (90, -90, "top (USB edge up)"))):
        ax = fig.add_subplot(1, 3, i + 1, projection="3d")
        draw(ax, tris(frame), (0.25, 0.25, 0.28)); draw(ax, tris(cover), (0.88, 0.88, 0.85))
        ax.set_xlim(-5, 57); ax.set_ylim(-2, 62); ax.set_zlim(-8, 54)
        ax.set_box_aspect((62, 64, 62)); ax.view_init(el, az); ax.set_axis_off(); ax.set_title(title)
    plt.tight_layout(); plt.savefig(bc.OUT / "preview.png"); print("ok")

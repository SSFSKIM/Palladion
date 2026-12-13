"""R8 / R4 release side (MacBook, Manim CE 0.20.1, CPU only, one process): Create(plot, linear) with a dot kept beside the
plot by an updater, dot.add_updater(lambda m: m.next_to(g, RIGHT, buff=0.1)); at alpha = j/240 the dot's centre, the plot's
box, and the dot as drawn in the release's own raster (1920x1080, read by tests/parity/measure.py). Also a Line.
    venv/bin/python -I r8_release.py <tests/parity dir> <out.json>"""
import json, sys
import numpy as np
sys.path.insert(0, sys.argv[1])
import measure
import manim
from manim import Axes, Camera, Create, Dot, Line, Uncreate, ShowPassingFlash, WHITE, PURE_RED, RIGHT, config, linear
assert manim.__version__ == "0.20.1"
config.pixel_width, config.pixel_height, config.frame_height, config.frame_width = 1920, 1080, 8.0, 8.0 * 16 / 9
config.background_color = "#000000"
HALF_PI = float(np.pi / 2)
def foundation_axes():
    return Axes(x_range=(0, 2.25, 0.5), y_range=(0, 4.5, 1), x_length=5.6, y_length=5.0).shift((-3.6, -0.55, 0.0))
CASES = [
    ("x2", lambda: foundation_axes().plot(lambda x: x * x, x_range=[0, 2], color=WHITE), [0, 1, 7, 120, 240]),
    ("tan_breaks", lambda: Axes().plot(np.tan, x_range=[-3.0, 3.0], discontinuities=[-HALF_PI, HALF_PI], color=WHITE), [0, 30, 57, 58, 59, 60, 100, 150, 181, 182, 183, 200, 239, 240]),
    ("inv_break", lambda: Axes().plot(lambda x: 1 / x, x_range=[-3.0, 3.0], discontinuities=[0.0], color=WHITE), [0, 60, 119, 120, 121, 150, 200, 240]),
    ("line", lambda: Line((-3.0, -1.0, 0.0), (2.0, 1.0, 0.0), color=WHITE), [0, 1, 120, 240]),
]
def red(img):
    r = measure.read(img, "red")
    return None if r is None else [round(r["x"], 4), round(r["y"], 4)]
out = {}
for name, make, js in CASES:
    g = make(); d = Dot(radius=0.05, color=PURE_RED)
    d.add_updater(lambda m: m.next_to(g, RIGHT, buff=0.1))
    anim = Create(g, rate_func=linear); anim.begin()
    out[name] = {}
    print("==", name)
    for j in js:
        anim.interpolate(j / 240); d.update(0)
        P = g.points
        cam = Camera(); cam.reset()
        try:
            cam.capture_mobjects([g, d]); img = np.asarray(cam.get_image().convert("RGB"), dtype=np.uint8); drawn = red(img)
        except Exception as e:
            drawn = f"raster failed: {type(e).__name__}"
        c = d.get_center()
        out[name][j] = dict(dot=[float(c[0]), float(c[1])], drawn=drawn, points=len(P), ymin=float(P[:, 1].min()) if len(P) else None, ymax=float(P[:, 1].max()) if len(P) else None)
        print(f"  frame {j:3d}: {len(P)} points, y in [{out[name][j]['ymin']:.4g}, {out[name][j]['ymax']:.4g}] | dot ({c[0]:.4g}, {c[1]:.4g}), drawn at {drawn}")
    anim.finish()
# the other empty states, on the workload plot: Uncreate's end and a zero-width flash, the dot by the same updater
for label, cls, kw, alphas in (("uncreate", Uncreate, {}, [0.0, 0.5, 1.0]), ("flash", ShowPassingFlash, dict(time_width=0.4), [0.0, 0.5, 1.0])):
    g = foundation_axes().plot(lambda x: x * x, x_range=[0, 2], color=WHITE); d = Dot(radius=0.05, color=PURE_RED)
    d.add_updater(lambda m: m.next_to(g, RIGHT, buff=0.1))
    anim = cls(g, rate_func=linear, **kw); anim.begin()
    for a in alphas:
        anim.interpolate(a); d.update(0); c = d.get_center()
        print(f"== {label} at alpha {a}: {len(g.points)} points, first {np.round(g.points[0][:2], 4).tolist() if len(g.points) else None} | dot ({c[0]:.4f}, {c[1]:.4f})")
        out.setdefault(label, {})[a] = dict(dot=[float(c[0]), float(c[1])], points=len(g.points))
json.dump(out, open(sys.argv[2], "w"))

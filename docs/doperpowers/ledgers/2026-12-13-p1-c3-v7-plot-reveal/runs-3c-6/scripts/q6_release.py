"""Q6 release side (MacBook, CPU, single process): Manim CE 0.20.1, a plot warped (ApplyMatrix shear [[1, .5], [0, 1]],
or ApplyPointwiseFunction (x, y) -> (x, y + 0.1 x^2)) and then Uncreate (linear) or ShowPassingFlash (linear,
time_width 0.4), at alpha 0.25 / 0.5 / 0.75. Driven by the animations' own begin/interpolate/finish (as Scene.play does).
For each frame: the curves kept, each drawn end mapped back through the warp's inverse (the matrix's; for the pointwise
map, y - 0.1 x^2) to the axes' x, which is the plot's parameter, against (a) the share of curves the alpha gives
(proportion of Manim's curves, linear inside a curve between the sample parameters), (b) the parameter share, (c) the
arc-length share of the warped curve. Then Manim's own Cairo raster (1920x1080, frame height 8), read by
tests/parity/measure.py: the white ink's box, whole and in a 0.6-unit window about each drawn end.
    ~/.local/share/palladion-spikes/s2/venv/bin/python -I q6_release.py <tests/parity dir> <out.json> [<pngdir>]"""
import json, sys
import numpy as np
sys.path.insert(0, sys.argv[1])
import measure
import manim
from manim import (ApplyMatrix, ApplyPointwiseFunction, Axes, Camera, ShowPassingFlash, Uncreate, VMobject, WHITE, config,
                   linear)
from manim.utils.bezier import bezier
assert manim.__version__ == "0.20.1"
config.pixel_width, config.pixel_height, config.frame_height, config.frame_width = 1920, 1080, 8.0, 8.0 * 16 / 9
config.background_color = "#000000"
PX = 135.0
SHEAR = np.array([[1.0, 0.5], [0.0, 1.0]])
INV = np.linalg.inv(SHEAR)
PLOTS = {"x2": (lambda x: x * x, dict(x_range=[-2, 2])), "sin": (np.sin, dict(x_range=[-3, 3]))}
WARPS = {
    "shear": (lambda g: ApplyMatrix(SHEAR, g), lambda p: np.array([*(INV @ p[:2]), 0.0])),
    "pointwise": (lambda g: ApplyPointwiseFunction(lambda p: np.array([p[0], p[1] + 0.1 * p[0] ** 2, p[2]]), g),
                  lambda p: np.array([p[0], p[1] - 0.1 * p[0] ** 2, 0.0])),
}
if len(sys.argv) > 3 and sys.argv[3] == "--no-warp":  # the control: the same reveals of the unwarped plot
    WARPS = {"none": (None, lambda p: np.array([p[0], p[1], 0.0]))}
    del sys.argv[3]
REVEALS = {
    "uncreate": lambda g: Uncreate(g, rate_func=linear),
    "flash": lambda g: ShowPassingFlash(g, time_width=0.4, rate_func=linear),
}
ALPHAS = (0.25, 0.5, 0.75)

def play(anim, alpha):
    anim.begin(); anim.interpolate(alpha)

def dense(points, k=64):
    """The curve's polyline, k points a cubic, and the cumulative arc length."""
    us = np.linspace(0, 1, k)
    segs = [np.array([bezier(points[i:i + 4])(u) for u in us]) for i in range(0, len(points), 4)]
    P = np.vstack(segs)[:, :2]
    L = np.concatenate([[0], np.cumsum(np.hypot(*np.diff(P, axis=0).T))])
    return P, L

def arc_share(P, L, q):
    i = int(np.argmin(np.hypot(*(P - q[:2]).T)))
    return float(L[i] / L[-1])

def raster(mobs):
    cam = Camera(); cam.reset(); cam.capture_mobjects(mobs)
    return np.asarray(cam.get_image().convert("RGB"), dtype=np.uint8)

def reading(img, window=None):
    r = measure.read(img, "white", window)
    return None if r is None else {k: r[k] for k in ("x", "y", "width", "height")}

out = {}
for pname, (fn, kw) in PLOTS.items():
    for wname, (warp, unwarp) in WARPS.items():
        ax = Axes(); g = ax.plot(fn, color=WHITE, **kw)
        N = g.get_num_curves(); t0, t1 = g.t_min, g.t_max
        before = g.points.copy()
        if warp is not None:
            w = warp(g); w.begin(); w.interpolate(1.0); w.finish()
        warped = g.points.copy()
        # does the warp keep one cubic per sample parameter, and is each anchor the warp of the unwarped anchor?
        same_count = len(warped) == len(before)
        anchors_mapped = float(np.max(np.abs(np.array([unwarp(p) for p in warped[0::4]])[:, :2] - before[0::4, :2])))
        handles_mapped = float(np.max(np.abs(np.array([unwarp(p) for p in warped])[:, :2] - before[:, :2])))
        P, L = dense(warped)
        params = np.array([float(ax.p2c(unwarp(p))[0]) for p in warped[0::4]] + [float(ax.p2c(unwarp(warped[-1]))[0])])
        print(f"\n== {pname} / {wname}: N={N} curves, t in [{t0:g}, {t1:g}], step {g.t_step:g}; after the warp: same point count={same_count}, "
              f"anchors = warp(anchors) to {anchors_mapped:.2g} units, every control point to {handles_mapped:.2g} units; "
              f"curve starts' parameters uniform: max |dt - step| = {np.max(np.abs(np.diff(params[:-1]) - g.t_step)):.2g}")
        for rname, mk in REVEALS.items():
            for a in ALPHAS:
                gg = g.copy()
                anim = mk(gg); play(anim, a)
                pts = gg.points
                if len(pts) == 0:
                    print(f"  {rname} alpha {a}: nothing drawn"); continue
                ends = {"start": pts[0], "end": pts[-1]}
                if rname == "uncreate":
                    shares = {"start": 0.0, "end": 1.0 - a}
                else:
                    up = min(a * 1.4, 1.0); lo = max(a * 1.4 - 0.4, 0.0); shares = {"start": lo, "end": up}
                row = dict(curves=len(pts) // 4, ends={})
                img = raster([gg])
                row["whole"] = reading(img)
                for side, q in ends.items():
                    t = float(ax.p2c(unwarp(q))[0])
                    s = shares[side]
                    k = min(int(s * N), N - 1); r = s * N - k
                    starts = params[:-1]; stops = np.append(params[1:-1], t1)
                    t_rule = float(starts[k] + r * (stops[k] - starts[k]))
                    win = (q[0] - 0.3, q[1] - 0.3, q[0] + 0.3, q[1] + 0.3)
                    row["ends"][side] = dict(point=q[:2].tolist(), param=t, param_share=(t - t0) / (t1 - t0), curve_share=s,
                                             t_curve_rule=t_rule, arc_share_warped=arc_share(P, L, q), window=list(win),
                                             reading=reading(img, win))
                out[f"{pname}/{wname}/{rname}/{a}"] = row
                desc = "; ".join(f"{side} at x={e['param']:.4f} (param share {e['param_share']:.4f}, curve share {e['curve_share']:.4f}"
                                 f" -> rule x {e['t_curve_rule']:.4f}, arc share on warped {e['arc_share_warped']:.4f})"
                                 for side, e in row["ends"].items() if not (rname == "uncreate" and side == "start"))
                print(f"  {rname:8s} alpha {a}: {row['curves']} curves; {desc}; box {row['whole']}")
                if len(sys.argv) > 3:
                    from PIL import Image
                    Image.fromarray(img).save(f"{sys.argv[3]}/{pname}_{wname}_{rname}_{a}.png")
json.dump(out, open(sys.argv[2], "w"))

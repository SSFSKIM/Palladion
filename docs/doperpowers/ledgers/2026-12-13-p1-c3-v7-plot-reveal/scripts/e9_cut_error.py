"""E9 (palladion-cpu): where a cut inside a chord of the sampling is placed, and its error against the function.
For alpha = k/960 over the range: the chord the parameter falls in, then three placements of the end:
  exact      the curve's own point f(t)                      (error 0 by construction; listed for the last chord's bound)
  projected  the point of the chord nearest f(t)             (within the tolerance by the certificate)
  lerp       the chord's point at the parameter's linear share between the chord's end parameters
Distances to f(t) in px at 1080p (135 px a unit); the tolerance is 8 * 2^-16 units = 0.0165 px.
Also the chord's own distance from the curve at its middle, as a check of the sampling.
    PYTHONPATH=<tree>/python python3 e9_cut_error.py <pld-ir> <outdir>"""
import json, subprocess, sys
from pathlib import Path as P
import numpy as np
from palladion import Axes, Scene
from palladion.plot import ParametricFunction
from palladion.mobject import RecordedBoxes, using_measure_provider
PLD, OUT = sys.argv[1], P(sys.argv[2]); OUT.mkdir(parents=True, exist_ok=True)
PX = 135.0
def run(*a): return subprocess.run([str(x) for x in a], check=True, capture_output=True, text=True).stdout
def sampling(scene, stem):
    w, p = OUT / f"{stem}.wire", OUT / f"{stem}.pldn"
    w.write_bytes(scene.to_wire()); run(PLD, "build", w, "-o", p)
    d = json.loads(run(PLD, "evaluate", p, "--frames", "0:1").splitlines()[0])
    (g,) = [n["geometry"] for n in d["nodes"].values() if n["geometry"].get("kind") == "Path"]
    pts = np.array([float.fromhex(v) for v in g["points"]]).reshape(-1, 2)
    starts = [i for i, v in enumerate(g["verbs"]) if v == "MoveTo"] + [len(pts)]
    return [pts[a:b] for a, b in zip(starts, starts[1:])]

def graph(fn, x_range, mk=Axes):
    ax = mk(); g = ax.plot(fn, x_range=x_range, key="plot")
    o, ex, ey = (np.asarray(ax.c2p(*v), dtype=float) for v in ((0, 0), (1, 0), (0, 1)))
    ox, oy, ux, uy = o[0], o[1], ex[0] - o[0], ey[1] - o[1]
    return g, (lambda t: np.array([ox + ux * t, oy + uy * fn(t)])), (lambda P_: (P_[:, 0] - ox) / ux), x_range

def foundation_axes():
    ax = Axes(x_range=(0, 2.25, 0.5), y_range=(0, 4.5, 1), x_length=5.6, y_length=5.0)
    return ax.shift((-3.6, -0.55, 0.0))

def parametric(f, t_range, t_of):
    g = ParametricFunction(lambda t: (*f(t), 0), t_range=t_range, key="plot")
    return g, (lambda t: np.array(f(t), dtype=float)), t_of, t_range

CASES = {
    "sin on default axes": lambda: graph(np.sin, (-3.0, 3.0)),
    "x^2 on the workload's axes": lambda: graph(lambda x: x * x, (0.0, 2.0), foundation_axes),
    "exp on default axes": lambda: graph(np.exp, (-3.0, 1.3)),
    "a straight line traversed unevenly, (10 t^8 - 5, t/2)": lambda: parametric(lambda t: (10 * t ** 8 - 5, 0.5 * t), (0.0, 1.0), lambda P_: 2 * P_[:, 1]),
    "a parabola traversed unevenly, (6 t^3 - 3, 3 t^6 - 1.5)": lambda: parametric(lambda t: (6 * t ** 3 - 3, 3 * t ** 6 - 1.5), (0.0, 1.0), lambda P_: np.cbrt((P_[:, 0] + 3) / 6)),
}
with using_measure_provider(RecordedBoxes(default=(-0.3, -0.35, 0.3, 0.35))):
    for k, (name, make) in enumerate(CASES.items()):
        g, point, t_of, (t0, t1) = make()
        s = Scene(fps=60); s.add(g)
        (R,) = sampling(s, f"c{k}")
        ts = t_of(R)
        err = dict(projected=0.0, lerp=0.0, last_chord=0.0, mid=0.0)
        longest = float(np.hypot(*np.diff(R, axis=0).T).max())
        for a in np.arange(1, 960) / 960:
            t = t0 + a * (t1 - t0)
            i = int(np.clip(np.searchsorted(ts, t, side="right") - 1, 0, len(R) - 2))
            A, B = R[i], R[i + 1]; e = point(t)
            d = B - A; L2 = float(d @ d)
            w = float(np.clip((e - A) @ d / L2, 0, 1)); proj = A + w * d
            wl = (t - ts[i]) / (ts[i + 1] - ts[i]); lerp = A + wl * d
            err["projected"] = max(err["projected"], float(np.hypot(*(proj - e))))
            err["lerp"] = max(err["lerp"], float(np.hypot(*(lerp - e))))
            # the last chord of an exact-end cut, A -> f(t): the curve between, sampled, against that chord
            tt = np.linspace(ts[i], t, 9)[1:-1]
            c = e - A; C2 = float(c @ c)
            for u in tt:
                q = point(u); ww = float(np.clip((q - A) @ c / C2, 0, 1)) if C2 > 0 else 0.0
                err["last_chord"] = max(err["last_chord"], float(np.hypot(*(A + ww * c - q))))
        for i in range(len(R) - 1):
            q = point((ts[i] + ts[i + 1]) / 2); A, d = R[i], R[i + 1] - R[i]
            w = float(np.clip((q - A) @ d / float(d @ d), 0, 1)); err["mid"] = max(err["mid"], float(np.hypot(*(A + w * d - q))))
        print(f"{name}: {len(R)} points, longest chord {longest * PX:.1f} px | chord's distance from the curve at its middle {err['mid'] * PX:.4f} px | "
              f"end placed: projected {err['projected'] * PX:.4f} px, lerp by parameter {err['lerp'] * PX:.4f} px from f(t) | exact end: the last chord within {err['last_chord'] * PX:.4f} px of the curve", flush=True)

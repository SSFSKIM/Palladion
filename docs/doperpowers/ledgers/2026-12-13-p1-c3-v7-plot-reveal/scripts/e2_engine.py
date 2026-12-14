"""E2 (palladion-cpu): the engine's own polylines for plotted graphs, in float64 (pld-ir evaluate).
Per case: the unrevealed constant plot's sampling (what a cut would be taken from), at node scales
1 and 4 (the tolerance follows the stretch); trunk's reveal (the range form) at every frame of a
linear 4 s Create at 60 fps (alpha = k/240); a constant plot under a Proportion trim of 0.5 at both
scales (where 'a proportion of our points' ends).
    PYTHONPATH=<tree>/python python3 e2_engine.py <pld-ir> <outdir>"""
import json, math, subprocess, sys
from pathlib import Path
import numpy as np
from palladion import Axes, Create, Scene
from palladion.rate import linear
from palladion.mobject import RecordedBoxes, using_measure_provider

PLD, OUT = sys.argv[1], Path(sys.argv[2])
OUT.mkdir(parents=True, exist_ok=True)
HALF_PI = float(np.pi / 2)
FRAMES = 240

def foundation_axes():
    ax = Axes(x_range=(0, 2.25, 0.5), y_range=(0, 4.5, 1), x_length=5.6, y_length=5.0)
    return ax.shift((-3.6, -0.55, 0.0))

CASES = [
    ("sin default axes", Axes, np.sin, dict(x_range=(-3.0, 3.0))),
    ("x^2 foundation axes (workload arm)", foundation_axes, lambda x: x * x, dict(x_range=(0, 2))),
    ("sin, short last curve", Axes, np.sin, dict(x_range=(-3.0, 2.995))),
    ("tan, no breaks declared", Axes, np.tan, dict(x_range=(-3.0, 3.0))),
    ("tan, breaks declared", Axes, np.tan, dict(x_range=(-3.0, 3.0), discontinuities=[-HALF_PI, HALF_PI])),
    ("tan, breaks declared, dt 0.1", Axes, np.tan, dict(x_range=(-3.0, 3.0), discontinuities=[-HALF_PI, HALF_PI], dt=0.1)),
    ("1/x, break declared", Axes, lambda x: 1 / x, dict(x_range=(-3.0, 3.0), discontinuities=[0.0])),
    ("exp(x) steep", Axes, np.exp, dict(x_range=(-3.0, 1.3))),
]

def run(*a):
    return subprocess.run([PLD, *a], check=True, capture_output=True, text=True).stdout

def paths(wire: bytes, stem: str, frames: str):
    w, p = OUT / f"{stem}.wire", OUT / f"{stem}.pldn"
    w.write_bytes(wire)
    run("build", str(w), "-o", str(p))
    out = []
    for line in run("evaluate", str(p), "--frames", frames).splitlines():
        d = json.loads(line)
        got = [n["geometry"] for n in d["nodes"].values() if n["geometry"].get("kind") == "Path"]
        assert len(got) == 1, len(got)
        g = got[0]
        out.append(dict(verbs=g.get("verbs", []), points=[float.fromhex(v) for v in g.get("points", [])],
                        complete=g.get("complete", True)))
    return out

def scene(mk, fn, kw, *, reveal=False, scale=1.0, trim=None):
    ax = mk()
    g = ax.plot(fn, key="plot", **kw)
    if scale != 1.0:
        g.node.scale = (scale, scale, 1.0)
    if trim is not None:
        g.node.trim_end = trim
    s = Scene(fps=60)
    s.add(g)
    if reveal:
        s.timeline = Create(g, rate_func=linear, run_time=FRAMES / 60, key="reveal")
    return ax, g, s

doc = []
with using_measure_provider(RecordedBoxes(default=(-0.3, -0.35, 0.3, 0.35))):
    for k, (name, mk, fn, kw) in enumerate(CASES):
        ax, g, s = scene(mk, fn, kw)
        knots = g._manim_curve_knots()
        o, ex, ey = (np.asarray(ax.c2p(*v), dtype=float) for v in ((0, 0), (1, 0), (0, 1)))
        row = dict(name=name, knots=knots, origin=o[:2].tolist(), ux=float(ex[0] - o[0]), uy=float(ey[1] - o[1]),
                   t_min=float(g.t_min), t_max=float(g.t_max), node=type(g.node).__name__)
        row["full"] = {}
        for sc in (1.0, 4.0):
            _, _, s = scene(mk, fn, kw, scale=sc)
            row["full"][str(sc)] = paths(s.to_wire(), f"c{k}_full_{sc:g}", "0:1")[0]
        _, _, s = scene(mk, fn, kw, reveal=True)
        row["reveal"] = paths(s.to_wire(), f"c{k}_reveal", f"0:{FRAMES + 1}")
        row["prop_trim_half"] = {}
        for sc in (1.0, 4.0):
            _, _, s = scene(mk, fn, kw, scale=sc, trim=0.5)
            row["prop_trim_half"][str(sc)] = paths(s.to_wire(), f"c{k}_trim_{sc:g}", "0:1")[0]
        doc.append(row)
        f1, f4 = row["full"]["1.0"], row["full"]["4.0"]
        print(name, "| full points", len(f1["points"]) // 2, "at 4x", len(f4["points"]) // 2, "| complete", f1["complete"],
              "| reveal frames", len(row["reveal"]), "| mid-reveal points", len(row["reveal"][FRAMES // 2]["points"]) // 2,
              "| proportion-0.5 end x at 1x, 4x:", row["prop_trim_half"]["1.0"]["points"][-2:], row["prop_trim_half"]["4.0"]["points"][-2:], flush=True)
json.dump(doc, open(OUT / "e2_engine.json", "w"))

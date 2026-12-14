"""Q3(c) trunk side (palladion-cpu, tree 4a1fa4e83): the same scenes as q3_release.py in trunk's SDK. Each either
refuses at to_wire (the exception printed whole) or builds; a built one is evaluated with pld-ir and the dot's world
translation is read per frame (30 fps, frame k = alpha k/30).
    cd <tree> && tools/env python3 q3_trunk.py <tree> <outdir>"""
import json, subprocess, sys, traceback
from pathlib import Path as P
import numpy as np
TREE, OUT = P(sys.argv[1]), P(sys.argv[2]); OUT.mkdir(parents=True, exist_ok=True)
import palladion
from palladion import Axes, Create, Dot, MoveAlongPath
from palladion.timeline import Parallel, Scene, Sequential
from palladion.rate import linear, smooth
PLD = TREE / "build/release/cpp/ir/pld-ir"
PLOTS = {"x2": (lambda x: x * x, dict(x_range=(-2, 2))), "sin": (np.sin, dict(x_range=(-3, 3)))}

def run(*a): return subprocess.run([str(x) for x in a], check=True, capture_output=True, text=True).stdout

def dots(scene, stem, frames):
    w, p = OUT / f"{stem}.wire", OUT / f"{stem}.pldn"
    w.write_bytes(scene.to_wire()); run(PLD, "build", w, "-o", p)
    ids = {n.get("key"): str(n["id"]) for n in json.loads(run(PLD, "dump", p))["composition"]["nodes"]}
    ev = [json.loads(l) for l in run(PLD, "evaluate", p, "--frames", frames).splitlines()]
    w.unlink(); p.unlink()
    return [[float.fromhex(e["nodes"][ids["dot"]]["world"][k]) for k in (12, 13)] for e in ev]

out = {}
for plot, (fn, kw) in PLOTS.items():
    for variant in ("create_then_move_one_play", "move_then_create_one_play", "half_create_then_move"):
        for rname, rate in (("linear", linear), ("smooth", smooth)):
            key = f"{plot}/{variant}/{rname}"
            ax = Axes(); g = ax.plot(fn, key="plot", **kw); d = Dot(key="dot")
            full = np.asarray(g.points, dtype=float)[:, :2].tolist()
            s = Scene(fps=30); s.add(d)
            if variant == "create_then_move_one_play":
                s.timeline = Sequential(Parallel(Create(g, rate_func=rate, run_time=1), MoveAlongPath(d, g, rate_func=rate, run_time=1)))
                frames = "0:31"
            elif variant == "move_then_create_one_play":
                s.timeline = Sequential(Parallel(MoveAlongPath(d, g, rate_func=rate, run_time=1), Create(g, rate_func=rate, run_time=1)))
                frames = "0:31"
            else:
                s.timeline = Sequential(Create(g, run_time=1, rate_func=lambda t: 0.5 * t), MoveAlongPath(d, g, rate_func=rate, run_time=1))
                frames = "30:61"
            rec = out[key] = dict(full=full)
            try:
                rec["dots"] = dots(s, key.replace("/", "_"), frames)
                rec["built"] = True
                print(f"== {key}: BUILDS; dot at frames {frames}: " + ", ".join(f"{i}:{np.round(v, 3).tolist()}" for i, v in enumerate(rec['dots']) if i % 5 == 0 or i == 30), flush=True)
            except Exception as e:
                rec["built"] = False
                rec["error"] = f"{type(e).__module__}.{type(e).__name__}: {e}"
                rec["where"] = traceback.format_exc().splitlines()[-6:]
                print(f"== {key}: REFUSED: {rec['error']}", flush=True)
json.dump(out, open(OUT / "q3_trunk.json", "w"))

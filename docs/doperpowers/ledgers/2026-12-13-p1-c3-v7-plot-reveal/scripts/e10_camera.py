"""E10 (palladion-cpu, under tools/measure): a plot under a moving 2D camera, with and without a reveal. The camera zooms
to 4x (frame height 8 -> 2, two tolerance exponents crossed) or pans, over the 1 s of the reveal, linear.
  static      the plot never revealed: what "an unrevealed plot under a moving camera" costs today
  range       trunk's reveal (the range form): sampled again at every step
  const_trim  the constant curve under a trim that moves every frame: the proposal's proxy (one sampling per exponent, a cut a step)
pld-ir keys, one thread, PALLADION_SELF_CHECK=0, 1 and 8 shutter steps; per frame as path_reveal/measure.py computes it.
    PYTHONPATH=<tree>/python python3 e10_camera.py <pld-ir> <outdir> [runs]"""
import json, os, statistics, subprocess, sys, time, types
from pathlib import Path as P
import numpy as np
from palladion import Axes, Create, Parallel, Scene, VMobject, YELLOW
from palladion.rate import linear
from palladion.mobject import RecordedBoxes, using_measure_provider

PLD, OUT = sys.argv[1], P(sys.argv[2]); OUT.mkdir(parents=True, exist_ok=True)
RUNS = int(sys.argv[3]) if len(sys.argv) > 3 else 7

def arm(camera, kind, fn=lambda x: x * x):
    ax = Axes(x_range=(0, 2.25, 0.5), y_range=(0, 4.5, 1), x_length=5.6, y_length=5.0).shift((-3.6, -0.55, 0.0))
    g = ax.plot(fn, x_range=(0, 2), color=YELLOW, key="plot")
    s = Scene(fps=60)
    if kind == "const_trim":
        g._reveal = types.MethodType(VMobject._reveal, g)
    if kind == "static":
        s.add(g)
    move = (s.camera.frame.animate(run_time=1.0, rate_func=linear).set(height=2.0) if camera == "zoom"
            else s.camera.frame.animate(run_time=1.0, rate_func=linear).shift((1.5, 0.5, 0.0)))
    s.timeline = move if kind == "static" else Parallel(Create(g, rate_func=linear, run_time=1.0, key="reveal"), move)
    return s

ARMS = [(c, k) for c in ("zoom", "pan") for k in ("static", "range", "const_trim")]
def keys(p, steps, frames):
    env = dict(os.environ, PALLADION_SELF_CHECK="0")
    t = time.perf_counter()
    subprocess.run([PLD, "keys", str(p), "--steps", str(steps), "--frames", frames], check=True, env=env, stdout=subprocess.DEVNULL)
    return time.perf_counter() - t
built = {}
with using_measure_provider(RecordedBoxes(default=(-0.3, -0.35, 0.3, 0.35))):
    for a in ARMS:
        stem = "_".join(a); w, p = OUT / f"{stem}.wire", OUT / f"{stem}.pldn"
        w.write_bytes(arm(*a).to_wire()); subprocess.run([PLD, "build", str(w), "-o", str(p)], check=True, capture_output=True)
        n = len(subprocess.run([PLD, "keys", str(p)], check=True, capture_output=True, text=True).stdout.splitlines())
        pts = []
        for f in (1, n // 2, n - 1):
            e = json.loads(subprocess.run([PLD, "evaluate", str(p), "--frames", f"{f}:{f + 1}"], check=True, capture_output=True, text=True).stdout.splitlines()[0])
            pts.append(max((len(x["geometry"].get("points", [])) // 2 for x in e["nodes"].values()), default=0))
        built[a] = (p, n)
        print(json.dumps({"arm": stem, "frames": n, "points_at_first_middle_last": pts}), flush=True)
for steps in (1, 8):
    one, many = ({a: [] for a in ARMS} for _ in range(2))
    for _ in range(RUNS):
        for a in ARMS:
            p, n = built[a]
            one[a].append(keys(p, steps, "0:1")); many[a].append(keys(p, steps, f"0:{n}"))
    for a in ARMS:
        F = built[a][1] - 1
        print(json.dumps({"arm": "_".join(a), "steps": steps, "frames": F, "per_frame_ms": round((statistics.median(many[a]) - statistics.median(one[a])) / F * 1000, 4),
                          "per_run_ms": [round((m - o) / F * 1000, 4) for o, m in zip(one[a], many[a])], "loadavg": os.getloadavg()[0]}), flush=True)
print(json.dumps({"lock": os.environ.get("PALLADION_MEASURE_LOCK_FILE"), "loadavg": os.getloadavg()}))

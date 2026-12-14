"""E4 (palladion-cpu, under tools/measure): what a plot's reveal costs a frame today, and what a cut of a
sampling held across frames costs, by proxies the present binary can run. pld-ir keys, one thread,
PALLADION_SELF_CHECK=0, 1 and 8 shutter steps; per frame = (median t(frames 0..F) - median t(frame 0)) / F,
path_reveal/measure.py's method. Scenes hold the plot alone (no axes: no typeset stage needed).
    PYTHONPATH=<tree>/python python3 e4_cost.py <pld-ir> <outdir> [runs]"""
import json, math, os, statistics, subprocess, sys, time, types
from pathlib import Path
import numpy as np
from palladion import Axes, Create, Scene, VMobject, YELLOW, BLUE
from palladion.mobject import RecordedBoxes, using_measure_provider

PLD, OUT = sys.argv[1], Path(sys.argv[2]); OUT.mkdir(parents=True, exist_ok=True)
RUNS = int(sys.argv[3]) if len(sys.argv) > 3 else 7

def foundation_axes():
    ax = Axes(x_range=(0, 2.25, 0.5), y_range=(0, 4.5, 1), x_length=5.6, y_length=5.0)
    return ax.shift((-3.6, -0.55, 0.0))

def by_trim(plot):
    """The plot revealed as a path is: its node's own trim (a constant curve, cut each frame)."""
    plot._reveal = types.MethodType(VMobject._reveal, plot)
    return plot

def arm(name):
    s = Scene(fps=60)
    if name.startswith("x2"):
        ax = foundation_axes(); g = ax.plot(lambda x: x * x, x_range=(0, 2), color=YELLOW, key="plot")
    elif name.startswith("tan"):
        ax = Axes(); g = ax.plot(np.tan, x_range=(-3, 3), key="plot")
    elif name.startswith("sin"):
        ax = Axes(); g = ax.plot(np.sin, x_range=(-3, 3), key="plot")
    elif name == "sampled801_trim":
        ax = foundation_axes(); g = ax.plot(lambda x: (math.ceil(2 * x) / 2) ** 2, x_range=(0, 2), samples=801, color=BLUE, key="plot")
    elif name == "polyline801_resource":
        ax = foundation_axes()
        pts = [ax.c2p(float(x), (math.ceil(2 * float(x)) / 2) ** 2) for x in np.linspace(0, 2, 801)]
        g = VMobject(stroke_color=BLUE, key="plot").set_points_as_corners(pts)
    if name.endswith("_const_trim"):
        by_trim(g)
    if name.endswith("_static"):
        s.add(g)
        dot = VMobject(key="dot").set_points_as_corners([(6.0, 3.5, 0.0), (6.1, 3.5, 0.0)])
        s.timeline = Create(dot, key="reveal")   # frames exist; the plot is drawn whole and never changes
    else:
        s.timeline = Create(g, key="reveal")
    return s

ARMS = ("x2_range", "x2_const_trim", "x2_static", "sin_range", "sin_const_trim", "tan_range", "tan_const_trim",
        "sampled801_trim", "polyline801_resource")

def keys(pldn, steps, frames):
    env = dict(os.environ, PALLADION_SELF_CHECK="0")
    t = time.perf_counter()
    subprocess.run([PLD, "keys", str(pldn), "--steps", str(steps), "--frames", frames], check=True, env=env, stdout=subprocess.DEVNULL)
    return time.perf_counter() - t

built = {}
with using_measure_provider(RecordedBoxes(default=(-0.3, -0.35, 0.3, 0.35))):
    for a in ARMS:
        w, p = OUT / f"{a}.wire", OUT / f"{a}.pldn"
        w.write_bytes(arm(a).to_wire())
        subprocess.run([PLD, "build", str(w), "-o", str(p)], check=True, capture_output=True)
        n = len(subprocess.run([PLD, "keys", str(p)], check=True, capture_output=True, text=True).stdout.splitlines())
        mid = json.loads(subprocess.run([PLD, "evaluate", str(p), "--frames", f"{n // 2}:{n // 2 + 1}"], check=True, capture_output=True, text=True).stdout.splitlines()[0])
        pts = max((len(x["geometry"].get("points", [])) // 2 for x in mid["nodes"].values()), default=0)
        built[a] = (p, n, pts)
        print(json.dumps({"arm": a, "frames": n, "points_drawn_at_middle": pts}), flush=True)

for steps in (1, 8):
    one, many = ({a: [] for a in ARMS} for _ in range(2))
    for _ in range(RUNS):
        for a in ARMS:
            p, n, _ = built[a]
            one[a].append(keys(p, steps, "0:1")); many[a].append(keys(p, steps, f"0:{n}"))
    for a in ARMS:
        F = built[a][1] - 1
        per = [(m - o) / F * 1000 for o, m in zip(one[a], many[a])]
        print(json.dumps({"arm": a, "steps": steps, "frames": F, "per_frame_ms": round((statistics.median(many[a]) - statistics.median(one[a])) / F * 1000, 4),
                          "per_run_ms": [round(x, 4) for x in per], "loadavg": os.getloadavg()[0]}), flush=True)
prep = {a: ([], []) for a in ARMS}
for _ in range(max(RUNS, 11)):
    for a in ARMS:
        prep[a][0].append(keys(built[a][0], 1, "0:0")); prep[a][1].append(keys(built[a][0], 1, "0:1"))
for a in ARMS:
    print(json.dumps({"arm": a, "prepare_ms": round(statistics.median(prep[a][0]) * 1000, 3),
                      "first_frame_ms": round((statistics.median(prep[a][1]) - statistics.median(prep[a][0])) * 1000, 3), "loadavg": os.getloadavg()[0]}), flush=True)
print(json.dumps({"lock": os.environ.get("PALLADION_MEASURE_LOCK_FILE"), "cpus": os.cpu_count(), "loadavg": os.getloadavg()}))

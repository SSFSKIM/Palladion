"""E8 (palladion-cpu, under tools/measure): what lift 1 would give the sampled plot's reveal. The same 801-point
polyline, revealed by the same Proportion trim (Create, 1 s at 60 fps), as (a) a SampledCurve, which lift 1 does not
reach (its spline is made at every cut), and (b) a path resource of MoveTo and 800 LineTo, which it does. pld-ir keys,
one thread, PALLADION_SELF_CHECK=0; per frame as path_reveal/measure.py computes it.
    PYTHONPATH=<tree>/python python3 e8_lift1_sampled.py <pld-ir> <outdir> [runs]"""
import json, math, os, statistics, subprocess, sys, time, types
from pathlib import Path as P
import numpy as np
from palladion import Axes, Create, Scene, VMobject, BLUE
from palladion.core import Path as CorePath
from palladion.mobject import Mobject, RecordedBoxes, using_measure_provider
from palladion.theme.default import current_theme

PLD, OUT = sys.argv[1], P(sys.argv[2]); OUT.mkdir(parents=True, exist_ok=True)
RUNS = int(sys.argv[3]) if len(sys.argv) > 3 else 9
f = lambda x: (math.ceil(2 * x) / 2) ** 2

def axes():
    ax = Axes(x_range=(0, 2.25, 0.5), y_range=(0, 4.5, 1), x_length=5.6, y_length=5.0)
    return ax.shift((-3.6, -0.55, 0.0))

def arm(name):
    ax = axes(); s = Scene(fps=60)
    g = ax.plot(f, x_range=(0, 2), samples=801, color=BLUE, key="plot")
    if name == "resource_lines":
        pts = np.array([np.asarray(ax.c2p(float(x), f(float(x))), dtype=float)[:2] for x in np.linspace(0, 2, 801)])
        th = current_theme()
        node = CorePath(np.array([0] + [1] * 800, dtype=np.uint8), pts.reshape(-1), key="plot", join=th.line_join, cap=th.line_cap, miter_limit=th.miter_limit)
        for prop in ("stroke_color", "stroke_width", "stroke_opacity", "fill_color", "fill_opacity"):
            setattr(node, prop, g.node.base(prop))
        m = Mobject(node)
        m._reveal = types.MethodType(VMobject._reveal, m)
        m._has_own_points = lambda: True
        g = m
    s.timeline = Create(g, key="reveal")
    return s

ARMS = ("sampled", "resource_lines")
def keys(p, steps, frames, capture=False):
    env = dict(os.environ, PALLADION_SELF_CHECK="0")
    t = time.perf_counter()
    r = subprocess.run([PLD, "keys", str(p), "--steps", str(steps), "--frames", frames], check=True, env=env, stdout=subprocess.PIPE if capture else subprocess.DEVNULL)
    return r.stdout if capture else time.perf_counter() - t

built = {}
with using_measure_provider(RecordedBoxes(default=(-0.3, -0.35, 0.3, 0.35))):
    for a in ARMS:
        w, p = OUT / f"{a}.wire", OUT / f"{a}.pldn"
        w.write_bytes(arm(a).to_wire()); subprocess.run([PLD, "build", str(w), "-o", str(p)], check=True, capture_output=True)
        n = len(keys(p, 1, "0:100000", True).splitlines()) if False else len(subprocess.run([PLD, "keys", str(p)], check=True, capture_output=True, text=True).stdout.splitlines())
        mid = json.loads(subprocess.run([PLD, "evaluate", str(p), "--frames", f"{n // 2}:{n // 2 + 1}"], check=True, capture_output=True, text=True).stdout.splitlines()[0])
        geo = [x["geometry"] for x in mid["nodes"].values() if x["geometry"].get("kind") == "Path"]
        built[a] = (p, n)
        print(json.dumps({"arm": a, "frames": n, "middle_frame_points": [len(g_["points"]) // 2 for g_ in geo], "middle_points_sha": [hash(tuple(g_["points"])) for g_ in geo]}), flush=True)
for steps in (1, 8):
    one, many = ({a: [] for a in ARMS} for _ in range(2))
    for _ in range(RUNS):
        for a in ARMS:
            p, n = built[a]
            one[a].append(keys(p, steps, "0:1")); many[a].append(keys(p, steps, f"0:{n}"))
    for a in ARMS:
        F = built[a][1] - 1
        print(json.dumps({"arm": a, "steps": steps, "frames": F, "per_frame_ms": round((statistics.median(many[a]) - statistics.median(one[a])) / F * 1000, 4),
                          "per_run_ms": [round((m - o) / F * 1000, 4) for o, m in zip(one[a], many[a])], "loadavg": os.getloadavg()[0]}), flush=True)
print(json.dumps({"lock": os.environ.get("PALLADION_MEASURE_LOCK_FILE"), "loadavg": os.getloadavg()}))

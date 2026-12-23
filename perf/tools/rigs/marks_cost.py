"""What a drawing bent by named marks costs: `--points` in paths of 100, `--marks` moving marks. `--how sum` writes each
path as the outline's own columns and a 32-bit matrix of weights (core `LinearPath`); `--how points` each point as an
expression, a constant weight for every mark times the mark's place, summed."""
import argparse
import json
import subprocess
import time
from pathlib import Path

import numpy as np

from palladion.core import ExprPath, LinearPath, Scene, Tracker
from palladion.core.linear import AT_REST
from palladion.ir import schema_fb as fb

ap = argparse.ArgumentParser()
ap.add_argument("--bin", type=Path, required=True), ap.add_argument("--out", type=Path, required=True)
ap.add_argument("--points", type=int, default=2000), ap.add_argument("--marks", type=int, default=30)
ap.add_argument("--how", choices=("sum", "points"), default="sum")
a = ap.parse_args()
a.out.mkdir(parents=True, exist_ok=True)
rng, clock, V = np.random.default_rng(1), time.perf_counter, fb.PathVerb
t = clock()
s = Scene(fps=24)
beat = s.beat(5.0, label="b")
s.timeline = beat
marks = []
for i in range(a.marks):
    m = Tracker(key=f"m{i}")
    m.tween("value", to=tuple(rng.uniform(-1, 1, 2)), during=beat)
    marks.append((m.read("value"), m.read("value", 1)))
    s.add(m)
for k in range(a.points // 100):
    W = rng.normal(0, .2, (100, a.marks))
    verbs = [V.MoveTo] + [V.CubicTo] * 33
    if a.how == "sum":
        n = LinearPath(verbs, [(rng.normal(0, 3, (100, 2)), AT_REST), (W.astype(np.float32), marks)], key=f"p{k}")
    else:
        n = ExprPath(verbs, [tuple(sum(float(w) * m[c] for w, m in zip(row, marks)) for c in (0, 1)) for row in W], key=f"p{k}")
    n.fill_opacity = 1.0
    s.add(n)
T = {"how": a.how, "points": a.points, "marks": a.marks, "script": clock() - t}
t = clock()
wire = s.to_wire()
(a.out / "m.wire").write_bytes(wire)
T |= {"wire": clock() - t, "wire_mb": len(wire) / 1e6}
t = clock()
r = subprocess.run([a.bin / "pld-ir", "build", a.out / "m.wire", "-o", a.out / "m.pldn"], capture_output=True, text=True)
T["build"] = clock() - t
if r.returncode:
    raise SystemExit(r.stderr[:2000])
r = subprocess.run([a.bin / "pld-scene", "cost", a.out / "m.pldn"], capture_output=True, text=True).stdout
T["describe_ms"] = json.loads([x for x in r.splitlines() if x.startswith('{"package"')][0])["ms_per_frame"]["n1_after_first"]
t = clock()
M, X = rng.normal(size=(a.points, a.marks)), rng.normal(size=(a.marks, 2))
for _ in range(200):
    M @ X
T["numpy_product_ms"] = (clock() - t) * 5
print(json.dumps({k: v if isinstance(v, str) else round(v, 3) for k, v in T.items()}))

"""What a drawing bent by named marks costs on today's core, each point an expression: a constant weight for every mark
times the mark's place, summed. `--points` in paths of 100, `--marks` moving marks."""
import argparse
import json
import subprocess
import time
from pathlib import Path

import numpy as np

from palladion.core import ExprPath, Scene, Tracker
from palladion.ir import schema_fb as fb

ap = argparse.ArgumentParser()
ap.add_argument("--bin", type=Path, required=True), ap.add_argument("--out", type=Path, required=True)
ap.add_argument("--points", type=int, default=2000), ap.add_argument("--marks", type=int, default=30)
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
    pts = [tuple(sum(float(w) * m[c] for w, m in zip(row, marks)) for c in (0, 1)) for row in W]
    n = ExprPath([V.MoveTo] + [V.CubicTo] * 33, pts, key=f"p{k}")
    n.fill_opacity = 1.0
    s.add(n)
T = {"points": a.points, "marks": a.marks, "script": clock() - t}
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
print(json.dumps({k: round(v, 3) for k, v in T.items()}))

"""What frame-by-frame drawing costs on today's core: a character of `--paths` shapes drawn anew every `--held` frames."""
import argparse
import json
import subprocess
import time
from pathlib import Path

import numpy as np

from character_cost import blob, with_
from palladion.core import Group, Scene
from palladion.core import Path as Shape

ap = argparse.ArgumentParser()
ap.add_argument("--pld-ir", required=True), ap.add_argument("--pld-scene", required=True), ap.add_argument("--out", type=Path, required=True)
ap.add_argument("--seconds", type=int, default=20), ap.add_argument("--paths", type=int, default=40), ap.add_argument("--held", type=int, default=2)
a = ap.parse_args()
a.out.mkdir(parents=True, exist_ok=True)
t, rng = time.perf_counter(), np.random.default_rng(1)
s = Scene(fps=24)
beats = [s.beat(a.held / 24, label=f"d{i}") for i in range(a.seconds * 24 // a.held)]
s.timeline = s.seq(*beats)
for i, b in enumerate(beats):
    g = with_(Group(key=f"drawing{i}"), visible=0.0)
    g.follow("visible", lambda _: 1.0, during=b, release=True)
    for j in range(a.paths):
        v, p = blob(24, .3, .2, rng)
        g.add(with_(Shape(v, p + rng.uniform(-2, 2, 2), key=f"p{j}"), fill_color=tuple(rng.uniform(0, 1, 3)), fill_opacity=1.0))
    s.add(g)
T = {"drawings": len(beats), "script": time.perf_counter() - t}
t = time.perf_counter()
(a.out / "d.wire").write_bytes(s.to_wire())
T["wire"], t = time.perf_counter() - t, time.perf_counter()
r = subprocess.run([a.pld_ir, "build", a.out / "d.wire", "-o", a.out / "d.pldn"], capture_output=True, text=True)
T["build"] = time.perf_counter() - t
if r.returncode:
    raise SystemExit(r.stderr[:2000])
T["mb"] = (a.out / "d.pldn").stat().st_size / 1e6
r = subprocess.run([a.pld_scene, "cost", a.out / "d.pldn"], capture_output=True, text=True).stdout
T["describe_ms"] = json.loads([x for x in r.splitlines() if x.startswith('{"package"')][0])["ms_per_frame"]
print(json.dumps(T))

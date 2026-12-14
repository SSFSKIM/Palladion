"""Head B, golden v7_reveal's Uncreate and flash rows through the engine (palladion-cpu, the head's release build at
b1e22bf32): each drawn end against the release's input, in x units and as a distance in scene units to the curve's
point there (and in px at 1920 x 1080, 135 px a unit). Its output is out/v7_reveal_rows_engine.txt.
    cd python && python3 v7_reveal_rows_engine.py"""
import base64
import json
import struct
import subprocess
import tempfile

import numpy as np
from palladion import rate as R
from palladion.animation import ShowPassingFlash, Uncreate
from palladion.mobject import RecordedBoxes, using_measure_provider
from palladion.plot import Axes
from palladion.timeline import Scene, Sequential

EXE = "../build/release/cpp/ir/pld-ir"
doc = json.load(open("../tests/parity/goldens/v7_reveal.json"))


def dec(v):
    return np.frombuffer(base64.b64decode(v["f64le"]), "<f8")


def num(v):
    return struct.unpack(">f", bytes.fromhex(v.removeprefix("f32:")))[0] if isinstance(v, str) else float(v)


def strokes(snap):
    found = []

    def walk(v):
        if isinstance(v, dict):
            if v.get("_type") == "Draw2D" and v.get("stroke"):
                path = (v.get("geometry") or {}).get("value") or {}
                found.append(np.array([(num(q["x"]), num(q["y"])) for q in path["points"]]))
                return
            for x in v.values():
                walk(x)
        elif isinstance(v, list):
            for x in v:
                walk(x)

    walk(snap)
    return found


print("case | frame | end | release x | engine x | dx (x units) | distance to the release point on the curve "
      "(scene units) | px at 1920x1080")
for case in doc["cases"]:
    if "animation" not in case:
        continue
    lo, hi = case["x_range"]
    d, ax = tempfile.mkdtemp(), Axes(key="axes")
    with using_measure_provider(RecordedBoxes(default=(-0.3, -0.35, 0.3, 0.35))):
        s = Scene(fps=60)
        g = ax.plot(np.sin, x_range=(lo, hi))
        s.add(g)
        s.timeline = Sequential(Uncreate(g, rate_func=R.linear, run_time=1.0) if case["animation"] == "Uncreate"
                                else ShowPassingFlash(g, time_width=0.4, rate_func=R.linear, run_time=1.0))
        open(f"{d}/s.wire", "wb").write(s.to_wire())
    subprocess.run([EXE, "build", f"{d}/s.wire", "-o", f"{d}/s.pldn"], check=True, capture_output=True)
    for a, x0, x1 in zip(dec(case["proportions"]), dec(case["start_x"]), dec(case["end_x"])):
        f = round(a * 60)
        if f == 60:
            continue
        snap = subprocess.run([EXE, "snapshot", f"{d}/s.pldn", "--frame", str(f)], capture_output=True, text=True)
        pts = strokes(json.loads(snap.stdout))[0]
        for got, x, which in ((pts[0], x0, "start"), (pts[-1], x1, "end")):
            gx = ax.p2c(np.array([*got, 0.0]))[0]
            dist = float(np.linalg.norm(got - ax.c2p(x, np.sin(x))[:2]))
            print(f"{case['name']} | {f} | {which} | {x:.9f} | {gx:.9f} | {gx - x:.3g} | {dist:.3g} | {dist * 135:.3g}")

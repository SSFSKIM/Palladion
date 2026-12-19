# Our half of ce_offscreen_rows.py: a plot that follows a tracker, the tracker moved while the
# plot is off screen (never added / faded out), then Create or FadeIn of it, on Manim's frame
# clock, built by pld-ir; which function the drawn stroke follows mid play, at the play's last
# frame and a frame after (one-sided Hausdorff, in pixels at 1080p, to the a=1 and a=2 curves).
# argv: pld-ir, work dir.
import json
import subprocess
import sys
from pathlib import Path

import numpy as np

sys.path.insert(0, "python")
sys.path.insert(0, str(Path(__file__).parent))
from snapdraw import strokes  # noqa: E402

from palladion import Create, FadeIn, FadeOut, Scene, Sequential, ValueTracker, Wait  # noqa: E402
from palladion.mobject import RecordedBoxes, using_measure_provider  # noqa: E402
from palladion.plot import Axes  # noqa: E402

exe, work = sys.argv[1], Path(sys.argv[2])
work.mkdir(parents=True, exist_ok=True)
PX = 8.0 / 1080


def build(kind):
    with using_measure_provider(RecordedBoxes(default=(-0.3, -0.35, 0.3, 0.35))):
        ax, a = Axes(), ValueTracker(1.0)
        g = ax.plot(lambda x: a.get_value() * x ** 2 / 4, x_range=(-2, 2), key="g")
        curves = {k: np.array([ax.c2p(x, k * x * x / 4)[:2] for x in np.linspace(-2, 2, 801)]) for k in (1.0, 2.0)}
        s = Scene(fps=30, frame_clock="manim")
        s.add(a)
        if kind == "never_added_create":
            body = [a.animate.set_value(2.0), Create(g)]
        elif kind == "never_added_fadein":
            body = [a.animate.set_value(2.0), FadeIn(g)]
        else:
            s.add(g)
            body = [FadeOut(g), a.animate.set_value(2.0), FadeIn(g)]
        s.timeline = Sequential(*body, Wait(2 / 30))
        return s.to_wire(), curves, len(body)


def to_curve(pts, curve):
    d = np.sqrt(((pts[:, None, :] - curve[None, :, :]) ** 2).sum(-1)).min(1)
    return float(d.max() / PX)


report = {}
for kind in ("never_added_create", "never_added_fadein", "faded_out_fadein"):
    try:
        wire, curves, plays = build(kind)
    except Exception as e:  # a refusal is a result too
        report[kind] = f"refused: {type(e).__name__}: {str(e)[:300]}"
        continue
    (work / "s.wire").write_bytes(wire)
    b = subprocess.run([exe, "build", str(work / "s.wire"), "-o", str(work / "s.pldn")], capture_output=True, text=True)
    if b.returncode:
        report[kind] = f"build failed: {b.stderr[:300]}"
        continue
    last = plays * 30  # each play is 1 s at 30 fps; the introducing play is the last
    rows = {}
    for label, k in (("mid play", last - 15), ("last play frame", last - 1), ("a frame after", last + 1)):
        out = subprocess.run([exe, "snapshot", str(work / "s.pldn"), "--frame", str(k)], capture_output=True, text=True)
        paths = strokes(json.loads(out.stdout)) if out.returncode == 0 else []
        paths = [p for p in paths if len(p) > 50]
        if not paths:
            rows[label] = "no plot stroke"
            continue
        p = max(paths, key=len)
        rows[label] = {f"px to a={k:g}": round(to_curve(p[::4], c), 2) for k, c in curves.items()}
    report[kind] = rows
for k, v in report.items():
    print(k, v)

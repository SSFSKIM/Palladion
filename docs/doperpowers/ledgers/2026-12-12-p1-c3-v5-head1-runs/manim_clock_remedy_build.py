"""This build: the manim-clock refusal's remedy applied as worded, on the scene of
updater_manim_clock.py's third case (the release).

The scene, Scene(fps=10, frame_clock="manim"): a Dot d whose updater, attached by a call
before the timeline, shifts it 4 units/s; Sequential(Wait(0.5, frozen_frame=False),
Wait(0.5, frozen_frame=False)). Under Manim's frame clock the updater is refused, and the
refusal's remedy names both steps: build without frame_clock='manim', and drop
frozen_frame=... from each Wait (the default clock refuses that argument). Printed: the
refusal's text; then the scene as the remedy words it, Scene(fps=10),
Sequential(Wait(0.5), Wait(0.5)): whether it builds, the step clips written, and with a
pld-ir, d's x per frame against the release's (updater_manim_clock.out, its third line).
The remedy works around this build's limit and does not draw the release's frames: the
default clock writes no zero step at the second wait's entry, where the release holds d at
1.6 for t 0.4 and 0.5, so d is expected a step ahead of the release from frame 5 on; the
.out, once a pld-ir evaluates it, shows the frames that differ.

Run on a Linux host from the checkout's root, under tools/env:
PALLADION_PLD_IR=<pld-ir> tools/env python3 <this file> > manim_clock_remedy_build.out

manim_clock_remedy_build.out: not yet run (needs a pld-ir; pending on palladion-cpu)."""
import json
import os
import subprocess
import tempfile
from pathlib import Path

from palladion import timeline as TL
from palladion.animation.tests.test_updater_emit import dot, mover
from palladion.animation.updaters import UpdaterRefused
from palladion.core import nodes as N

PLD_IR = os.environ.get("PALLADION_PLD_IR")


def release():
    """The release's x per frame for the third case of updater_manim_clock.out, or None."""
    path = Path(__file__).with_name("updater_manim_clock.out")
    if not path.is_file():
        return None
    for line in path.read_text().splitlines():
        if line.startswith("attached by a call, frozen_frame=False: "):
            return [float(part.rsplit("x ", 1)[1]) for part in line.split(": ", 1)[1].split("; ")]
    return None


def make(remedied):
    d = dot("d")
    d.add_updater(mover())
    s = TL.Scene(fps=10) if remedied else TL.Scene(fps=10, frame_clock="manim")
    s.add(d)
    kw = {} if remedied else {"frozen_frame": False}
    s.timeline = TL.Sequential(TL.Wait(0.5, **kw), TL.Wait(0.5, **kw))
    return s


def evaluate(wire, key):
    with tempfile.TemporaryDirectory() as d:
        w, p = Path(d) / "s.wire", Path(d) / "s.pldn"
        w.write_bytes(wire)
        r = subprocess.run([PLD_IR, "build", str(w), "-o", str(p)], capture_output=True, text=True)
        if r.returncode:
            return f"pld-ir build failed: {r.stderr.strip()}"
        dump = json.loads(subprocess.run([PLD_IR, "dump", str(p)], capture_output=True, text=True, check=True).stdout)
        ev = subprocess.run([PLD_IR, "evaluate", str(p)], capture_output=True, text=True, check=True).stdout
    i = {n["key"]: str(n["id"]) for n in dump["composition"]["nodes"] if "key" in n}[key]
    return [round(float.fromhex(json.loads(line)["nodes"][i]["properties"]["translation"][0]), 3)
            for line in ev.splitlines()]


print("1. under frame_clock='manim', each Wait written frozen_frame=False")
try:
    make(False).to_wire()
    print("  builds (expected a refusal)")
except UpdaterRefused as err:
    print(f"  refused: {err}")

print("2. the remedy as worded: Scene(fps=10), Sequential(Wait(0.5), Wait(0.5))")
steps = []
real = N.Node.step


def step(self, prop, fn, **kw):
    steps.append((getattr(self, "key", None), prop))
    return real(self, prop, fn, **kw)


N.Node.step = step
try:
    wire = make(True).to_wire()
finally:
    N.Node.step = real
print(f"  builds; step clips {steps}")
if not PLD_IR:
    print("  (no PALLADION_PLD_IR: not evaluated)")
else:
    xs, rel = evaluate(wire, "d"), release()
    print(f"  x per frame {xs}")
    if rel is not None and isinstance(xs, list):
        print(f"  the release's x per frame {rel}")
        print(f"  frames that differ: {[k for k, (a, b) in enumerate(zip(xs, rel)) if abs(a - b) > 1e-9] or 'none'}")

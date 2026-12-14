"""This build: the four forms the updater admission builds, as the compile at this checkout
builds them; the companion of admitted.py (the release), whose scenes it writes in the SDK
(Scene(fps=10), the default clock):
  (follower)  x.add_updater(lambda m: m.next_to(y, UP))
              timeline = Sequential(y.animate.shift(RIGHT), Wait(0.5))
  (step)      x.add_updater(lambda m, dt: m.shift(RIGHT * dt)), the same timeline
  (counter)   t.add_updater(lambda m, dt: m.increment_value(dt))
              timeline = Sequential(Wait(1), Wait(0.5))
  (copy)      m.add_updater(lambda v: v.set_value(t.get_value()))
              timeline = Sequential(t.animate.set_value(3.0), Wait(0.5))

Per case: the refusal it raises, or that it builds; where it builds, the values per frame
from `pld-ir evaluate` (a dot's centre x is its evaluated translation plus its offset between
centre and translation at the compile). Where the release's rows (admitted.out, beside this
file) are found, each built frame k is set against the release's frame at k / 10 s: "=" where
both values agree as printed (four decimals), else the release's, and a case ends with the
frames that differ.

What the .out shows, against the release: every case builds; (copy) matches every frame;
(follower) matches from frame 1, frame 0 the first write shown one frame after the
attachment; (step) and (counter) match through frame 9 and from frame 10 are one step
ahead, Manim's zero step at the wait's entry. Both are the module's named differences
(`palladion.animation.updaters`).

Run on a Linux host from the checkout's root, under tools/env, with a pld-ir built:
PALLADION_PLD_IR=<pld-ir> tools/env python3 <this file> > admitted_build.out
V3's scene-list read is used where the compile has it, else the tests' double of it for a
plain timeline (`updater_seams.on_lists_as_v3`), as the emitter's tests do.

admitted_build.out: run at f4f7871ce (the admission) on palladion-cpu, with that checkout's
existing build/release pld-ir (nothing built for the run); admitted.out by the pinned
release on the MacBook."""
import json
import os
import subprocess
import sys
import tempfile
from pathlib import Path

from palladion import Dot, ValueTracker
from palladion.animation import updaters as U
from palladion.animation.tests.updater_seams import on_lists_as_v3
from palladion.theme import constants as C
from palladion.timeline import Scene, Sequential, Wait
from palladion.timeline import compile as K

PLD_IR = os.environ.get("PALLADION_PLD_IR")
FPS = 10
if not hasattr(K.Compiler, "on_lists"):
    U.on_lists = on_lists_as_v3

TITLES = {
    "follower": "m.next_to(y, UP) on x, y.animate.shift(RIGHT), a wait of 0.5 s",
    "step": "m.shift(RIGHT * dt) on x, y.animate.shift(RIGHT), a wait of 0.5 s",
    "counter": "m.increment_value(dt) on t, waits of 1 s and 0.5 s",
    "copy": "v.set_value(t.get_value()) on m, t.animate.set_value(3.0), a wait of 0.5 s",
}


def keyed(h, key):
    h.node.key = key
    return h


def make(case):
    s = Scene(fps=FPS)
    if case in ("follower", "step"):
        x, y = keyed(Dot(), "x"), keyed(Dot((-2.0, -1.0, 0.0)), "y")
        if case == "follower":
            x.add_updater(lambda m: m.next_to(y, C.UP))
        else:
            x.add_updater(lambda m, dt: m.shift(C.RIGHT * dt))
        s.add(x, y)
        s.timeline = Sequential(y.animate.shift(C.RIGHT), Wait(0.5))
        off = {k: h.get_x() - float(h.node.base("translation")[0]) for k, h in (("x", x), ("y", y))}
        return s, (("x", "translation", "x.x"), ("y", "translation", "y.x")), off
    m, t = keyed(ValueTracker(0.0), "m"), keyed(ValueTracker(0.0), "t")
    if case == "counter":
        t.add_updater(lambda v, dt: v.increment_value(dt))
        s.timeline = Sequential(Wait(1), Wait(0.5))
    else:
        m.add_updater(lambda v: v.set_value(t.get_value()))
        s.timeline = Sequential(t.animate.set_value(3.0), Wait(0.5))
    s.add(m, t)
    return s, (("m", "value", "m"), ("t", "value", "t")), {"m": 0.0, "t": 0.0}


def release_rows():
    """The release's rows per case from admitted.out beside this file: {case: {frame: (a, b)}}."""
    out, case = {}, None
    path = Path(__file__).with_name("admitted.out")
    if not path.is_file():
        return out
    for line in path.read_text().splitlines():
        if line.startswith("("):
            case = line[1:line.index(")")]
            out[case] = {}
        elif line.strip().startswith("t ") and case is not None:
            t, rest = line.strip()[2:].split(":", 1)
            parts = rest.split()
            out[case][round(float(t) * FPS)] = (float(parts[1]), float(parts[3]))
    return out


RELEASE = release_rows()


def num(v):
    return float(v) if isinstance(v, (int, float)) else float.fromhex(v)


def build(case):
    s, cols, off = make(case)
    try:
        wire = s.to_wire()
    except Exception as x:
        print(f"  refused ({type(x).__name__}): {x}")
        return
    print("  builds")
    if not PLD_IR:
        print("    (no PALLADION_PLD_IR: not evaluated)")
        return
    with tempfile.TemporaryDirectory() as d:
        w, p = Path(d) / "s.wire", Path(d) / "s.pldn"
        w.write_bytes(wire)
        r = subprocess.run([PLD_IR, "build", str(w), "-o", str(p)], capture_output=True, text=True)
        if r.returncode:
            print(f"    pld-ir build failed: {r.stderr.strip()}")
            return
        dump = json.loads(subprocess.run([PLD_IR, "dump", str(p)], capture_output=True, text=True, check=True).stdout)
        ev = subprocess.run([PLD_IR, "evaluate", str(p)], capture_output=True, text=True, check=True).stdout
    ids = {n["key"]: str(n["id"]) for n in dump["composition"]["nodes"] if "key" in n}
    rel, differ = RELEASE.get(case), []
    for k, line in enumerate(ev.splitlines()):
        f = json.loads(line)["nodes"]
        a, b = (num(f[ids[key]]["properties"][prop][0]) + off[key] for key, prop, _ in cols)
        cmp = ""
        if rel is not None:
            r = rel.get(k)
            if r is None:
                cmp = "  (no release frame)"
            elif (f"{r[0]:.4f}", f"{r[1]:.4f}") == (f"{a:.4f}", f"{b:.4f}"):
                cmp = "  ="
            else:
                cmp = f"  release {cols[0][2]} {r[0]:.4f}  {cols[1][2]} {r[1]:.4f}"
                differ.append(k)
        print(f"    frame {k} (t {k / FPS:.1f}): {cols[0][2]} {a:.4f}  {cols[1][2]} {b:.4f}{cmp}")
    if rel is not None:
        print(f"    frames that differ from the release: {differ or 'none'}")


for case in sys.argv[1:] or list(TITLES):
    print(f"({case}) {TITLES[case]}:")
    build(case)

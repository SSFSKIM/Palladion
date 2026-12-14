"""This build: feedback across one object's updaters, each stateless alone, as the compile at
this checkout builds it; the companion of feedback.py (the release), whose scene it writes in
the SDK (Scene(fps=10), the default clock):
  d = Dot() with stroke opacity 1, not added before the timeline
  d.add_updater(lambda m: m.set_fill(opacity=m.get_stroke_opacity() / 2))
  d.add_updater(lambda m: m.set_stroke(opacity=m.get_fill_opacity()))
  timeline = Sequential(Wait(1), Add(d, run_time=1))
and (single), one updater halving the stroke alone, the same scene:
  d.add_updater(lambda m: m.set_stroke(opacity=m.get_stroke_opacity() / 2))

Per case, the refusal it raises, or that it builds; where it builds, d's fill and stroke opacity per
frame from `pld-ir evaluate`, each frame k set against the release's frame at k / 10 s
(feedback.out, beside this file): "=" where both agree as printed (six decimals), else the
release's, ending with the frames that differ.

What the .out shows, against the release: both cases build and match through frame 9 (no
call while d is off the lists); from frame 10, d's entry, each is one halving behind the
release, the pair exactly as the single updater: Manim calls d's list on the play's first
frame, and this build shows a window's first step one frame after its start, the module's
named first-write difference (`palladion.animation.updaters`). Before the composed read
(4cd21de9f's parent), the pair was stepped from the scene's start, halving from frame 1.

feedback_build.out: run at 4cd21de9f on palladion-cpu with that checkout's existing
build/release pld-ir; feedback.out by the pinned release on a macOS machine.

Run on a Linux host from the checkout's root, under tools/env, with a pld-ir built:
PALLADION_PLD_IR=<pld-ir> tools/env python3 <this file> > feedback_build.out"""
import json
import os
import subprocess
import tempfile
from pathlib import Path

from palladion import Add, Dot
from palladion.timeline import Scene, Sequential, Wait

PLD_IR = os.environ.get("PALLADION_PLD_IR")
FPS = 10


def release_rows():
    """{case: {frame: (fill, stroke)}} from feedback.out beside this file."""
    out, case = {}, None
    path = Path(__file__).with_name("feedback.out")
    if path.is_file():
        for line in path.read_text().splitlines():
            if line.startswith("("):
                case = line[1:line.index(")")]
                out[case] = {}
            elif line.strip().startswith("t ") and case is not None:
                t, rest = line.strip()[2:].split(":", 1)
                p = rest.split()
                out[case][round(float(t) * FPS)] = (float(p[3]), float(p[5]))
    return out


def num(v):
    return float(v) if isinstance(v, (int, float)) else float.fromhex(v)


RELEASE = release_rows()


def build(case):
    d = Dot().set_stroke(opacity=1)
    d.node.key = "d"
    if case == "feedback":
        d.add_updater(lambda m: m.set_fill(opacity=m.get_stroke_opacity() / 2))
        d.add_updater(lambda m: m.set_stroke(opacity=m.get_fill_opacity()))
    else:
        d.add_updater(lambda m: m.set_stroke(opacity=m.get_stroke_opacity() / 2))
    s = Scene(fps=FPS)
    s.timeline = Sequential(Wait(1), Add(d, run_time=1))
    print(f"({case}) Sequential(Wait(1), Add(d, run_time=1)):")
    try:
        wire = s.to_wire()
    except Exception as x:
        print(f"  refused ({type(x).__name__}): {x}")
        return
    print("  builds")
    if not PLD_IR:
        print("    (no PALLADION_PLD_IR: not evaluated)")
        return
    with tempfile.TemporaryDirectory() as tmp:
        w, p = Path(tmp) / "s.wire", Path(tmp) / "s.pldn"
        w.write_bytes(wire)
        r = subprocess.run([PLD_IR, "build", str(w), "-o", str(p)], capture_output=True, text=True)
        if r.returncode:
            print(f"    pld-ir build failed: {r.stderr.strip()}")
            return
        dump = json.loads(subprocess.run([PLD_IR, "dump", str(p)], capture_output=True, text=True, check=True).stdout)
        ev = subprocess.run([PLD_IR, "evaluate", str(p)], capture_output=True, text=True, check=True).stdout
    nid = next(str(n["id"]) for n in dump["composition"]["nodes"] if n.get("key") == "d")
    rel, differ = RELEASE.get(case, {}), []
    for k, line in enumerate(ev.splitlines()):
        props = json.loads(line)["nodes"][nid]["properties"]
        f, st = num(props["fill_opacity"][0]), num(props["stroke_opacity"][0])
        r = rel.get(k)
        if r is None:
            cmp = "  (no release frame)"
        elif (f"{r[0]:.6f}", f"{r[1]:.6f}") == (f"{f:.6f}", f"{st:.6f}"):
            cmp = "  ="
        else:
            cmp = f"  release fill {r[0]:.6f}  stroke {r[1]:.6f}"
            differ.append(k)
        print(f"    frame {k} (t {k / FPS:.1f}): fill {f:.6f}  stroke {st:.6f}{cmp}")
    print(f"    frames that differ from the release: {differ or 'none'}")


for case in ("feedback", "single"):
    build(case)

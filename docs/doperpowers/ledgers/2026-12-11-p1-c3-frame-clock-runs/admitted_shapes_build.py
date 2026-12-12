"""admitted_shapes.py's blocks built by this branch under frame_clock="manim" (each scene made from its block's
spec by test_frame_clock.py's `_admitted_scene`), each frame of the built package read (tests/parity/evaluated.py)
and set against admitted_shapes.out: per block, the built package's solved marker start and root end
(`pld-ir dump`, `baked.solved`) and "matches" (everything drawn but the marker, on every frame of the play: its centre and opacity within 2e-5,
but a partial stroke of one of the four composites, whose centre is within half its stroke's width plus 2e-5,
`_admitted_stroke`; with the largest differences met), or the frames that differ, or the refusal.
Run from the repository's root with the repository's Python and a built pld-ir:
PALLADION_PLD_IR=build/release/cpp/ir/pld-ir python -B docs/doperpowers/ledgers/2026-12-11-p1-c3-frame-clock-runs/admitted_shapes_build.py"""
import json, os, subprocess, sys, tempfile
from pathlib import Path
sys.path.insert(0, str(Path.cwd() / "python"))
from palladion.timeline.tests import test_frame_clock as F

exe = os.environ["PALLADION_PLD_IR"]
for name, (spec, (start, end), rows) in F._admitted_blocks().items():
    try:
        scene = F._admitted_scene(spec)
        wire = scene.to_wire()
    except Exception as e:
        msg = str(e).replace(str(Path.cwd()) + "/", "")  # sites relative to the checkout, as in the repository
        print(f"{name}: refused: {type(e).__name__}: {msg[:300]}")
        continue
    d = Path(tempfile.mkdtemp())
    (d / "s.wire").write_bytes(wire)
    subprocess.run([exe, "build", str(d / "s.wire"), "-o", str(d / "s.pldn")], check=True, capture_output=True)
    pkg = json.loads(subprocess.run([exe, "dump", str(d / "s.pldn")], capture_output=True, text=True, check=True).stdout)
    solved = pkg["baked"]["solved"]
    got = (max(solved[c["interval"]]["start"] for t in pkg["composition"]["tracks"] for c in t["clips"]),
           max(e["end"] for e in solved))
    bad, dc, do = F._admitted_diff(exe, d / "s.pldn", rows, F._admitted_stroke(scene))
    head = f"{name}: marker start {got[0]}, root end {got[1]}" + ("" if got == (start, end) else
                                                                    f" (the release's {start}, {end})")
    print(head + (f": matches (largest differences: centre {dc:.1e}, opacity {do:.1e})" if not bad else
                  f": differs on {len(bad)} frames, first " +
                  "; ".join(f"{k}: built {g}, release {w}" for k, g, w in bad[:2])))

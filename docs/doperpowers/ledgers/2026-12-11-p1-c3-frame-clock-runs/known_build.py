"""Section 10's known differences, this build's side on both clocks: each scene built by this branch on the
default clock and under frame_clock="manim", each frame read from the built package (tests/parity/evaluated.py:
the red draws, their ink box and opacity), or the refusal. The release's frames: absent_writer.out (the first
two) and handoff_restore.out (the third). 10 fps; a is a red square of side 1 at (0, 0); a green marker plays
0.1 s after the play.
Run from the repository's root with the repository's Python and a built pld-ir:
PALLADION_PLD_IR=build/release/cpp/ir/pld-ir python -B docs/doperpowers/ledgers/2026-12-11-p1-c3-frame-clock-runs/known_build.py"""
import os, subprocess, sys, tempfile
from pathlib import Path
import palladion as P
from palladion import timeline as TL
root = Path.cwd()
sys.path[:0] = [str(root / "tests" / "parity"), str(root / "tests" / "parity" / "scenes")]
import evaluated
exe = os.environ["PALLADION_PLD_IR"]
CASES = {
    "Succession(Wait(0.5), FadeOut(a)), a never added": (False, lambda a: P.Succession(TL.Wait(0.5), P.FadeOut(a)), 16),
    "Succession(Wait(0.5), Indicate(a)), a never added": (False, lambda a: P.Succession(TL.Wait(0.5), P.Indicate(a)), 16),
    "Succession(FadeOut(a, 0.5 s), Wait(0.5)), a on the scene": (True, lambda a: P.Succession(P.FadeOut(a, run_time=0.5),
                                                                                              TL.Wait(0.5)), 11),
}
for name, (added, make, frames) in CASES.items():
    for clock in ("exact", "manim"):
        s = TL.Scene(fps=10, frame_clock=clock)
        a = P.Square(side_length=1.0, color="#FF0000", fill_opacity=1.0, stroke_width=0.0)
        z = P.Square(side_length=0.5, color="#00FF00", fill_opacity=1.0, stroke_width=0.0).move_to([0.0, 3.0, 0.0])
        s.add(z, *((a,) if added else ()))
        s.timeline = TL.Sequential(make(a), z.animate(run_time=0.1).shift(P.UP))
        print(f"{name} [{clock}]")
        try:
            wire = s.to_wire()
        except Exception as e:
            print(f"  refused: {type(e).__name__}: {e}")
            continue
        with tempfile.TemporaryDirectory() as d:
            w = Path(d) / "s.wire"; w.write_bytes(wire)
            p = subprocess.run([exe, "build", str(w), "-o", str(Path(d) / "s.pldn")], capture_output=True, text=True)
            assert p.returncode == 0, p.stderr
            for k in range(frames):
                ds = [dd for dd in evaluated.draws(exe, Path(d) / "s.pldn", k) if dd["colour"] == "red"]
                print(f"  frame {k}: " + ("red none" if not ds else
                      f"red box {tuple(round(v, 6) for v in ds[0]['box'])} opacity {round(ds[0]['opacity'], 6)}"))

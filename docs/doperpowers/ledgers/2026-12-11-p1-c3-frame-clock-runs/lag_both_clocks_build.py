"""Lagged parts against the release, this build's side of the both-clock check (C3's ruling of 2026-12-12):
lag_both_clocks.py's four scenes built by this branch on the default clock and under frame_clock="manim",
each frame read from the built package (tests/parity/evaluated.py: per draw other than the green marker, its
ink box's centre and its opacity, sorted by y then x). The release's frames are lag_both_clocks.out.
Run from the repository's root with the repository's Python and a built pld-ir:
PALLADION_PLD_IR=build/release/cpp/ir/pld-ir python -B docs/doperpowers/ledgers/2026-12-11-p1-c3-frame-clock-runs/lag_both_clocks_build.py"""
import os, subprocess, sys, tempfile
from pathlib import Path
import palladion as P
from palladion import timeline as TL
root = Path.cwd()
sys.path[:0] = [str(root / "tests" / "parity"), str(root / "tests" / "parity" / "scenes")]
import evaluated
exe = os.environ["PALLADION_PLD_IR"]
f = lambda t: t * (2 - t)
R = "#FF0000"
sq = lambda x, y, op=1.0: P.Square(side_length=0.5, color=R, fill_opacity=op, stroke_width=0.0).move_to([float(x), float(y), 0.0])

def group():
    a, b, e, c, d = sq(-2, 0), sq(-1, 0), sq(0, 0), sq(1, 0), sq(2, 0, 0.4)
    return (a, b, e, c, d), P.AnimationGroup(P.FadeOut(a, b, e, lag_ratio=0.5), P.FadeOut(c, d, lag_ratio=0.5, rate_func=f))
def tfc():
    a, b, c, d = sq(0, 0), sq(0, 1), sq(2, 0), sq(2, 1)
    return (a, b), P.TransformFromCopy(P.VGroup(a, b), P.VGroup(c, d), lag_ratio=-0.5, rate_func=f)
def dashes():
    p = P.DashedVMobject(P.Line([-2.0, 0, 0], [2.0, 0, 0], color=R), num_dashes=8)
    q = P.DashedVMobject(P.Line([-2.0, 1, 0], [2.0, 1, 0], color=R), num_dashes=8)
    return (p, q), P.FadeOut(p, q, lag_ratio=-0.1, rate_func=f)
def lag_subalpha():
    a, b = sq(0, 0), sq(0, 1)
    return (a, b), P.FadeOut(a, b, run_time=0.5, lag_ratio=0.5, rate_func=f)

for name, make, frames in (("group", group, 11), ("tfc", tfc, 11), ("dashes", dashes, 11), ("lag_subalpha", lag_subalpha, 6)):
    for mode in ("exact", "manim"):
        added, x = make()
        s = TL.Scene(fps=10, frame_clock="exact" if mode == "exact" else "manim")
        z = P.Square(side_length=0.5, color="#00FF00", fill_opacity=1.0, stroke_width=0.0).move_to([0.0, 3.0, 0.0])
        s.add(z, *added)
        s.timeline = TL.Sequential(x, z.animate(run_time=0.1).shift(P.UP))
        print(f"{name} [{mode}]")
        try:
            wire = s.to_wire()
        except Exception as e:
            print(f"  refused: {type(e).__name__}: {str(e).split(' at ')[0]}")
            continue
        with tempfile.TemporaryDirectory() as d:
            w = Path(d) / "s.wire"; w.write_bytes(wire)
            p = subprocess.run([exe, "build", str(w), "-o", str(Path(d) / "s.pldn")], capture_output=True, text=True)
            if p.returncode:
                print("  build failed", p.stderr[:200]); continue
            for k in range(frames):
                ds = [dd for dd in evaluated.draws(exe, Path(d) / "s.pldn", k) if dd["box"] is not None and dd["colour"] != "green"]
                items = sorted((round((dd["box"][1] + dd["box"][3]) / 2, 3), round((dd["box"][0] + dd["box"][2]) / 2, 3), round(dd["opacity"], 3)) for dd in ds)
                print(f"  frame {k}: " + " ".join(f"(x {cx}, y {cy}, op {op})" for cy, cx, op in items))

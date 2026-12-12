"""Part 1 under Scene(frame_clock="manim") on gap_edges.py's R1 (the short later remover), at 10 fps:
FadeOut(a, run_time=0.5, rate_func=lambda t: t * (2 - t)) beside a 1 s Indicate of another object, then a 0.1 s
play of a third. Prints the build's outcome and, per frame 0..10, a's drawn opacity from the package's
evaluation (`pld-ir`, CPU: tests/parity's evaluated.draws), None where nothing of a is drawn. Frame 10 is N.
Run from the repository's root with PYTHONPATH=python and PALLADION_PLD_IR set."""
import os
import subprocess
import sys
import tempfile
from pathlib import Path

sys.path[:0] = ["tests/parity", "tests/parity/scenes"]
import evaluated  # noqa: E402
import palladion as P  # noqa: E402
from palladion import timeline as TL  # noqa: E402

exe = os.environ["PALLADION_PLD_IR"]
s = TL.Scene(fps=10, frame_clock="manim")
a = P.Square(side_length=0.5, color="#FF0000", fill_opacity=1, stroke_width=0)
w = P.Square(side_length=0.5, color="#0000FF", fill_opacity=1, stroke_width=0).move_to([0, 2, 0])
z = P.Square(side_length=0.5, color="#00FF00", fill_opacity=1, stroke_width=0).move_to([3, -2, 0])
s.add(a, w, z)
s.timeline = TL.Sequential(TL.Parallel(P.FadeOut(a, run_time=0.5, rate_func=lambda t: t * (2 - t)),
                                       P.Indicate(w, run_time=1.0)),
                           z.animate(run_time=0.1).shift(P.UP))
try:
    wire = s.to_wire()
except Exception as e:  # noqa: BLE001
    print(f"refused: {type(e).__name__}: {e}")
    sys.exit(0)
with tempfile.TemporaryDirectory() as d:
    wp, pk = Path(d) / "s.wire", Path(d) / "s.pldn"
    wp.write_bytes(wire)
    p = subprocess.run([exe, "build", str(wp), "-o", str(pk)], capture_output=True, text=True)
    if p.returncode:
        print(f"pld-ir build failed: {p.stderr.strip()}")
        sys.exit(0)
    out = []
    for k in range(11):
        red = [dd for dd in evaluated.draws(exe, pk, k) if dd["colour"] == "red" and dd["box"] is not None]
        out.append(round(red[0]["opacity"], 6) if red else None)
print(f"built; a's drawn opacity per frame 0..10: {out}")

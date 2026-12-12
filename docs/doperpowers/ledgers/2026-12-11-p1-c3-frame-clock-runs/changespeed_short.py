"""Part 1 (c3/frame-clock-p1) under Scene(frame_clock="manim"): a ChangeSpeed shorter than its play, the only
writer of its object, in V10's writers-golden construction (writers_edge.py's C2, smooth; C3, linear):
ChangeSpeed(sq.animate(run_time=0.35, rate_func=...).shift(RIGHT), speedinfo={0.5: 2}) beside a 1 s Wait, then a
0.1 s play of another object. Prints the build's outcome and, per frame 0..31, the square's centre x from the
package's evaluation (`pld-ir`, CPU: tests/parity's evaluated.draws). Frame 30 is the next play's first frame.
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
for name, rate in (("smooth (writers_edge C2)", P.smooth), ("linear (writers_edge C3)", P.linear)):
    s = TL.Scene(fps=30, frame_clock="manim")
    sq = P.Square(side_length=0.5, color="#FF0000", fill_opacity=1, stroke_width=0)
    z = P.Square(side_length=0.5, color="#0000FF", fill_opacity=1, stroke_width=0).move_to([0, -2, 0])
    s.add(sq, z)
    try:
        s.timeline = TL.Sequential(
            TL.Parallel(P.ChangeSpeed(sq.animate(run_time=0.35, rate_func=rate).shift(P.RIGHT), speedinfo={0.5: 2.0}),
                        TL.Wait(1.0)),
            z.animate(run_time=0.1).shift(P.UP))
        wire = s.to_wire()
    except Exception as e:  # noqa: BLE001
        print(f"{name}: refused: {type(e).__name__}: {e}")
        continue
    with tempfile.TemporaryDirectory() as d:
        w, pk = Path(d) / "s.wire", Path(d) / "s.pldn"
        w.write_bytes(wire)
        p = subprocess.run([exe, "build", str(w), "-o", str(pk)], capture_output=True, text=True)
        if p.returncode:
            print(f"{name}: pld-ir build failed: {p.stderr.strip()}")
            continue
        xs = []
        for k in range(32):
            red = [dd for dd in evaluated.draws(exe, pk, k) if dd["colour"] == "red" and dd["box"] is not None]
            xs.append(round((red[0]["box"][0] + red[0]["box"][2]) / 2, 6) if red else None)
    print(f"{name}: built; centre x per frame 0..31: {xs}")

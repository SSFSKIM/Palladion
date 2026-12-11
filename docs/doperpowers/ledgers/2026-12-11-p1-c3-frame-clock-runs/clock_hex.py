"""clock.py's play 0.5 s / wait 0.5 s / play 0.5 s scene (A_TimeStep) at 30 fps, rerun to record
Manim's own doubles: at every frame written, the dt the updater last received and the accumulated
dt, as float.hex. Writes clock_hex.out beside it (a summary, then one line per frame: k, child, dt,
accumulated) and prints the same. step_bake_test.cpp's StepBake.ManimFrameClockAcrossPlayWaitPlay
embeds the 45 accumulated values.

Run in the pinned release's venv (tests/parity/README.md), from this directory: python -I clock_hex.py"""
import math
import tempfile
from manim import Scene, Dot, Square, RIGHT, UP, tempconfig, __version__

FPS = 30
rows = []  # (k, child, last dt received, accumulated dt) at each frame written


class A_TimeStep(Scene):
    def construct(self):
        self.acc, self.child, self.dt = 0.0, -1, 0.0
        d = Dot(); s = Square()

        def tick(m, dt):
            self.dt = dt
            self.acc += dt
        d.add_updater(tick)
        self.add(d, s)
        self.child = 0; self.play(s.animate.shift(RIGHT), run_time=0.5)
        self.child = 1; self.wait(0.5)
        self.child = 2; self.play(s.animate.shift(UP), run_time=0.5)


with tempfile.TemporaryDirectory() as media, tempconfig({"frame_rate": FPS, "pixel_width": 160, "pixel_height": 90,
        "dry_run": True, "disable_caching": True, "media_dir": media, "verbosity": "ERROR", "progress_bar": "none"}):
    sc = A_TimeStep(); r = sc.renderer; orig = r.add_frame

    def add_frame(frame, num_frames=1):
        for _ in range(num_frames):
            rows.append((len(rows), sc.child, float(sc.dt), float(sc.acc)))
        return orig(frame, num_frames=num_frames)
    r.add_frame = add_frame
    sc.render()

T = 23520000 / 705600000  # the engine's period, FrameGrid::seconds of 23,520,000 Flicks
assert T == 1 / FPS
F = 23520000
form, const, a_form, a_const, q = [], [], 0.0, 0.0, 0
for k, i, d, m in rows:
    q = q + 1 if k and rows[k - 1][1] == i else 0
    if q:
        j = math.floor(((q * F) / 705600000) / T + 0.5)
        a_form += j * T - (j - 1) * T
        a_const += T
    form.append(a_form); const.append(a_const)
same_form = sum(a == row[3] for a, row in zip(form, rows))
diff_const = [k for k, (a, row) in enumerate(zip(const, rows)) if a != row[3]]
lines = [f"manim {__version__} fps {FPS}; frames {len(rows)}; child frames {[sum(1 for x in rows if x[1] == c) for c in range(3)]}",
         f"j T - (j - 1) T form: accumulated bit-equal to Manim's at {same_form} of {len(rows)} frames",
         f"constant-period sum: differs from Manim's at {len(diff_const)} of {len(rows)} frames: {diff_const}"]
with open("clock_hex.out", "w") as f:
    f.write("\n".join(lines) + "\n")
    for k, i, d, m in rows:
        f.write(f"{k} {i} {d.hex()} {m.hex()}\n")
print("\n".join(lines))
for k, i, d, m in rows:
    print(k, i, d.hex(), m.hex())

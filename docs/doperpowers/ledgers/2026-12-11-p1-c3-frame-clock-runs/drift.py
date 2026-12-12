"""How far Manim's accumulated dt drifts from the engine's sum of one frame period, over a long scene.

Manim (0.20.1) hands an updater dt = t - last_t over np.arange's times (Scene.update_to_time,
scene.py:1688; times from get_time_progression, scene.py:1088), restarting at 0 for each play and
wait; the engine adds the frame period F / 705600000 Flicks, the double nearest 1/30, once a frame
except on a child's first frame (the zero step). Both start from 0 and step on the same frames.

The bound checked: |manim_k - engine_k| <= u * T * K * (K + 2), K = k - i the number of nonzero
steps by absolute frame k in child i, u = 2**-53, T = the double nearest 1/fps. (Each sum's K roundings
are each at most u times a partial sum <= m*T: u*T*K(K+1)/2 per sum; within a child Manim's dts
telescope exactly to np.arange's last time, fl(m*T), at most u*m*T from m*T; summed over children, u*T*K.)

Run in the pinned release's venv (tests/parity/README.md), from this directory: python -I drift.py"""
import math
import tempfile
import numpy as np
from manim import Scene, Dot, Square, RIGHT, tempconfig

FPS = 30
CHILDREN = [("play", 0.5), ("wait", 0.5), ("play", 0.5), ("play", 200.0), ("wait", 100.05), ("play", 299.3)]
rows = []  # (absolute frame k, child i, accumulated dt as Manim's updater holds it at the frame's end)


class Drift(Scene):
    def construct(self):
        d, s = Dot(), Square()
        self.acc, self.child = 0.0, -1

        def tick(m, dt):
            self.acc += dt
        d.add_updater(tick)
        self.add(d, s)
        for i, (kind, r) in enumerate(CHILDREN):
            self.child = i
            if kind == "play":
                self.play(s.animate.shift(RIGHT * (1 if i % 2 else -1)), run_time=r)
            else:
                self.wait(r)


with tempfile.TemporaryDirectory() as media, tempconfig({"frame_rate": FPS, "pixel_width": 32, "pixel_height": 18,
        "dry_run": True, "disable_caching": True, "media_dir": media, "verbosity": "ERROR", "progress_bar": "none"}):
    sc = Drift(); r = sc.renderer; orig = r.add_frame

    def add_frame(frame, num_frames=1):
        for _ in range(num_frames):
            rows.append((len(rows), sc.child, sc.acc))
        return orig(frame, num_frames=num_frames)
    r.add_frame = add_frame
    sc.render()

T = 23520000 / 705600000          # the engine's period: FrameGrid::seconds(F), F = 23,520,000 Flicks at 30 fps
assert T == 1 / FPS
u = 2.0 ** -53
dts = sorted({float(b - a) for kind, rr in CHILDREN for a, b in zip(np.arange(0, rr, 1 / FPS)[:-1], np.arange(0, rr, 1 / FPS)[1:])})
print(f"frames {len(rows)}; children {[(k, rr, len(np.arange(0, rr, 1/FPS))) for k, rr in CHILDREN]}")
print(f"distinct nonzero dt Manim hands out here: {len(dts)}, from {dts[0].hex()} to {dts[-1].hex()}; the period {T.hex()}")
engine, worst, worst_ratio, equal, prev_child = 0.0, (0.0, 0), 0.0, 0, None
checkpoints = {44, 99, 999, 4999, 9999, 14999}
for k, i, m in rows:
    if prev_child is not None and i == prev_child:
        engine += T                  # a later frame of the child: one period
    prev_child = i                   # (a child's first frame: the zero step)
    K = k - i
    gap = abs(m - engine)
    equal += gap == 0
    bound = u * T * K * (K + 2)
    assert gap <= bound, (k, i, gap, bound)
    if gap > worst[0]:
        worst = (gap, k)
    if K:
        worst_ratio = max(worst_ratio, gap / bound)
    if k in checkpoints or k == len(rows) - 1:
        ulp = math.ulp(engine) if engine else 0.0
        print(f"  frame {k:5d} (K={K:5d}): manim {m.hex()} engine {engine.hex()} gap {gap:.3e}"
              f" = {gap/ulp if ulp else 0:.0f} ulp; bound {bound:.3e}")
print(f"bit-equal at {equal} of {len(rows)} frames; worst gap {worst[0]:.3e} at frame {worst[1]};"
      f" largest gap / bound {worst_ratio:.2e}; the bound held at every frame")
# The engine's sum at each frame, as above, kept per frame.
engine_at, acc, prev = [], 0.0, None
for k, i, m in rows:
    if prev is not None and i == prev:
        acc += T
    prev = i
    engine_at.append(acc)

# Where it could show: a branch on the accumulated time against a threshold within the gap of it.
# The likely one is a whole number of seconds, reached exactly at a frame: count the frames where
# K is a multiple of the frame rate and `acc >= n` (n = K / fps seconds) differs between the two sums.
flips, whole = [], 0
for (k, i, m), e in zip(rows, engine_at):
    K = k - i
    if K and K % FPS == 0:
        whole += 1
        n = K // FPS
        if (m >= n) != (e >= n):
            flips.append((k, n, bool(m >= n), bool(e >= n)))
print(f"frames on a whole second of accumulated time: {whole}; where `acc >= n` differs between Manim and the engine:"
      f" {len(flips)}; first: {flips[:4]} (frame, n, manim's verdict, the engine's)")

# The same arithmetic as Manim's, written with the step clip's parameters and existing operations
# (not built; a check of the arithmetic): at step j of a child (j = floor(elapsed / period + 0.5),
# elapsed = local Flicks / 705600000), dt = j*period - (j - 1)*period, 0 at the last step.
F = 23520000
emu, acc, prev, j = [], 0.0, None, 0
for k, i, m in rows:
    if prev is not None and i == prev:
        j += 1
        elapsed = (j * F) / 705600000
        jj = math.floor(elapsed / T + 0.5)
        acc += jj * T - (jj - 1) * T
    else:
        j = 0
    prev = i
    emu.append(acc)
same = sum(a == m for a, (_, _, m) in zip(emu, rows))
print(f"Manim's dt written as j*period - (j-1)*period: bit-equal to Manim's sum at {same} of {len(rows)} frames")

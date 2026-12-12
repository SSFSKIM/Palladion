"""drift.py's scene, rerun to record Manim's own doubles: at every frame written, the dt the
updater last received and the accumulated dt, as float.hex. Writes drift_hex.out beside it (the
summary first, then one line per frame: k, child, dt, accumulated) and prints the summary.

The summary carries what step_bake_test.cpp's StepBake.ManimFrameClockBitIdenticalOverALongRun
embeds: the frame count, each child's frames, SHA-256 of the 18,026 dt doubles and of the 18,026
accumulated doubles (each as little-endian IEEE-754 binary64, in frame order), spot values, and the
whole-second timer: the frame where `acc >= n` first holds, for Manim and for the constant-period sum.

The ledger keeps only the first 30 lines of drift_hex.out: the summary, the two digests, the spot values
and the first frames. Running this script regenerates the whole file (892 kB, one line a frame).
Run in the pinned release's venv (tests/parity/README.md), from this directory: python -I drift_hex.py"""
import hashlib
import struct
import tempfile
import numpy as np
from manim import Scene, Dot, Square, RIGHT, tempconfig, __version__

FPS = 30
CHILDREN = [("play", 0.5), ("wait", 0.5), ("play", 0.5), ("play", 200.0), ("wait", 100.05), ("play", 299.3)]
rows = []  # (k, child, last dt received, accumulated dt) at each frame written


class Drift(Scene):
    def construct(self):
        d, s = Dot(), Square()
        self.acc, self.child, self.dt = 0.0, -1, 0.0

        def tick(m, dt):
            self.dt = dt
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
            rows.append((len(rows), sc.child, float(sc.dt), float(sc.acc)))
        return orig(frame, num_frames=num_frames)
    r.add_frame = add_frame
    sc.render()

T = 23520000 / 705600000  # the engine's period, FrameGrid::seconds of 23,520,000 Flicks
assert T == 1 / FPS
counts = [sum(1 for row in rows if row[1] == i) for i in range(len(CHILDREN))]
starts = [sum(counts[:i]) for i in range(len(counts))]
digest = lambda xs: hashlib.sha256(b"".join(struct.pack("<d", x) for x in xs)).hexdigest()
lines = [f"manim {__version__} fps {FPS}; frames {len(rows)}; child frames {counts}; child starts {starts}",
         f"sha256 dt  {digest([row[2] for row in rows])}",
         f"sha256 acc {digest([row[3] for row in rows])}"]
spots = sorted({0, 1, len(rows) - 1} | {s + d for s in starts for d in (-1, 0, 1) if 0 <= s + d < len(rows)})
for k in spots:
    lines.append(f"spot {k:5d} child {rows[k][1]} dt {rows[k][2].hex()} acc {rows[k][3].hex()}")

# The np.arange rule: a child's times t_q = fl(q * T) (numpy fills arange as start + i * delta,
# start 0, delta fl(T)); dt is t_q - t_{q-1}, 0 on the child's first frame.
rule_dt, rule_acc, acc = [], [], 0.0
for i, n in enumerate(counts):
    for q in range(n):
        d = 0.0 if q == 0 else float(np.float64(q) * T - np.float64(q - 1) * T)
        acc += d
        rule_dt.append(d); rule_acc.append(acc)
same_rule = sum(a == row[2] and b == row[3] for a, b, row in zip(rule_dt, rule_acc, rows))
assert np.array_equal(np.arange(0, 299.3, 1 / FPS), np.arange(len(np.arange(0, 299.3, 1 / FPS))) * T)
lines.append(f"np.arange rule (t_q = fl(q T)) equal to Manim's dt and acc, bit for bit, at {same_rule} of {len(rows)} frames")

# The constant-period sum: T on every frame but a child's first.
const, acc = [], 0.0
for k, i, d, m in rows:
    if k and rows[k - 1][1] == i:
        acc += T
    const.append(acc)
def fired(accs):
    out, n = [], 1
    for k, a in enumerate(accs):
        while a >= n:
            out.append(k); n += 1
    return out
fm, fc = fired([row[3] for row in rows]), fired(const)
diff = [n + 1 for n, (a, b) in enumerate(zip(fm, fc)) if a != b]
lines.append(f"whole seconds reached: manim {len(fm)}, constant period {len(fc)}; seconds whose first frame with acc >= n"
             f" differs: {len(diff)}; first {[(n, fm[n-1], fc[n-1]) for n in diff[:4]]} (n, manim's frame, constant's)")
lines.append(f"sha256 manim fired frames {hashlib.sha256(struct.pack(f'<{len(fm)}q', *fm)).hexdigest()}")
with open("drift_hex.out", "w") as f:
    f.write("\n".join(lines) + "\n")
    for k, i, d, m in rows:
        f.write(f"{k} {i} {d.hex()} {m.hex()}\n")
print("\n".join(lines))

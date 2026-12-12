"""A Succession in a play whose run time is not whole frames: each member's position per frame, against
its alpha composed from the group's alpha on the play's frames (the composite's lagged-group arithmetic:
tau = rate(alpha_group) * total, the active member the first whose end tau has not reached, member alpha
(tau - start) / run_time), with alpha_group = k*T / R at frame k < N and 1 at frame N (the next play's
first frame, after finish()).
Members: a.shift 0.11 s and b.shift 0.14 s, linear, so x is the member's alpha; the play is 0.25 s
(7.5 frames: 8 by np.arange). Group rate functions: linear and smooth.
Run in the pinned release's venv (tests/parity/README.md), from this directory: python -I succession.py"""
import tempfile
import numpy as np
from manim import Scene, Dot, Square, Succession, RIGHT, UP, linear, smooth, tempconfig

FPS, T = 30, 1 / 30
RT = (0.11, 0.14)
for name, grf in (("linear", linear), ("smooth", smooth)):
    rows = []

    class S(Scene):
        def construct(self):
            a, b, c = Dot(), Dot(UP), Square(); self.add(a, b, c); self.ab = (a, b)
            self.play(Succession(a.animate(run_time=RT[0], rate_func=linear).shift(RIGHT),
                                 b.animate(run_time=RT[1], rate_func=linear).shift(RIGHT), rate_func=grf))
            self.play(c.animate.shift(UP), run_time=0.1)
    with tempfile.TemporaryDirectory() as media, tempconfig({"frame_rate": FPS, "pixel_width": 160, "pixel_height": 90,
            "dry_run": True, "disable_caching": True, "media_dir": media, "verbosity": "ERROR", "progress_bar": "none"}):
        sc = S(); r = sc.renderer; orig = r.add_frame

        def add_frame(frame, num_frames=1):
            rows.append(tuple(round(float(m.get_center()[0]), 9) for m in sc.ab)); return orig(frame, num_frames=num_frames)
        r.add_frame = add_frame
        sc.render()
    R = sum(RT)
    N = len(np.arange(0, R, T))
    starts, ends = (0.0, RT[0]), (RT[0], R)
    def composed(alpha_of):
      pred, active = [], 0
      for k in range(N + 1):
        ag = alpha_of(k)
        tau = float(grf(ag)) * R
        while active < 2 and tau >= ends[active]:          # Manim's hand-off: finished members show their end
            active += 1
        xs = []
        for m in range(2):
            if m < active:
                xs.append(1.0)
            elif m == active:
                xs.append(min(max((tau - starts[m]) / RT[m], 0.0), 1.0))
            else:
                xs.append(0.0)
        pred.append(tuple(round(x, 9) for x in xs))
      return pred
    pred = composed(lambda k: 1.0 if k == N else (k / N) * (N * T) / R)   # B4's alpha on the child's frames
    own = composed(lambda k: k / N)          # the group's progress over its own whole frames, N = 8, ending with them
    diff_own = max(abs(p - q) for pr, rr in zip(own, rows[:N + 1]) for p, q in zip(pr, rr))
    diff = max(abs(p - q) for pr, rr in zip(pred, rows[:N + 1]) for p, q in zip(pr, rr))
    print(f"group rate {name}: play of {R} s = {N} frames")
    print(f"   Manim (x of a, x of b), frames 0..{N} ({N} = the next play's first frame): {rows[:N + 1]}")
    print(f"   composed from B4's group alpha:                {pred}")
    print(f"   largest difference: {diff:.1e}")
    print(f"   composed instead on the group's own {N} whole frames (alpha k/{N}): {own}")
    print(f"   largest difference: {diff_own:.1e}")

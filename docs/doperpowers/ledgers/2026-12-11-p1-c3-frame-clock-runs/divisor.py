"""A Succession member's alpha where the two divisors part by an ulp: Succession(0.1, 0.2, 0.3) at 30 fps,
whose float64 timings give member 1 the window [0.1, 0.30000000000000004] (end - start = 0.20000000000000004,
its run time 0.2) and member 2 [0.30000000000000004, 0.6000000000000001] (0.30000000000000004 against 0.3).
Printed: per frame, the active member and the alpha `Succession.interpolate` passes it (repr), read by wrapping
the members' `interpolate` in a real Scene. The release divides by the member's own run time
(composition.py:286-294).
Run in the pinned release's venv (tests/parity/README.md), from this directory: python -I divisor.py"""
import tempfile
from manim import Scene, Animation, Mobject, Succession, linear, tempconfig

rows = []


class S(Scene):
    def construct(self):
        members = [Animation(Mobject(), run_time=r, rate_func=linear) for r in (0.1, 0.2, 0.3)]
        for i, m in enumerate(members):
            orig = m.interpolate

            def spy(alpha, i=i, orig=orig):
                rows.append((self.frame, i, alpha)); orig(alpha)
            m.interpolate = spy
        self.frame = -1
        g = Succession(*members)
        orig_g = g.interpolate

        def step(alpha):
            self.frame += 1; orig_g(alpha)
        g.interpolate = step
        self.play(g)


with tempfile.TemporaryDirectory() as media, tempconfig({"frame_rate": 30, "pixel_width": 160, "pixel_height": 90,
        "dry_run": True, "disable_caching": True, "media_dir": media, "verbosity": "ERROR", "progress_bar": "none"}):
    S().render()
for f, i, a in rows:
    print(f"frame {f} member {i} alpha {a!r}")

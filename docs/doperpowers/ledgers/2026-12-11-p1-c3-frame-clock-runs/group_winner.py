"""Which member of an AnimationGroup the release shows where two windows on one property meet
(the re-review's R9): AnimationGroup(Wait(0.1), Wait(0.2), fill opacity to 1 in 0.3 s, fill
opacity to 0.1 in 0.4 s, lag_ratio=1) on one square (fill opacity 0.5), one play, then a 0.1 s
play of another object. Printed: the group's float timings, and per frame the group's time
(rate_func(alpha) * max_end_time), the members it updates and the fill opacity drawn. Each
opacity member is a Transform to a copy made when the play is written (two `.animate` builders
on one object share its target in the release: later_writer.py).
Run in the pinned release's venv (tests/parity/README.md), from this directory: python -I group_winner.py"""
import tempfile
from manim import Scene, Square, Triangle, AnimationGroup, Transform, Wait, UP, tempconfig

FPS = 30
rows = []


class S(Scene):
    def construct(self):
        a, z = Square().set_fill(opacity=0.5), Triangle()
        self.add(a, z)
        g = AnimationGroup(Wait(0.1), Wait(0.2), Transform(a, a.copy().set_fill(opacity=1.0), run_time=0.3),
                           Transform(a, a.copy().set_fill(opacity=0.1), run_time=0.4), lag_ratio=1)
        awt = g.anims_with_timings
        print(f"starts {[repr(float(x)) for x in awt['start']]}")
        print(f"ends {[repr(float(x)) for x in awt['end']]}")
        print(f"max_end_time {float(g.max_end_time)!r}, run_time {float(g.run_time)!r}")
        orig = g.interpolate

        def interpolate(alpha):
            orig(alpha)
            self.seen = (float(g.anim_group_time), [i for i, b in enumerate(g.anims_begun) if b])
        g.interpolate = interpolate
        self.a, self.seen = a, (None, [])
        self.play(g)
        self.play(z.animate.shift(UP), run_time=0.1)


with tempfile.TemporaryDirectory() as media, tempconfig({"frame_rate": FPS, "pixel_width": 160,
        "pixel_height": 90, "dry_run": True, "disable_caching": True, "media_dir": media,
        "verbosity": "ERROR", "progress_bar": "none"}):
    sc = S(); r = sc.renderer; orig = r.add_frame

    def add_frame(frame, num_frames=1):
        rows.append((sc.seen, round(float(sc.a.get_fill_opacity()), 9))); return orig(frame, num_frames=num_frames)
    r.add_frame = add_frame
    sc.render()
for k, ((tau, begun), op) in enumerate(rows):
    print(f"frame {k}: group time {tau!r}, members begun {begun}, fill opacity {op}")

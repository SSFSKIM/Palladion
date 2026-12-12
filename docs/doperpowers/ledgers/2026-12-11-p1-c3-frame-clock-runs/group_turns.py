"""Members of one AnimationGroup writing one object in turn, in the pinned release (the frame-clock
plan's section 10, change 1's group-turns table). V10's writers record holds no such pair among the
owner's plays: its 88 plays of members in turn on one family (writers-summary.out, "Create +
FadeOut") are each a Circumscribe's Create and FadeOut, and Circumscribe is a Succession, printed
below. The one pair run is the re-review's R9 shape written with no two builders of one object:
AnimationGroup(Wait(0.1), Wait(0.2), MoveAlongPath(dot, (0, 0)->(1, 0), 0.3 s), MoveAlongPath(dot,
(0, 0)->(0, 1), 0.4 s), lag_ratio=1), each smooth, then a 0.1 s play of another object (its first
frame, N = 30, is the play's end). Per frame k (drawn after frame k's update), whether the dot is on
the scene, its centre, and the group's members begun.
Run in the pinned release's venv (tests/parity/README.md), from this directory: python -I -B group_turns.py
(its first line names the release and interpreter it ran)"""
import os
import sys
import tempfile

import manim
from manim import (Scene, Dot, Line, Triangle, AnimationGroup, Succession, MoveAlongPath, Wait, Circumscribe, UP,
                   rate_functions, tempconfig)

FPS = 30
r9 = lambda v: round(float(v), 9)
smooth = rate_functions.smooth
print(f"manim {manim.__version__}; python {sys.version.split()[0]} at {sys.executable.replace(os.path.expanduser('~'), '~', 1)}")
print(f"Circumscribe is a Succession: {issubclass(Circumscribe, Succession)}")
along = lambda d, a, b, r: MoveAlongPath(d, Line([*a, 0], [*b, 0]), run_time=r, rate_func=smooth)
rows = []


class S(Scene):
    def construct(self):
        d, z = Dot(), Triangle()
        self.add(d, z)
        g = AnimationGroup(Wait(0.1), Wait(0.2), along(d, (0, 0), (1, 0), 0.3), along(d, (0, 0), (0, 1), 0.4),
                           lag_ratio=1)
        print(f"starts {[repr(float(x)) for x in g.anims_with_timings['start']]}")
        self.d, self.g = d, g
        self.play(g)
        self.play(z.animate.shift(UP), run_time=0.1)


with tempfile.TemporaryDirectory() as media, tempconfig({"frame_rate": FPS, "pixel_width": 160,
        "pixel_height": 90, "dry_run": True, "disable_caching": True, "media_dir": media,
        "verbosity": "ERROR", "progress_bar": "none"}):
    sc = S(); r = sc.renderer; orig = r.add_frame

    def add_frame(frame, num_frames=1):
        on = sc.d in sc.get_mobject_family_members()
        begun = [i for i, b in enumerate(getattr(sc.g, "anims_begun", [])) if b]
        rows.append((on, tuple(r9(v) for v in sc.d.get_center()[:2]), begun))
        return orig(frame, num_frames=num_frames)
    r.add_frame = add_frame
    sc.render()
print("MoveAlongPath, MoveAlongPath at lag_ratio 1:")
for k, (on, c, begun) in enumerate(rows):
    print(f"  frame {k}: {'on' if on else 'off'} {c} members begun {begun}")

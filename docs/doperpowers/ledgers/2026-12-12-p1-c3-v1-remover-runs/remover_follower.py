"""A faded node that follows and is followed while its FadeOut is a non-last Succession member
(c3/v1-remover-restore, V3's freeze check): Square `sq` (fill opacity 1) follows Circle `b`
(an updater putting it next to b, on its right), and Dot `f` follows sq the same way; one play of
Succession(Wait(0.1), FadeOut(sq, 0.2), Wait(0.1)) beside b's 0.4 s shift up, then a 0.1 s play
of another object. Per frame: sq's centre and fill opacity and whether it is on the scene, and f's centre, after
that frame's update. Frame 12 is the next play's first frame.
Run in the pinned release's venv (tests/parity/README.md), from this directory: python -I remover_follower.py"""
import tempfile
from manim import Scene, Square, Circle, Dot, Triangle, Succession, Wait, FadeOut, RIGHT, UP, tempconfig

FPS = 30
r9 = lambda v: round(float(v), 9)  # noqa: E731
rows = []


class S(Scene):
    def construct(self):
        b, sq, f, z = Circle(radius=0.5), Square().set_fill(opacity=1), Dot(), Triangle().shift(3 * RIGHT)
        sq.add_updater(lambda m: m.next_to(b, RIGHT))
        f.add_updater(lambda m: m.next_to(sq, RIGHT))
        self.add(z, b, sq, f)
        self.sq, self.f = sq, f
        self.play(Succession(Wait(0.1), FadeOut(sq, run_time=0.2), Wait(0.1)), b.animate(run_time=0.4).shift(UP))
        self.play(z.animate.shift(UP), run_time=0.1)


with tempfile.TemporaryDirectory() as media, tempconfig({"frame_rate": FPS, "pixel_width": 160,
        "pixel_height": 90, "dry_run": True, "disable_caching": True, "media_dir": media,
        "verbosity": "ERROR", "progress_bar": "none"}):
    sc = S(); r = sc.renderer; orig = r.add_frame

    def add_frame(frame, num_frames=1):
        sq, f = sc.sq, sc.f
        rows.append((tuple(r9(v) for v in sq.get_center()[:2]), r9(sq.get_fill_opacity()),
                     sq in sc.get_mobject_family_members(), tuple(r9(v) for v in f.get_center()[:2])))
        return orig(frame, num_frames=num_frames)
    r.add_frame = add_frame
    sc.render()
for k, (c, op, on, fc) in enumerate(rows):
    print(f"frame {k}: sq centre {c}, fill opacity {op}, {'on' if on else 'off'}; f centre {fc}")

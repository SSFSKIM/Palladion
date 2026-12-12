"""Succession members whose window is not their own run time in whole frames from a frame
(V10's counts over the owner's corpus: ShowPassingFlash, FadeOut, .animate, Create, FadeIn,
Wait, MoveAlongPath, GrowFromCenter, Write), what the release draws on each frame of the play.
Two shapes, each followed by a 0.1 s play of another object (its first frame is the play's
end): Succession(Wait(23/30), X(23/30), Wait(23/30)), where X is handed off at frame 24 (23 *
(1/30) < 23/30), and Succession(Wait(0.1), X(0.2), Wait(0.1)), where X's window is frames 3 to
10 (9 * (1/30) < 0.1 + 0.2). For a Wait as X, a 0.1 s shift of a dot follows it in the
Succession, and the dot's x is what is drawn. Also V10's small populations: a zero-length
member (a dot taken to (1, 0) in 0.2 s, (1, 1) in 0, (2, 1) in 0.2 s), and a Succession under
ease_in_sine (to (1, 0) in 0.3 s, then (1, 1) in 0.4 s).
Per frame: whether X's mobject is on the scene, and the drawn property: the x extent of the
line's points for ShowPassingFlash, Create and Write (the trim window); the fill opacity for
FadeIn and FadeOut; the centre for .animate and MoveAlongPath; the width for GrowFromCenter.
Run in the pinned release's venv (tests/parity/README.md), from this directory: python -I nonown_members.py"""
import tempfile
from manim import (Scene, Line, Square, Dot, Triangle, Succession, Wait, ShowPassingFlash, FadeOut, FadeIn, Create,
                   MoveAlongPath, GrowFromCenter, Write, Transform, LEFT, RIGHT, UP, rate_functions, tempconfig)

ease_in_sine = rate_functions.ease_in_sine

FPS = 30
r9 = lambda v: round(float(v), 9)


def extent(m):
    return (r9(m.points[:, 0].min()), r9(m.points[:, 0].max())) if len(m.points) else None


CLASSES = {  # name: (make the mobject, the animation of it, read what is drawn, on the scene at the start)
    "ShowPassingFlash": (lambda: Line(LEFT, RIGHT), lambda m, r: ShowPassingFlash(m, run_time=r), extent, False),
    "FadeOut": (lambda: Square().set_fill(opacity=1), lambda m, r: FadeOut(m, run_time=r),
                lambda m: r9(m.get_fill_opacity()), True),
    ".animate": (lambda: Square(), lambda m, r: m.animate(run_time=r).shift(RIGHT),
                 lambda m: tuple(r9(v) for v in m.get_center()[:2]), True),
    "Create": (lambda: Line(LEFT, RIGHT), lambda m, r: Create(m, run_time=r), extent, False),
    "FadeIn": (lambda: Square().set_fill(opacity=1), lambda m, r: FadeIn(m, run_time=r),
               lambda m: r9(m.get_fill_opacity()), False),
    "Wait": (lambda: Dot(), None, lambda m: r9(m.get_center()[0]), True),
    "MoveAlongPath": (lambda: Dot(), lambda m, r: MoveAlongPath(m, Line(LEFT, RIGHT), run_time=r),
                      lambda m: tuple(r9(v) for v in m.get_center()[:2]), True),
    "GrowFromCenter": (lambda: Square(), lambda m, r: GrowFromCenter(m, run_time=r), lambda m: r9(m.width), False),
    "Write": (lambda: Line(LEFT, RIGHT), lambda m, r: Write(m, run_time=r), extent, False),
}
SHAPES = {"23/30, X(23/30), 23/30": (23 / 30, 23 / 30, 23 / 30), "0.1, X(0.2), 0.1": (0.1, 0.2, 0.1)}


def run(members, m, read, on_at_start):
    rows = []

    class S(Scene):
        def construct(self):
            z = Triangle()
            self.add(z)
            if on_at_start:
                self.add(m)
            self.play(Succession(*members))
            self.play(z.animate.shift(UP), run_time=0.1)
    with tempfile.TemporaryDirectory() as media, tempconfig({"frame_rate": FPS, "pixel_width": 160,
            "pixel_height": 90, "dry_run": True, "disable_caching": True, "media_dir": media,
            "verbosity": "ERROR", "progress_bar": "none"}):
        sc = S(); r = sc.renderer; orig = r.add_frame

        def add_frame(frame, num_frames=1):
            on = m in sc.get_mobject_family_members()
            rows.append((on, read(m))); return orig(frame, num_frames=num_frames)
        r.add_frame = add_frame
        sc.render()
    return rows


def show(title, rows):
    print(f"{title}:")
    for k, (on, v) in enumerate(rows):
        print(f"  frame {k}: {'on' if on else 'off'} {v}")


for name, (make, anim, read, on0) in CLASSES.items():
    for shape, (a, x, b) in SHAPES.items():
        m = make()
        if anim is None:  # a Wait as X: a dot's 0.1 s shift follows it
            members = [Wait(a), Wait(x), m.animate(run_time=0.1).shift(RIGHT), Wait(b)]
        else:
            members = [Wait(a), anim(m, x), Wait(b)]
        show(f"{name} [{shape}]", run(members, m, read, on0))
# chained members on one dot: each a Transform to a dot at an absolute point (two `.animate` builders
# on one mobject share its target in the release: later_writer.py), so each starts where the one
# before it left the dot
to = lambda d, x, y, r: Transform(d, Dot([x, y, 0]), run_time=r)
d = Dot()
show("zero-length member [to (1, 0) in 0.2, to (1, 1) in 0, to (2, 1) in 0.2]",
     run([to(d, 1, 0, 0.2), to(d, 1, 1, 0), to(d, 2, 1, 0.2)], d, lambda m: tuple(r9(v) for v in m.get_center()[:2]), True))
d = Dot()
show("ease_in_sine [to (1, 0) in 0.3, to (1, 1) in 0.4]",
     run([Succession(to(d, 1, 0, 0.3), to(d, 1, 1, 0.4), rate_func=ease_in_sine)], d,
         lambda m: tuple(r9(v) for v in m.get_center()[:2]), True))

"""One animation writes what another of its play reads (the fourth read's finding 2; C3's ruling of
2026-12-12): the release begins each animation of a play in turn before the first frame, and a reader takes
what it reads when it begins or on each frame. Scenes at 10 fps, a 1 s play and then a 0.1 s play of another
object (frame 10 is N):
- "MoveAlongPath(a) beside TransformFromCopy(a, c)": a red square of side 0.5 at (0, 0) on the scene, moved
  along (-1, 0)->(1, 0); c a red square at (2, 0), not on the scene; the copy of a is taken when the
  TransformFromCopy begins, after the move's begin has put a on the path's start.
- "MoveAlongPath(d, path) beside Create(path)": a dot d on the scene, path the Line (-1, 0)->(1, 0), not on
  the scene, created while d moves along it.
Per frame k and per object: on or off the scene, its centre, its points' box and its fill opacity.
Run in the pinned release's venv (tests/parity/README.md), from this directory: python -I -B readers.py
(its first line names the release and the interpreter it ran)."""
import os
import sys
import tempfile

import manim
from manim import (Scene, Square, Dot, Line, Triangle, MoveAlongPath, TransformFromCopy, Create, RED, LEFT, RIGHT,
                   UP, tempconfig)

FPS = 10
r9 = lambda v: round(float(v), 9)
print(f"manim {manim.__version__}; python {sys.version.split()[0]} at "
      f"{sys.executable.replace(os.path.expanduser('~'), '~', 1)}")
sq = lambda c, x, y: Square(side_length=0.5, color=c, fill_opacity=1, stroke_width=0).move_to([x, y, 0])
BLOCKS = {}


def r1(sc):
    a, c = sq(RED, 0, 0), sq(RED, 2, 0)
    sc.add(a)
    return [MoveAlongPath(a, Line(LEFT, RIGHT)), TransformFromCopy(a, c)], {"a": a, "c": c}


def r2(sc):
    d, path = Dot(), Line(LEFT, RIGHT)
    sc.add(d)
    return [MoveAlongPath(d, path), Create(path)], {"d": d, "path": path}


BLOCKS["MoveAlongPath(a) beside TransformFromCopy(a, c)"] = (r1, "play(MoveAlongPath(a, (-1, 0)->(1, 0)), "
                                                                  "TransformFromCopy(a, c)), smooth, 1 s")
BLOCKS["MoveAlongPath(d, path) beside Create(path)"] = (r2, "play(MoveAlongPath(d, path), Create(path)), 1 s")


def read(m, sc):
    on = m in sc.get_mobject_family_members()
    pts = m.points
    box = tuple(r9(v) for v in (pts[:, 0].min(), pts[:, 1].min(), pts[:, 0].max(), pts[:, 1].max())) \
        if len(pts) else None
    return on, tuple(r9(v) for v in m.get_center()[:2]), box, r9(m.get_fill_opacity())


for name, (make, covered) in BLOCKS.items():
    rows = []

    class S(Scene):
        def construct(self):
            z = Triangle().shift(3 * UP)
            self.add(z)
            items, self.subjects = make(self)
            self.play(*items)
            self.play(z.animate.shift(UP), run_time=0.1)
    with tempfile.TemporaryDirectory() as media, tempconfig({"frame_rate": FPS, "pixel_width": 160,
            "pixel_height": 90, "dry_run": True, "disable_caching": True, "media_dir": media,
            "verbosity": "ERROR", "progress_bar": "none"}):
        sc = S(); r = sc.renderer; orig = r.add_frame

        def add_frame(frame, num_frames=1):
            rows.append({c: read(m, sc) for c, m in sc.subjects.items()})
            return orig(frame, num_frames=num_frames)
        r.add_frame = add_frame
        sc.render()
    print(f"{name}: covered {covered}")
    for k, row in enumerate(rows):
        print(f"  frame {k}: " + "; ".join(f"{c} {'on' if on else 'off'} centre {ctr} box {box} opacity {op}"
                                            for c, (on, ctr, box, op) in row.items()))

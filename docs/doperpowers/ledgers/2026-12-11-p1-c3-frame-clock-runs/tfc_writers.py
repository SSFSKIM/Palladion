"""TransformFromCopy's receiver is its target (the re-read's finding 1; C3's ruling of 2026-12-12, item 2):
the release's TransformFromCopy(m, t) is Transform(t, m.copy()) run backwards, so it writes t and only reads m.
Two scenes at 10 fps, each a 1 s play and then a 0.1 s play of another object (its first frame, N, is the
first frame after the block's play). Squares of side 0.5, filled, no stroke.
- "b.animate beside TransformFromCopy(a, b)": a at (0, 0) and b at (1, 1), both on the scene; one play of
  b.animate.shift(RIGHT) and TransformFromCopy(a, b), in that order. Both write b.
- "TransformFromCopy(a, b) beside TransformFromCopy(a, c)": a at (0, 0) on the scene, b at (1, 1) and c at
  (2, -1) not; one play of the two. Each writes its own target and both read a. All three red.
Per frame k (drawn after frame k's update) and per object: on or off the scene, its centre, its points' box
(x0, y0, x1, y1) and its fill opacity.
Run in the pinned release's venv (tests/parity/README.md), from this directory: python -I -B tfc_writers.py
(its first line names the release and the interpreter it ran)."""
import os
import sys
import tempfile

import manim
from manim import Scene, Square, Triangle, TransformFromCopy, RED, BLUE, RIGHT, UP, tempconfig

FPS = 10
r9 = lambda v: round(float(v), 9)
print(f"manim {manim.__version__}; python {sys.version.split()[0]} at "
      f"{sys.executable.replace(os.path.expanduser('~'), '~', 1)}")
sq = lambda c, x, y: Square(side_length=0.5, color=c, fill_opacity=1, stroke_width=0).move_to([x, y, 0])
BLOCKS = {}


def block(name, covered):
    def put(make):
        BLOCKS[name] = (make, covered)
        return make
    return put


@block("b.animate beside TransformFromCopy(a, b)",
       "play(b.animate.shift(RIGHT), TransformFromCopy(a, b)), smooth, 1 s; a red at (0, 0), b blue at (1, 1), both "
       "on the scene")
def t1(sc):
    a, b = sq(RED, 0, 0), sq(BLUE, 1, 1)
    sc.add(a, b)
    return [b.animate.shift(RIGHT), TransformFromCopy(a, b)], {"a": a, "b": b}


@block("TransformFromCopy(a, b) beside TransformFromCopy(a, c)",
       "play(TransformFromCopy(a, b), TransformFromCopy(a, c)), smooth, 1 s; a at (0, 0) on the scene, b at (1, 1) "
       "and c at (2, -1) not; all red")
def t2(sc):
    a, b, c = sq(RED, 0, 0), sq(RED, 1, 1), sq(RED, 2, -1)
    sc.add(a)
    return [TransformFromCopy(a, b), TransformFromCopy(a, c)], {"a": a, "b": b, "c": c}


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

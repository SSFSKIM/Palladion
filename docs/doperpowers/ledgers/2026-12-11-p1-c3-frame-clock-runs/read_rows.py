"""The read rows of part 1's table, against a writer of the object read (C3's ruling of 2026-12-12 on the fifth
read): for each class the ratchet declared as reading a second object, a real Scene of the pinned release with
the reader beside a writer of that object, the writer listed first. Each block at 10 fps: one 1 s play, then
a 0.1 s play of another object (frame 10 is N). Squares of side 0.5, filled, no stroke; "red" is the reader's
own object, "blue" the object it reads, which the writer moves by RIGHT with b.animate.shift(RIGHT) (smooth,
1 s) unless the block says otherwise. The blocks named "... beside a move" take as the writer
MoveAlongPath(b, (-1, -1)->(1, -1)), linear, whose begin puts b on the path's start before any reader listed
after it begins; "MoveAlongPath beside Create(path)" creates the path the reader follows.
When the release reads each (manim 0.20.1's source, in this venv's site-packages/manim):
- FadeIn/FadeOut target_position: animation/fading.py:66-69, in _Fade.__init__ (construction).
- GrowFromPoint's point: animation/growing.py:93-96, create_starting_mobject, called by Animation.begin
  (animation/animation.py:205): at begin.
- a builder's Mobject arguments (next_to, move_to, align_to): mobject/mobject.py:3348-3358, update_target
  applies the method to the target copy when the builder is made (construction).
- FocusOn's point: animation/indication.py:118-121, an updater on the target dot, which Animation.update_mobjects
  runs on the target copy every frame (Transform.get_all_mobjects): every frame.
- MoveAlongPath's path: animation/movement.py:200-201, interpolate_mobject: every frame.
- TransformFromCopy's source: animation/transform.py:309-310 and :199-204, Transform.begin copies it: at begin.
Per frame k (after frame k's update) and per subject: on or off the scene, its centre, its points' box (x0, y0,
x1, y1) and its fill opacity.
Run in the pinned release's venv (tests/parity/README.md), from this directory: python -I -B read_rows.py
(its first line names the release and the interpreter it ran)."""
import os
import sys
import tempfile

import manim
from manim import (Scene, Square, Line, Triangle, FadeIn, FadeOut, GrowFromPoint, FocusOn, MoveAlongPath,
                   TransformFromCopy, Create, RED, BLUE, LEFT, RIGHT, UP, DOWN, tempconfig)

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


def pair(sc, on=True):
    a, b = sq(RED, -2, 0), sq(BLUE, 0, 1)
    sc.add(b, *((a,) if on else ()))
    return a, b


@block("FadeIn target_position", "play(b.animate.shift(RIGHT), FadeIn(a, target_position=b)); a at (-2, 0) not on")
def row1(sc):
    a, b = pair(sc, on=False)
    return [b.animate.shift(RIGHT), FadeIn(a, target_position=b)], {"red": a, "blue": b}


@block("FadeOut target_position", "play(b.animate.shift(RIGHT), FadeOut(a, target_position=b)); a at (-2, 0)")
def row2(sc):
    a, b = pair(sc)
    return [b.animate.shift(RIGHT), FadeOut(a, target_position=b)], {"red": a, "blue": b}


@block("GrowFromPoint", "play(b.animate.shift(RIGHT), GrowFromPoint(a, b)); a at (-2, 0) not on")
def row3(sc):
    a, b = pair(sc, on=False)
    return [b.animate.shift(RIGHT), GrowFromPoint(a, b)], {"red": a, "blue": b}


@block("builder next_to", "play(b.animate.shift(RIGHT), a.animate.next_to(b, DOWN)); a at (-2, 0)")
def row4(sc):
    a, b = pair(sc)
    return [b.animate.shift(RIGHT), a.animate.next_to(b, DOWN)], {"red": a, "blue": b}


@block("builder move_to", "play(b.animate.shift(RIGHT), a.animate.move_to(b)); a at (-2, 0)")
def row5(sc):
    a, b = pair(sc)
    return [b.animate.shift(RIGHT), a.animate.move_to(b)], {"red": a, "blue": b}


@block("builder align_to", "play(b.animate.shift(RIGHT), a.animate.align_to(b, LEFT)); a at (-2, 0)")
def row6(sc):
    a, b = pair(sc)
    return [b.animate.shift(RIGHT), a.animate.align_to(b, LEFT)], {"red": a, "blue": b}


@block("FocusOn", "play(b.animate.shift(RIGHT), FocusOn(b, color=RED, run_time=1)); its dot red")
def row7(sc):
    _, b = pair(sc, on=False)
    x = FocusOn(b, color=RED, run_time=1)
    return [b.animate.shift(RIGHT), x], {"red": x.mobject, "blue": b}


@block("MoveAlongPath", "play(path.animate.shift(UP), MoveAlongPath(a, path)); path the Line (-1, 0)->(1, 0) on "
       "the scene")
def row8(sc):
    a = sq(RED, -2, 0)
    path = Line(LEFT, RIGHT)
    sc.add(a, path)
    return [path.animate.shift(UP), MoveAlongPath(a, path)], {"red": a}


@block("TransformFromCopy source", "play(b.animate.shift(RIGHT), TransformFromCopy(b, a)); a the target at (-2, 0) "
       "not on")
def row9(sc):
    a, b = pair(sc, on=False)
    return [b.animate.shift(RIGHT), TransformFromCopy(b, a)], {"red": a, "blue": b}


def move(b):
    return MoveAlongPath(b, Line([-1, -1, 0], [1, -1, 0]), rate_func=lambda t: t)


@block("FadeOut target_position beside a move", "play(MoveAlongPath(b, ...), FadeOut(a, target_position=b))")
def mv1(sc):
    a, b = pair(sc)
    return [move(b), FadeOut(a, target_position=b)], {"red": a, "blue": b}


@block("GrowFromPoint beside a move", "play(MoveAlongPath(b, ...), GrowFromPoint(a, b)); a not on")
def mv2(sc):
    a, b = pair(sc, on=False)
    return [move(b), GrowFromPoint(a, b)], {"red": a, "blue": b}


@block("builder next_to beside a move", "play(MoveAlongPath(b, ...), a.animate.next_to(b, DOWN))")
def mv3(sc):
    a, b = pair(sc)
    return [move(b), a.animate.next_to(b, DOWN)], {"red": a, "blue": b}


@block("builder move_to beside a move", "play(MoveAlongPath(b, ...), a.animate.move_to(b))")
def mv4(sc):
    a, b = pair(sc)
    return [move(b), a.animate.move_to(b)], {"red": a, "blue": b}


@block("FocusOn beside a move", "play(MoveAlongPath(b, ...), FocusOn(b, color=RED, run_time=1)); its dot red")
def mv5(sc):
    _, b = pair(sc, on=False)
    x = FocusOn(b, color=RED, run_time=1)
    return [move(b), x], {"red": x.mobject, "blue": b}


@block("TransformFromCopy source beside a move", "play(MoveAlongPath(b, ...), TransformFromCopy(b, a)); a not on")
def mv6(sc):
    a, b = pair(sc, on=False)
    return [move(b), TransformFromCopy(b, a)], {"red": a, "blue": b}


@block("MoveAlongPath beside Create(path)", "play(Create(path), MoveAlongPath(a, path)); path (-1, 0)->(1, 0) not on")
def mv7(sc):
    a = sq(RED, -2, 0)
    path = Line(LEFT, RIGHT)
    sc.add(a)
    return [Create(path), MoveAlongPath(a, path)], {"red": a}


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

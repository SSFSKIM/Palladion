"""Whether each class admitted as an EARLIER writer in the partition page's class A leaves the object as it is
at `begin()` (C3's condition, 2026-12-12), in the pinned release. Each animation is played alone in a real
Scene.play, on a fresh Square(1.0) with fill 0.5, a stroke (width 6), rotated 0.3 rad and moved to (1.2, -0.7);
its `begin` is wrapped on the instance, so the state is read just before and just after the begin Scene.play
calls. State: centre, width, height, fill rgba, stroke rgba, stroke width, number of points, a digest of the
points, and the drawn shape (nine points at equal proportions of the outline, `point_from_proportion`), so a
change of point count by align_data counts as a write only where the shape changes. FadeIn and MoveAlongPath
are controls (begins known to write: writers_adversarial F2b, F2a). Run in the pinned release's venv
(tests/parity/README.md), from this directory: python -I begin_writes.py"""
import hashlib
import tempfile
import numpy as np
from manim import (Scene, Square, Line, Transform, Indicate, Rotate, FadeOut, FadeIn, ApplyFunction, MoveAlongPath,
                   tempconfig, BLUE, RED, YELLOW, GREEN, RIGHT, UP, PI)

r6 = lambda v: round(float(v), 6)  # noqa: E731


def state(m):
    pts = np.round(m.points, 6)
    shape = tuple(tuple(r6(v) for v in m.point_from_proportion(t)[:2]) for t in np.linspace(0, 1, 9)) \
        if len(m.points) else ()
    return {"centre": tuple(r6(v) for v in m.get_center()[:2]), "width": r6(m.width), "height": r6(m.height),
            "fill rgba": tuple(tuple(r6(v) for v in row) for row in m.fill_rgbas),
            "stroke rgba": tuple(tuple(r6(v) for v in row) for row in m.stroke_rgbas),
            "stroke width": r6(m.get_stroke_width()), "points": len(m.points),
            "points digest": hashlib.sha256(pts.tobytes()).hexdigest()[:12], "shape": shape}


def sq():
    return Square(side_length=1.0).set_fill(BLUE, opacity=0.5).set_stroke(GREEN, width=6).rotate(0.3) \
        .move_to([1.2, -0.7, 0])


CASES = [
    (".animate.shift(UP) (a builder)", lambda a: a.animate.shift(UP).build()),
    (".animate.set_fill(opacity=1) (a builder)", lambda a: a.animate.set_fill(opacity=1).build()),
    ("Transform(a, a.copy().shift(RIGHT))", lambda a: Transform(a, a.copy().shift(RIGHT))),
    ("Transform(a, Square(2.0)) (a target of other points)", lambda a: Transform(a, Square(2.0))),
    ("Indicate(a, color=RED)", lambda a: Indicate(a, color=RED)),
    ("Indicate(a) (its default colour)", lambda a: Indicate(a)),
    ("Rotate(a, PI/3, about_point=(-1, 1, 0))", lambda a: Rotate(a, PI / 3, about_point=np.array([-1.0, 1.0, 0.0]))),
    ("Rotate(a, PI/3)", lambda a: Rotate(a, PI / 3)),
    ("FadeOut(a, shift=UP)", lambda a: FadeOut(a, shift=UP)),
    ("FadeOut(a, scale=0.5)", lambda a: FadeOut(a, scale=0.5)),
    ("FadeOut(a)", lambda a: FadeOut(a)),
    ("ApplyFunction(lambda m: m.scale(2).shift(RIGHT), a)", lambda a: ApplyFunction(lambda m: m.scale(2).shift(RIGHT), a)),
    ("control: FadeIn(a)", lambda a: FadeIn(a)),
    ("control: MoveAlongPath(a, Line(ORIGIN-ish, 2 RIGHT))", lambda a: MoveAlongPath(a, Line([-2, 0, 0], [2, 0, 0]))),
]
OUT = []


class S(Scene):
    def construct(self):
        for title, make in CASES:
            a = sq()
            self.add(a)
            anim = make(a)
            orig = anim.begin

            def begin(_orig=orig, _a=a, _title=title):
                before = state(_a)
                _orig()
                OUT.append((_title, before, state(_a)))
            anim.begin = begin
            self.play(anim, run_time=0.1)
            self.remove(a)


with tempfile.TemporaryDirectory() as media, tempconfig({"frame_rate": 30, "pixel_width": 160, "pixel_height": 90,
        "dry_run": True, "disable_caching": True, "media_dir": media, "verbosity": "ERROR", "progress_bar": "none"}):
    S().render()
for title, before, after in OUT:
    changed = [k for k in before if before[k] != after[k]]
    drawn = [k for k in changed if k not in ("points", "points digest")]
    verdict = "WRITES" if drawn else "does not write"
    note = " (point count or order changed by align_data, drawn shape unchanged)" if changed and not drawn else ""
    print(f"{title}: begin {verdict}{note}; fields changed: {changed or 'none'}")
    for k in changed:
        print(f"    {k}: {before[k]} -> {after[k]}")

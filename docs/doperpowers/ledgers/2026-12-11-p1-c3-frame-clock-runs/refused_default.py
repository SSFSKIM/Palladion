"""The shapes and plays part 1 refuses under frame_clock="manim" (C3's rulings of 2026-12-12; the frame-clock plan's
section 10, page v7), each built on the DEFAULT clock: the sha256 of its wire with schema_version's four bytes
zeroed (`test_supported_bytes.versionless`), so the base and this branch can be compared. Every scene is made by this
file, so a wire's sites name this file and its lines (from the working directory: run from the repository's root).
Run with the checkout's Python from the repository's root, at the base (the branch's merge base with main) and at
the branch: python -B docs/doperpowers/ledgers/2026-12-11-p1-c3-frame-clock-runs/refused_default.py <label>
Each line: `<label> <name>: <digest>`, or the refusal."""
import hashlib
import sys

import palladion as P
from palladion import timeline as TL
from palladion.timeline.tests.test_supported_bytes import versionless


def sq(x, y):
    return P.Square(side_length=0.5, color=P.PURE_RED, fill_opacity=1, stroke_width=0).move_to([float(x), float(y), 0.0])


def scene(play, *mobjects):
    s = TL.Scene(fps=30)
    z = P.Square(side_length=0.5, color=P.PURE_GREEN, fill_opacity=1, stroke_width=0).move_to([0.0, 3.0, 0.0])
    s.add(z, *mobjects)
    s.timeline = TL.Sequential(play, z.animate(run_time=0.1).shift(P.UP))
    return s


def shapes():
    a, b, c, d = sq(-2, 0), sq(0, 0), sq(2, 0), sq(0, -2)
    yield "Succession in an AnimationGroup", scene(P.AnimationGroup(P.Succession(
        a.animate(run_time=0.2).shift(P.UP), b.animate(run_time=0.3).shift(P.UP)), c.animate.shift(P.UP)), a, b, c)
    a, b, c = sq(-2, 0), sq(0, 0), sq(2, 0)
    yield "AnimationGroup in a Succession", scene(P.Succession(P.AnimationGroup(
        a.animate(run_time=0.2).shift(P.UP), b.animate(run_time=0.3).shift(P.UP)), c.animate.shift(P.UP)), a, b, c)
    a, b, c = sq(-2, 0), sq(0, 0), sq(2, 0)
    yield "AnimationGroup in an AnimationGroup", scene(P.AnimationGroup(P.LaggedStart(
        a.animate.shift(P.UP), b.animate.shift(P.UP), lag_ratio=0.5), c.animate(run_time=0.4).shift(P.UP)), a, b, c)
    a, b, c = sq(-2, 0), sq(0, 0), sq(2, 0)
    yield "Succession in a Succession", scene(P.Succession(a.animate(run_time=0.1).shift(P.UP), P.Succession(
        b.animate(run_time=0.1).shift(P.UP), c.animate(run_time=0.1).shift(P.UP))), a, b, c)
    a, b = sq(-2, 0), sq(0, 0)
    yield "Circumscribe in an AnimationGroup", scene(P.AnimationGroup(P.Circumscribe(a), b.animate.shift(P.UP)), a, b)
    a, b = sq(-2, 0), sq(0, 0)
    yield "a Succession with a remover before its last member", scene(P.Succession(
        P.FadeOut(a, run_time=0.5), b.animate(run_time=0.5).shift(P.UP)), a, b)
    a = sq(-2, 0)
    yield "Blink", scene(P.Blink(a), a)
    a, path = sq(-2, 0), P.Line(P.LEFT, P.RIGHT)
    yield "a short MoveAlongPath before a writer of its path", scene(TL.Parallel(
        P.MoveAlongPath(a, path, run_time=0.5, rate_func=P.linear),
        path.animate(run_time=1, rate_func=P.squish_rate_func(P.linear, 0.8, 0.9)).shift(P.UP)), a, path)


if __name__ == "__main__":
    label = sys.argv[1]
    for name, s in shapes():
        try:
            print(f"{label} {name}: {hashlib.sha256(versionless(s.to_wire())).hexdigest()}")
        except Exception as e:  # noqa: BLE001
            print(f"{label} {name}: refused: {type(e).__name__}: {str(e).split(': ', 1)[-1][:200]}")

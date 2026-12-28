"""What follows a group follows what is in it, and what follows an object goes over to what takes its place."""

import numpy as np
import pytest

import palladion as P
from palladion.animation.tests.golden import Evaluated


def _follow(which, final=False):
    """`dot` follows a square and a circle, and a triangle takes the square's place; `final`: it follows the triangle and
    the circle from the start, the one drawn as the square is until then."""
    p = P.Square().shift(2 * P.LEFT)
    r = P.Circle().shift(3 * P.RIGHT)
    t = P.Triangle().shift(P.LEFT + 2 * P.UP)
    shown = P.VGroup(p, r)
    owner, first = (P.Group(t, r), t) if final else (shown, p)
    dot = P.Line(expression_points=True, key="dot") if which == "ends" else P.Dot(2 * P.DOWN, key="dot")
    scene = P.Scene(fps=10)
    scene.add(shown, dot)
    before = []
    if which in ("always", "gone", "still_read", "chain_gone", "parallel_gone"):
        dot.always.next_to(owner, P.UP)
        if which != "always":
            before.append(P.FadeOut(dot))
        if which in ("still_read", "chain_gone"):
            other = P.Dot()
            other.always.next_to(dot, P.RIGHT)
            scene.add(other)
            if which == "chain_gone":
                before.insert(0, P.FadeOut(other))
    elif which == "nested":
        dot.next_to(P.Group(owner).live, P.UP)
    elif which == "wrapped":
        dot.next_to(P.Group(owner.live), P.UP)
    elif which == "alias":
        dot.next_to(P.Group(first.live, r.live), P.UP)
    elif which == "move":
        dot.always.move_to(owner)
    elif which == "align":
        dot.always.align_to(owner, P.UP)
    elif which == "centre":
        dot.move_to(owner.live.get_center())
    elif which == "box":
        dot.shift(owner.live.width * P.UP)
    elif which == "ends":
        x, y, _ = owner.live.get_center()
        dot.put_start_and_end_on(P.DOWN, (x, y, 0))
    else:
        dot.always.next_to(r, P.UP)
    play = P.ReplacementTransform(p, t)
    if which == "parallel_gone":
        scene.timeline = P.Parallel(*before, P.Sequential(P.Wait(2), play))
    else:
        scene.timeline = P.Sequential(*before, play, t.animate.shift(P.UP))
    return scene


def _drawn(pld_ir, which, final):
    ev = Evaluated(pld_ir.exe, _follow(which, final), pld_ir.tmp, name=f"{which}-{final}")
    return [ev.points("dot", f) for f in range(len(ev.frames))]


@pytest.mark.parametrize("which", ["always", "nested", "wrapped", "alias", "move", "align", "centre", "box",
                                   "ends", "still_read"])
def test_a_follower_of_a_group_goes_over_to_what_takes_a_members_place(which, pld_ir):
    begins = 10 if which == "still_read" else 0  # till then the triangle stands elsewhere, unseen
    for frame, (went, was) in enumerate(zip(*(_drawn(pld_ir, which, final) for final in (False, True)), strict=True)):
        if frame >= begins:
            np.testing.assert_allclose(went, was, atol=1e-9, err_msg=str(frame))


def test_it_goes_where_manims_updater_does(pld_ir):
    # Manim 0.20.1, Cairo, 10 fps: dot.add_updater(lambda d: d.next_to(owner, UP)).
    # Dot centres from the renderer immediately before drawing.
    release = {0: (0.5, 1.33), 5: (0.7834936490538901, 2.33), 10: (1.0669872981077806, 3.33),
               15: (1.0669872981077806, 3.83), 19: (1.0669872981077806, 4.318553420461303)}
    drawn = _drawn(pld_ir, "always", False)
    for frame, expected in release.items():
        centre = (drawn[frame].max(0)[:2] + drawn[frame].min(0)[:2]) / 2
        np.testing.assert_allclose(centre, expected, atol=1e-6)


@pytest.mark.parametrize("which", ["gone", "sibling"])
def test_a_follower_gone_before_the_edit_or_reading_only_a_sibling_builds(which):
    assert _follow(which).to_wire()


def test_a_chain_of_followers_removed_before_the_replacement_builds():
    assert _follow("chain_gone").to_wire()


def test_the_solve_proves_the_follower_gone_on_a_parallel_branch(needs_solver):
    assert _follow("parallel_gone").to_wire()


def test_a_live_read_of_the_paint_goes_over_too(pld_ir):
    def make(final):
        p, t = P.Square(fill_opacity=0.2), P.Triangle(fill_opacity=0.8)
        dot = P.Dot(key="follower")
        dot.shift(P.UP * (t if final else p).live.get_fill_opacity())
        scene = P.Scene(fps=10)
        scene.add(P.VGroup(p, P.Circle()), dot)
        scene.timeline = P.Sequential(P.ReplacementTransform(p, t), P.Wait(1))
        return scene

    for final in (False, True):
        ev = Evaluated(pld_ir.exe, make(final), pld_ir.tmp, name=str(final))
        for frame, paint in ((0, 0.2), (5, 0.5), (10, 0.8), (15, 0.8)):
            pts = ev.points("follower", frame)
            assert (pts.max(0)[1] + pts.min(0)[1]) / 2 == pytest.approx(paint)


def test_a_follower_of_an_equation_follows_what_takes_a_parts_place(pld_ir):
    from palladion.mobject.typeset import using_measure_provider
    from palladion.tex.tests.conftest import FakeStructures

    with using_measure_provider(FakeStructures()):
        eq, dot = P.MathTex("a", "+", "b"), P.Dot()
        dot.always.next_to(eq, P.UP)
        s = P.Scene(fps=10)
        s.add(eq, dot)
        s.timeline = P.Sequential(P.ReplacementTransform(eq[0], P.Triangle()), P.Wait(1))
        s.to_wire()

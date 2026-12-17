"""A live follower reads a group's box, not a frozen list of its authored parts."""

import numpy as np
import pytest

import palladion as P
from palladion.animation.tests.golden import Evaluated
from palladion.timeline.owners import OwnerRefused


def _follow(which):
    p = P.Square().shift(2 * P.LEFT)
    r = P.Circle().shift(3 * P.RIGHT)
    t = P.Triangle().shift(P.LEFT + 2 * P.UP)
    owner = P.VGroup(p, r)
    dot = P.Line(expression_points=True) if which == "ends" else P.Dot(2 * P.DOWN, key="dot")
    scene = P.Scene(fps=10)
    scene.add(owner, dot)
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
        dot.next_to(P.Group(p.live, r.live), P.UP)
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
    elif which == "sibling":
        dot.always.next_to(r, P.UP)
    else:
        dot.always.next_to(P.Group(t, r), P.UP)
    play = P.ReplacementTransform(p, t)
    if which == "parallel_gone":
        scene.timeline = P.Parallel(*before, P.Sequential(P.Wait(2), play))
    else:
        scene.timeline = P.Sequential(*before, play, t.animate.shift(P.UP))
    return scene


@pytest.mark.parametrize("which", ["always", "nested", "wrapped", "alias", "move", "align", "centre", "box",
                                   "ends", "still_read"])
def test_a_live_follower_cannot_keep_reading_the_original_list(which):
    with pytest.raises(NotImplementedError, match="LIVE_OWNER.*ReplacementTransform.*moving member.*fresh Group"):
        _follow(which).to_wire()


def test_reading_the_final_members_from_the_start_builds_and_follows_the_target(pld_ir):
    # Manim 0.20.1, Cairo, 10 fps: dot.add_updater(lambda d: d.next_to(owner, UP)).
    # Dot centres from the renderer immediately before drawing. The remedy
    # gives up the motion during the replacement, but not the later tracking.
    ev = Evaluated(pld_ir.exe, _follow("final"), pld_ir.tmp)
    release = {0: (0.5, 1.33), 5: (0.7834936490538901, 2.33), 10: (1.0669872981077806, 3.33),
               15: (1.0669872981077806, 3.83), 19: (1.0669872981077806, 4.318553420461303)}
    for frame, expected in release.items():
        pts = ev.points("dot", frame)
        centre = (pts.max(0)[:2] + pts.min(0)[:2]) / 2
        if frame < 10:
            assert not np.allclose(centre, expected)
            expected = release[10]
        np.testing.assert_allclose(centre, expected, atol=1e-6)


@pytest.mark.parametrize("which", ["gone", "sibling"])
def test_a_follower_gone_before_the_edit_or_reading_only_a_sibling_builds(which):
    assert _follow(which).to_wire()


def test_a_chain_of_followers_removed_before_the_replacement_builds():
    assert _follow("chain_gone").to_wire()


def test_the_solve_proves_the_follower_gone_on_a_parallel_branch(needs_solver):
    assert _follow("parallel_gone").to_wire()


def test_a_live_paint_read_uses_the_replaced_member_not_the_owners_paint(pld_ir):
    def make(final):
        p, t = P.Square(fill_opacity=0.2), P.Triangle(fill_opacity=0.8)
        dot = P.Dot(key="follower")
        dot.shift(P.UP * (t if final else p).live.get_fill_opacity())
        scene = P.Scene(fps=10)
        scene.add(P.VGroup(p, P.Circle()), dot)
        scene.timeline = P.Sequential(P.ReplacementTransform(p, t), P.Wait(1))
        return scene

    with pytest.raises(NotImplementedError, match="LIVE_OWNER.*paint.*read the replacement target.*in-flight"):
        make(False).to_wire()
    ev = Evaluated(pld_ir.exe, make(True), pld_ir.tmp)
    for frame in (0, 5, 10):
        pts = ev.points("follower", frame)
        assert (pts.max(0)[1] + pts.min(0)[1]) / 2 == pytest.approx(0.8)


def test_an_equation_read_before_its_parts_are_declared_also_refuses():
    from palladion.mobject.typeset import using_measure_provider
    from palladion.tex.tests.conftest import FakeStructures

    with using_measure_provider(FakeStructures()):
        eq, dot = P.MathTex("a", "+", "b"), P.Dot()
        dot.always.next_to(eq, P.UP)
        s = P.Scene(fps=10)
        s.add(eq, dot)
        s.timeline = P.Sequential(P.ReplacementTransform(eq[0], P.Triangle()), P.Wait(1))
        with pytest.raises(NotImplementedError, match="LIVE_OWNER.*MathTex"):
            s.to_wire()


def test_matching_still_requires_its_original_collection():
    p, r, t = P.Square(), P.Circle(), P.Triangle()
    owner = P.VGroup(p, r)
    scene = P.Scene(fps=10)
    scene.add(owner)
    match = P.TransformMatchingShapes(owner, P.VGroup(P.Triangle(), P.Circle()))
    scene.timeline = P.Sequential(P.ReplacementTransform(p, t), match)
    with pytest.raises(OwnerRefused, match="TransformMatchingShapes"):
        scene.to_wire()

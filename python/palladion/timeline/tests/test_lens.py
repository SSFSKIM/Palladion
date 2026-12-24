"""What an object is made of when an animation of it begins: what a `Transform` made of it and of its parts, and what
took the place of a part of a group."""

from __future__ import annotations

import pytest

import palladion as P
from palladion.animation.tests.golden import Evaluated, drawers
from palladion.animation.tests.ink import apart, ink
from palladion.rate import linear
from palladion.timeline import Scene, Sequential
from palladion.timeline.compile import Compiler

SAME = 1e-4  # of one drawing sampled twice


def scene_of(*added, timeline, fps=10) -> Scene:
    scene = Scene(fps=fps)
    scene.add(*added)
    scene.timeline = timeline
    return scene


def look(ev, frame, *of) -> list:
    """The strongest opacity of each outline seen of `of`."""
    return [pytest.approx(max(s[3], s[7]), abs=1e-6) for _, _, s in ink(ev, frame, *of)]


@pytest.mark.parametrize("sequence", [Sequential, P.Succession])
def test_a_later_change_begins_as_the_first_left_it_not_as_either_was_made(sequence, pld_ir, tmp_path):
    a, b, c = P.Circle(), P.VGroup(P.Dot(P.LEFT), P.Square(), P.Triangle()), P.Square().shift(P.UP)
    t, u = P.Transform(a, b), P.Transform(a, c, rate_func=linear)
    ev = Evaluated(pld_ir.exe, scene_of(a, timeline=sequence(t, u, P.FadeOut(a, rate_func=linear), P.Wait(.1))), tmp_path)
    assert len(drawers(t)) == 3 and drawers(u) == drawers(t)  # the target is now the shorter side
    assert a.family_nodes() == [a.node]
    assert apart(ev, 10, a, b) < SAME and look(ev, 15, a) == [1, .5, .5] and apart(ev, 20, a, c) < SAME
    assert look(ev, 25, a) == [.5] and not ink(ev, 30, a)


@pytest.mark.parametrize("side", ["left", "right"])
def test_what_an_empty_object_became_goes_with_every_group_that_holds_it(side, pld_ir, tmp_path):
    empty, x, y = P.VGroup(), P.Circle(), P.Square()
    groups = {"left": P.VGroup(empty, x), "right": P.VGroup(y, empty)}
    change = P.Transform(empty, P.Triangle())
    ev = Evaluated(pld_ir.exe, scene_of(*groups.values(), timeline=Sequential(
        change, P.FadeOut(groups[side], rate_func=linear), P.Wait(.1))), tmp_path)
    [drawn] = drawers(change)
    assert apart(ev, 10, drawn, P.Triangle()) < SAME
    gone, stays = (x, y) if side == "left" else (y, x)
    assert look(ev, 15, drawn) == look(ev, 15, gone) == [.5] and look(ev, 15, stays) == [1]
    assert not ink(ev, 20, drawn, gone) and len(ink(ev, 20)) == 1
    assert not empty.submobjects


@pytest.mark.parametrize("named", ["the group", "the member"])
def test_a_member_of_another_group_is_what_the_change_paired_it_with(named, pld_ir, tmp_path):
    x, y = P.Dot(), P.Circle()
    source, other = P.VGroup(x, y), P.VGroup(y)
    to = P.VGroup(P.Square().shift(3 * P.LEFT), P.Dot(), P.Triangle().shift(3 * P.RIGHT))
    ev = Evaluated(pld_ir.exe, scene_of(source, timeline=Sequential(  # x is taken twice, as Manim repeats it
        P.Transform(source, to), P.FadeOut(other if named == "the group" else y), P.Wait(.1))), tmp_path)
    assert apart(ev, 10, source, to) < SAME and apart(ev, 10, y, to[2]) < SAME
    assert apart(ev, 20, source, to[0], to[1]) < SAME and not ink(ev, 20, y)


def test_a_replacement_writes_into_one_plain_group_only_at_cleanup():
    x, y, z = P.Square(), P.Circle(), P.Triangle()
    g, also = P.VGroup(x, y), P.VGroup(x)
    replace = P.ReplacementTransform(x, z)
    inside, after = P.Indicate(g), P.FadeOut(g)
    # The default Succession makes its own Group(x, g); replace would
    # write x there instead of in g. Choose the list whose edit we observe.
    lens = Compiler(scene_of(g, timeline=Sequential(P.Succession(replace, inside, group=g), after))).lens
    # the replacement hands over at its own end, before the Indicate
    assert lens.at(inside, g).nodes == (z.node, y.node)
    assert lens.at(after, g).nodes == (z.node, y.node)
    assert lens.at(after, also).nodes == (x.node,)
    assert g.submobjects == [x, y]


def test_an_object_that_changes_its_shape_fades_meanwhile(pld_ir, tmp_path):
    a = P.Circle()
    ev = Evaluated(pld_ir.exe, scene_of(a, timeline=Sequential(P.Parallel(
        P.Transform(a, P.Circle(3), rate_func=linear), P.FadeOut(a, rate_func=linear)), P.Wait(.1))), tmp_path)
    assert apart(ev, 5, a, P.Circle(2)) < SAME and look(ev, 5, a) == [.5] and not ink(ev, 10)


def test_a_member_that_changes_after_the_whole_goes_on_from_there(pld_ir, tmp_path):
    x, y = P.Circle(), P.Square()
    parent, to, last = P.VGroup(x, y), P.VGroup(P.Square().shift(2 * P.LEFT), P.Circle().shift(2 * P.RIGHT)), P.Triangle()
    member = P.Transform(y, last)
    ev = Evaluated(pld_ir.exe, scene_of(parent, timeline=Sequential(
        P.Transform(parent, to), P.Indicate(y), member, P.FadeOut(parent, rate_func=linear), P.Wait(.1))), tmp_path)
    assert drawers(member) == [y.node]
    assert apart(ev, 20, parent, to) < SAME and apart(ev, 20, x, to[0]) < SAME
    assert apart(ev, 30, parent, to[0], last) < SAME and look(ev, 35, parent) == [.5, .5] and not ink(ev, 40)


def test_a_group_with_a_replaced_member_changes_its_shape_and_has_another_replaced(pld_ir, tmp_path):
    x, y, z, w = P.Square(), P.Circle(), P.Triangle(), P.Dot(2 * P.LEFT)
    g, to = P.VGroup(x, y), P.VGroup(P.Circle(), P.Triangle().shift(2 * P.RIGHT))
    above = [h.copy().shift(P.UP) for h in (w, to[1])]
    ev = Evaluated(pld_ir.exe, scene_of(g, timeline=Sequential(
        P.ReplacementTransform(x, z), P.Transform(g, to), P.ReplacementTransform(z, w),
        g.animate(rate_func=linear).shift(P.UP), P.Wait(.1))), tmp_path)
    assert apart(ev, 20, w, to[0]) < SAME and apart(ev, 20, y, to[1]) < SAME  # w stands in z's place by then
    assert not ink(ev, 30, x, z) and apart(ev, 30, w, w) < SAME
    assert apart(ev, 40, w, above[0]) < SAME and apart(ev, 40, y, above[1]) < SAME and len(ink(ev, 40)) == 2

"""Transforms of a live place compose in the package, including at the cuts."""

import random

import numpy as np
import pytest

import palladion as P
from palladion import expr as X
from palladion.animation.tests.golden import Evaluated, look
from palladion.animation.tests.ink import corners, outlines
from palladion.animation.tests.test_transform_owned_build import _run
from palladion.animation.tests.test_transform_typeset_build import daemon, release  # noqa: F401
from palladion.core import PLACING


def center(ev, key, frame):
    pts = ev.points(key, frame)
    return (pts.min(0) + pts.max(0)) / 2


def test_maps_compose_on_the_input_not_the_captured_point(pld_ir):
    s = P.Scene(fps=10)
    t = P.ValueTracker(0.)
    d = P.Dot((t.value, 0., 0.), key="d")
    label = P.Dot(key="label")
    label.always.next_to(d, P.UP, buff=.34)
    s.add(t, d, label)
    s.play(d.animate(rate_func=P.linear).shift(P.UP))
    at_shift = d.get_center()
    s.play(P.Rotate(d, np.pi / 2, about_point=P.ORIGIN, rate_func=P.linear),
           t.animate(rate_func=P.linear).set_value(1))
    at_turn = d.get_center()
    s.play(P.Indicate(d), t.animate(rate_func=P.linear).set_value(2))
    s.play(d.animate(rate_func=P.there_and_back).shift(P.RIGHT), t.animate(rate_func=P.linear).set_value(3))
    at_end = d.get_center()
    s.wait(.2)
    ev = Evaluated(pld_ir.exe, s, pld_ir.tmp)
    for f in range(43):
        u = min(1, max(0, (f - 10)/10))
        angle = u * np.pi / 2
        x, y = min(3, max(0, (f-10)/10)), min(1, f/10)
        expected = (x*np.cos(angle) - y*np.sin(angle), y*np.cos(angle) + x*np.sin(angle), 0.)
        if 30 < f < 40:
            expected += float(P.there_and_back((f-30)/10)) * P.RIGHT
        assert center(ev, "d", f) == pytest.approx(expected), f
        if not (10 < f < 20 or 20 < f < 30):
            assert center(ev, "label", f) == pytest.approx(expected + .5 * P.UP), f
    assert at_shift == pytest.approx([0, 1, 0])
    assert at_turn == pytest.approx([-1, 1, 0])
    assert at_end == pytest.approx([-1, 3, 0])


@pytest.mark.parametrize("kind", ["scale", "stretch"])
def test_a_group_maps_future_positions_about_one_pivot(pld_ir, kind):
    s = P.Scene(fps=10)
    t = P.ValueTracker(1.)
    dot = P.Dot((t.value, 0., 0.), key="d")
    mate = P.Dot(P.LEFT, key="mate")
    s.add(t, dot, mate)
    group = P.VGroup(mate, dot)
    move = group.animate(rate_func=P.linear)
    s.play(move.scale(2) if kind == "scale" else move.stretch(2, 0),
           t.animate(rate_func=P.linear).set_value(2))
    s.play(t.animate(rate_func=P.linear).set_value(3))
    s.wait(.1)
    ev = Evaluated(pld_ir.exe, s, pld_ir.tmp)
    for f in range(22):
        factor = min(2, 1 + f/10)
        assert center(ev, "d", f)[0] == pytest.approx(factor * min(3, 1 + f/10)), f
        assert center(ev, "mate", f)[0] == pytest.approx(-factor), f


def test_absolute_placement_holds_only_the_axes_it_sets(pld_ir):
    s = P.Scene(fps=10)
    t = P.ValueTracker(0.)
    d = P.Dot((t.value, t.value, 0), key="d")
    s.add(d, t)
    s.play(d.animate.set_x(4))
    s.play(t.animate.set_value(1))
    s.play(d.animate.move_to(P.UP))
    s.play(t.animate.set_value(2))
    s.play(d.animate.shift(P.LEFT))
    s.wait(.1)
    ev = Evaluated(pld_ir.exe, s, pld_ir.tmp)
    for f, x, y in [(5, 2, 0), (10, 4, 0), (20, 4, 1), (25, 2, 1), (30, 0, 1), (40, 0, 1), (51, -1, 1)]:
        assert center(ev, "d", f) == pytest.approx([x, y, 0]), f


def test_two_ways_of_placing_the_same_mark_move_exactly_once(pld_ir):
    s = P.Scene(fps=10)
    t = P.ValueTracker(0.)
    ax = P.Axes((-2, 2), (-2, 2), x_length=4, y_length=4, tips=False)
    g = ax.plot(lambda x: x)
    a = P.Dot(ax.c2p(t.value, t.value), key="plain")
    b = P.Dot(ax.live.i2gp(t.value, g.live), key="live")
    s.add(t, ax, g, a, b)
    s.play(P.VGroup(ax, g, a, b).animate(rate_func=P.linear).shift(P.UP))
    s.play(t.animate(rate_func=P.linear).set_value(1))
    s.wait(.1)
    ev = Evaluated(pld_ir.exe, s, pld_ir.tmp)
    for f in range(22):
        x = min(1, max(0, (f-10)/10))
        for key in ("plain", "live"):
            assert center(ev, key, f) == pytest.approx([x, x + min(1, f/10), 0]), (key, f)


def test_an_anchor_grouped_with_its_label_does_not_move_the_label_twice(pld_ir):
    s = P.Scene(fps=10)
    t = P.ValueTracker(1)
    d, label = P.Dot((t.value, 0., 0.)), P.Dot(key="label")
    label.always.next_to(d, P.UP, buff=.34)
    s.add(t, d, label)
    s.play(P.VGroup(label, d).animate(rate_func=P.linear).shift(P.UP), t.animate(rate_func=P.linear).set_value(2))
    s.wait(.1)
    ev = Evaluated(pld_ir.exe, s, pld_ir.tmp)
    for f in range(12):
        u = min(1, f/10)
        assert center(ev, "label", f) == pytest.approx([1 + u, .5 + u, 0]), f


def test_a_live_scale_and_an_instant_shift_keep_their_factors(pld_ir):
    s = P.Scene(fps=10)
    t = P.ValueTracker(1)
    d = P.Dot((t.value, 0., 0.), key="d")
    d.node.scale = (t.value, t.value, 1.)
    s.add(t, d)
    s.play(d.animate(run_time=0).shift(P.UP))
    s.play(d.animate(rate_func=P.linear).scale(2))
    s.play(t.animate(rate_func=P.linear).set_value(2))
    s.wait(.1)
    ev = Evaluated(pld_ir.exe, s, pld_ir.tmp)
    for f in range(22):
        u = min(2, max(1, f/10))
        assert center(ev, "d", f) == pytest.approx([u, 1, 0]), f
        assert ev.prop("d", "scale", f)[0] == pytest.approx(u * min(2, 1 + f/10)), f


@pytest.mark.parametrize("instant", [False, True])
def test_line_set_absolute_and_post_edit_reads(pld_ir, instant):
    t = P.ValueTracker(0.)
    line = P.Line(P.LEFT, P.RIGHT, key="line").shift((t.value, 0, 0))
    s = P.Scene(fps=10)
    s.add(t, line)
    s.play(line.animate(run_time=0 if instant else 1).put_start_and_end_on(P.DOWN, P.UP))
    s.play(t.animate.set_value(2))
    s.wait(.1)
    ev = Evaluated(pld_ir.exe, s, pld_ir.tmp)
    np.testing.assert_allclose(ev.points("line", -1)[[0, -1]], [P.DOWN, P.UP], atol=1e-9)


@pytest.mark.parametrize("layout", ["arrange", "to_edge"])
def test_a_layout_of_live_members_moves_like_a_layout_of_still_members(pld_ir, layout):
    s = P.Scene(fps=10)
    t = P.ValueTracker(0.)
    rows = [P.VGroup(P.Square(1).shift(P.LEFT), P.Dot((2., y, 0.), key=key))
            for key, y in (("still", 0.), ("bound", t.value))]
    s.add(t, *rows)
    for row in rows:
        s.play(row.animate.arrange(P.RIGHT, buff=.25) if layout == "arrange" else row.animate.to_edge(P.UP))
    s.play(t.animate.set_value(1))
    s.wait(.1)
    ev = Evaluated(pld_ir.exe, s, pld_ir.tmp)
    assert center(ev, "bound", 20) == pytest.approx(center(ev, "still", 20))
    assert center(ev, "bound", -1) == pytest.approx(center(ev, "still", -1) + P.UP)


def test_solver_order_not_authored_order_and_recompile(pld_ir):
    t = P.ValueTracker(1.)
    d = P.Dot((t.value, 0., 0.), key="dot")
    s = P.Scene(fps=10)
    s.add(t, d)
    first = d.animate.shift(P.RIGHT)
    second = d.animate.scale(2, about_point=P.ORIGIN).at(first.end)
    s.timeline = P.Sequential(P.Parallel(second, first), t.animate.set_value(2), P.Wait(.1))
    assert s.to_wire() == s.to_wire()
    ev = Evaluated(pld_ir.exe, s, pld_ir.tmp)
    assert center(ev, "dot", -1) == pytest.approx([6, 0, 0])


@pytest.mark.parametrize("verb", ["set_x", "move_to", "scale"])
def test_instant_placement_at_a_cut(pld_ir, verb):
    t = P.ValueTracker(0.)
    d = P.Dot((t.value, 0., 0.), key="d")
    s = P.Scene(fps=10)
    s.add(t, d)
    s.play(t.animate.set_value(1))
    s.play(getattr(d.animate(run_time=0), verb)(2 if verb != "move_to" else 2*P.RIGHT))
    s.play(t.animate.set_value(3))
    s.wait(.1)
    ev = Evaluated(pld_ir.exe, s, pld_ir.tmp)
    assert center(ev, "d", -1) == pytest.approx([3 if verb == "scale" else 2, 0, 0])


def test_move_to_respects_the_coordinate_mask_and_does_not_freeze_the_rest(pld_ir):
    s = P.Scene(fps=10)
    t = P.ValueTracker(0.)
    d = P.Dot((t.value, t.value, 0.), key="d")
    s.add(t, d)
    s.play(d.animate.move_to(P.UP, coor_mask=(0, 1, 0)))
    s.play(t.animate.set_value(2))
    s.wait(.1)
    ev = Evaluated(pld_ir.exe, s, pld_ir.tmp)
    assert center(ev, "d", -1) == pytest.approx([2, 1, 0])


def test_an_accent_beside_a_move_of_the_same_property_does_not_hide_it(pld_ir):
    s = P.Scene(fps=10)
    t = P.ValueTracker(0.)
    d = P.Dot((t.value, 0., 0.), key="d")
    s.add(t, d)
    s.play(d.animate(rate_func=P.linear).shift(P.RIGHT), P.Indicate(d))
    s.wait(.2)
    ev = Evaluated(pld_ir.exe, s, pld_ir.tmp)
    for f in range(12):
        assert center(ev, "d", f) == pytest.approx([min(f / 10, 1), 0, 0]), f


def test_a_turn_out_of_the_plane_uses_the_whole_groups_pivot(pld_ir):
    t = P.ValueTracker(1.)
    d, mate = P.Dot((0., t.value, 0.), key="d"), P.Dot(P.DOWN)
    s = P.Scene(fps=10)
    s.add(t, d, mate)
    s.play(P.Rotate(P.VGroup(d, mate), np.pi / 2, axis=P.RIGHT))
    s.play(t.animate.set_value(2))
    s.wait(.1)
    ev = Evaluated(pld_ir.exe, s, pld_ir.tmp)
    assert center(ev, "d", -1) == pytest.approx([0, 0, 2])


def test_an_indication_returns_without_a_step_in_a_changing_size(pld_ir):
    t, d = P.ValueTracker(1.), P.Dot(key="d")
    d.node.scale = (t.value, t.value, 1.)
    s = P.Scene(fps=10)
    s.add(t, d)
    s.play(P.Indicate(d), t.animate(rate_func=P.linear).set_value(2))
    s.wait(.1)
    ev = Evaluated(pld_ir.exe, s, pld_ir.tmp)
    for f in range(11):
        u = f / 10
        expected = (1 + u) * (1 + .2 * float(P.there_and_back(u)))
        assert ev.prop("d", "scale", f)[0] == pytest.approx(expected)


def _played(pld_ir, t, *shown):
    s = P.Scene(fps=10)
    s.add(t, *shown)
    return s, lambda: Evaluated(pld_ir.exe, s, pld_ir.tmp)


def test_a_follower_of_one_coordinate_is_moved_in_the_other(pld_ir):
    t = P.ValueTracker(1.)
    d = P.Dot((t.value, 0., 0.), key="d")
    below = P.Dot((d.live.get_x(), -1., 0.), key="below")
    s, build = _played(pld_ir, t, d, below)
    s.play(P.VGroup(d, below).animate.shift(P.UP + P.RIGHT))
    s.play(P.VGroup(d, below).animate.scale(2, about_point=P.ORIGIN))
    s.play(t.animate.set_value(2))
    s.wait(.1)
    ev = build()
    assert center(ev, "below", 10) == pytest.approx([2, 0, 0])
    assert center(ev, "d", 20) == pytest.approx([4, 2, 0])
    assert center(ev, "d", -1) == pytest.approx([6, 2, 0])
    assert center(ev, "below", -1) == pytest.approx([6, 0, 0])


def test_a_follower_whose_size_alone_is_read_is_moved_whole(pld_ir):
    t = P.ValueTracker(1.)
    d = P.Square(1., key="d")
    d.node.scale = (t.value, t.value, 1.)
    mark = P.Dot((d.live.get_right()[0] - d.live.get_left()[0], 0., 0.), key="mark")
    s, build = _played(pld_ir, t, d, mark)
    s.play(P.VGroup(d, mark).animate.shift(P.RIGHT))
    s.play(t.animate.set_value(2))
    s.wait(.1)
    assert center(build(), "mark", -1) == pytest.approx([3, 0, 0])


def test_a_follower_of_what_was_placed_first_is_then_moved_by_itself(pld_ir):
    t = P.ValueTracker(1.)
    d = P.Dot((t.value, 0., 0.), key="d")
    label = P.Dot(key="label")
    label.always.next_to(d, P.UP, buff=.34)
    s, build = _played(pld_ir, t, d, label)
    s.play(label.animate.move_to(3 * P.UP))
    s.play(P.VGroup(d, label).animate.shift(P.RIGHT))
    s.wait(.1)
    assert center(build(), "label", -1) == pytest.approx([1, 3, 0])


def _laid_out(pld_ir, s):
    """The scene built with the layout stage, which places a row's items."""
    return _run(s, pld_ir.tmp, pld_ir.exe)


def test_an_attachment_to_an_item_moves_once_with_its_row(pld_ir, release):  # noqa: F811
    t = P.ValueTracker(0.)
    a, b = P.Square(1., key="a"), P.Square(1., key="b")
    row = P.Flex(a, b, gap=.5)
    label = P.Dot(key="label")
    label.always.next_to(b, P.DOWN, buff=.25)
    s, build = _played(pld_ir, t, row, label)
    s.play(P.Group(row, label).animate.shift(2 * P.UP))
    s.play(P.Group(row, label).animate.shift(P.LEFT))
    s.wait(.1)
    ev = _laid_out(pld_ir, s)
    for f in range(22):
        assert center(ev, "label", f) == pytest.approx(center(ev, "b", f) + .83 * P.DOWN), f


def test_a_turn_that_mixes_a_followed_coordinate_with_a_free_one_is_refused(pld_ir):
    t = P.ValueTracker(1.)
    d = P.Dot((t.value, 0., 0.), key="d")
    below = P.Dot((d.live.get_x(), -1., 0.), key="below")
    s, build = _played(pld_ir, t, d, below)
    s.play(P.Rotate(P.VGroup(d, below), np.pi / 2, about_point=P.ORIGIN))
    with pytest.raises(NotImplementedError, match="below.*follows.*x"):
        s.to_wire()


def test_an_angle_that_follows_another_turns_once(pld_ir):
    t = P.ValueTracker(0.)
    a, b = P.Square(1., key="a"), P.Square(1., key="b")
    a.node.angle = t.value
    b.node.angle = a.node.read("angle")
    s, build = _played(pld_ir, t, a, b)
    s.play(P.Rotate(P.VGroup(a, b), 1., about_point=P.ORIGIN))
    s.play(t.animate.set_value(.5))
    s.wait(.1)
    ev = build()
    assert ev.prop("a", "angle", -1)[0] == pytest.approx(1.5)
    assert ev.prop("b", "angle", -1)[0] == pytest.approx(1.5)


@pytest.mark.parametrize("first", [None, lambda g: g.shift(P.UP), lambda g: g.scale(1.5).rotate(.6)], ids=["", "moved", "turned"])
@pytest.mark.parametrize("move", [lambda g: g.scale(.5).shift(P.UP), lambda g: g.rotate(1.), lambda g: g.stretch(2, 0)],
                         ids=["size", "turn", "stretch"])
def test_what_stands_and_turns_as_another_shape_does_stays_on_it_however_both_move(pld_ir, first, move):
    shape, other = P.VGroup(P.Triangle(key="a"), P.Square(1.)).shift(2 * P.RIGHT), P.Square(.5).shift(3 * P.LEFT)
    line = shape[0].copy()
    line.node.key = "b"
    for prop in PLACING:
        setattr(line.node, prop, shape[0].node.read(prop) if prop == "angle" else tuple(
            shape[0].node.read(prop, k) for k in range(getattr(type(line.node), prop).components)))
    s, build = _played(pld_ir, P.ValueTracker(0.), shape, line, other)
    if first is not None:
        s.play(first(shape.animate), run_time=.3)
    s.play(move(P.VGroup(shape, line, other).animate), run_time=.3)
    s.wait(.1)
    ev = build()
    for f in range(len(ev.frames)):
        np.testing.assert_allclose(ev.points("b", f), ev.points("a", f), atol=1e-5, err_msg=str(f))
    assert np.abs(ev.points("a", -1) - ev.points("a", 0)).max() > .3


@pytest.mark.parametrize("chain, want", [
    (lambda a: a.set_x(3).rotate(np.pi / 2, about_point=P.ORIGIN), (-2, 3)),
    (lambda a: a.rotate(np.pi / 2, about_point=P.ORIGIN).set_x(3), (3, 2)),
    (lambda a: a.shift(P.RIGHT).move_to(P.UP).shift(P.LEFT), (-1, 1)),
    (lambda a: a.scale(2).shift(P.UP), (2, 3)),
    (lambda a: a.scale(2).scale(3, about_point=P.ORIGIN), (6, 6)),
    (lambda a: a.next_to(P.Dot(3 * P.RIGHT), P.LEFT, buff=.34), (2.5, 0)),
    (lambda a: a.to_edge(P.UP, buff=.42), (2, 3.5)),
])
@pytest.mark.parametrize("run_time", [1, 0])
def test_a_chain_places_and_maps_a_live_object_in_the_order_written(pld_ir, chain, want, run_time):
    t = P.ValueTracker(1.)
    d = P.Dot((t.value, t.value, 0.), key="d")
    s, build = _played(pld_ir, t, d)
    s.play(chain(d.animate(run_time=run_time)))
    s.play(t.animate.set_value(2))
    s.wait(.1)
    assert center(build(), "d", -1) == pytest.approx([*want, 0])


def test_a_group_of_one_keeps_its_members_binding(pld_ir):
    t = P.ValueTracker(0.)
    d = P.Dot((t.value, 0., 0.), key="d")
    s, build = _played(pld_ir, t, d)
    s.play(P.VGroup(d).animate.move_to(P.UP))
    s.play(t.animate.set_value(2))
    s.wait(.1)
    assert center(build(), "d", -1) == pytest.approx([2, 1, 0])


@pytest.mark.parametrize("make", [
    lambda: P.Arrow(P.LEFT, P.RIGHT, buff=0, key="it"),
    lambda: P.Line(P.LEFT, P.RIGHT, key="it").add_tip(),
    lambda: P.Axes((0, 2), (0, 2), x_length=2, y_length=2, key="it"),
])
@pytest.mark.parametrize("run_time", [0, 1])
def test_an_object_of_several_nodes_is_placed_as_one(pld_ir, make, run_time):
    t = P.ValueTracker(0.)
    it = make().shift((t.value, 0., 0.))
    s, build = _played(pld_ir, t, it)
    s.wait(.1)
    s.play(it.animate(run_time=run_time).rotate(np.pi).move_to(P.UP))
    s.play(t.animate.set_value(2))
    s.play(it.animate(run_time=run_time).shift(P.RIGHT))
    s.play(t.animate.set_value(3))
    s.wait(.1)
    ev = build()

    def box(ev, frame):
        return corners(np.concatenate([p for _, p, _ in outlines(ev, frame)]))

    lo, hi = box(ev, 0)
    now = box(ev, -1)
    assert now[1] - now[0] == pytest.approx(hi - lo, abs=1e-6)
    assert (now[0] + now[1]) / 2 == pytest.approx([1, 1, 0], abs=1e-6)


def test_a_part_with_a_driver_of_its_own_keeps_it_when_the_object_is_placed(pld_ir):
    t, u = P.ValueTracker(0.), P.ValueTracker(0.)
    box, mark = P.Square(2., key="box").shift((t.value, 0., 0.)), P.Dot(key="mark").shift((t.value + u.value, 0., 0.))
    box.add(mark)
    s, build = _played(pld_ir, t, u, box)
    s.play(box.animate.move_to(3 * P.UP))
    s.play(t.animate.set_value(2), u.animate.set_value(.5))
    s.wait(.1)
    ev = build()
    assert center(ev, "box", -1) == pytest.approx([0, 3, 0])
    assert center(ev, "mark", -1) == pytest.approx([.5, 3, 0])


@pytest.mark.parametrize("run_time", [0, .01])
def test_an_explicit_hold_on_an_instant_gives_the_binding_back(pld_ir, run_time):
    t = P.ValueTracker(0.)
    d = P.Dot((t.value, 0., 0.), key="d")
    s, build = _played(pld_ir, t, d)
    s.play(d.animate(run_time=run_time, suspend_mobject_updating=True).shift(P.UP))
    seen = d.get_center()
    s.play(t.animate.set_value(2))
    s.wait(.1)
    assert center(build(), "d", -1) == pytest.approx([2, 0, 0])
    assert seen == pytest.approx([0, 0, 0])


def _owned(member, **place):
    from palladion.core import Group
    from palladion.mobject import Owner

    group = Group()
    for prop, value in place.items():
        setattr(group, prop, value)
    return Owner(group, member)


def test_an_instant_measures_a_member_in_its_owners_frame(pld_ir):
    t = P.ValueTracker(1.)
    d = P.Dot(key="d")
    d.node.translation = (t.value, 0., 0.)
    s, build = _played(pld_ir, t, _owned(d, translation=(2., 0., 0.), angle=np.pi / 2, scale=(2., 2., 1.)))
    s.play(d.animate(run_time=0).move_to(P.RIGHT + P.UP))
    s.play(t.animate.set_value(3))
    s.wait(.1)
    assert center(build(), "d", -1) == pytest.approx([1, 1, 0])


def test_an_instant_places_a_rows_item_in_the_scene(pld_ir, release):  # noqa: F811
    t = P.ValueTracker(0.)
    a, d = P.Square(1.), P.Dot(key="d")
    d.node.translation = (0., t.value, 0.)
    s, _ = _played(pld_ir, t, P.Flex(a, d, gap=.5))
    s.play(d.animate(run_time=0).move_to(P.RIGHT))
    s.play(t.animate.set_value(1))
    s.wait(.1)
    assert center(_laid_out(pld_ir, s), "d", -1) == pytest.approx([1, 0, 0], abs=1e-6)


def test_an_instant_scale_of_a_group_measures_every_member_before_it(pld_ir):
    t = P.ValueTracker(1.)
    d, still = P.Dot((t.value, 0., 0.), key="d"), P.Dot(P.LEFT, key="still")
    s, build = _played(pld_ir, t, d, still)
    s.play(P.VGroup(d, still).animate(run_time=0).scale(2).shift(P.UP))
    s.play(t.animate.set_value(2))
    s.wait(.1)
    ev = build()
    assert center(ev, "still", -1) == pytest.approx([-2, 1, 0])
    assert center(ev, "d", -1) == pytest.approx([4, 1, 0])


# -- an instant scale or turn, whatever places the object ------------------------------------------
def _instant(pld_ir, play, *shown):
    s = P.Scene(fps=10)
    s.add(*shown)
    s.wait(.1)
    play(s)
    s.wait(.2)
    return s


@pytest.mark.parametrize("run_time", [0, .01])
@pytest.mark.parametrize("edit, want", [
    (lambda a, **k: a.animate(**k).scale(2), (1, 0)),
    (lambda a, **k: P.Rotate(a, 1., **k), (1, 0)),
    (lambda a, **k: a.animate(**k).scale(2).move_to(P.UP), (0, 1)),
    (lambda a, **k: a.animate(**k).rotate(1.).shift(P.UP), (1, 1)),
    (lambda a, **k: P.Rotate(a, 1., axis=P.UP, **k), (1, 0)),
])
@pytest.mark.parametrize("live", [False, True])
def test_an_instant_scale_or_turn_is_about_where_the_object_stood(pld_ir, edit, want, run_time, live):
    t = P.ValueTracker(1.)
    sq = P.Square(1., key="sq").shift((t.value, 0., 0.) if live else P.RIGHT)
    s = _instant(pld_ir, lambda s: s.play(edit(sq, run_time=run_time)), t, sq)
    ev = Evaluated(pld_ir.exe, s, pld_ir.tmp)
    assert center(ev, "sq", 0) == pytest.approx([1, 0, 0])
    assert center(ev, "sq", -1) == pytest.approx([*want, 0])


def test_instant_edits_at_one_cut_each_find_what_the_one_before_left(pld_ir):
    a, b = P.Square(1., key="a").shift(P.RIGHT), P.Square(1., key="b").shift(3 * P.RIGHT)

    def play(s):
        s.play(P.VGroup(a, b).animate(run_time=0).scale(2))          # 0 and 4, 2 wide
        s.play(a.animate(run_time=0).next_to(b, P.LEFT, buff=0))     # 2
        s.play(b.animate(run_time=0).rotate(np.pi / 4).shift(P.UP))  # 4, up 1
        s.play(P.VGroup(a, b).animate(run_time=0).scale(.5, about_point=P.ORIGIN))

    ev = Evaluated(pld_ir.exe, _instant(pld_ir, play, a, b), pld_ir.tmp)
    assert center(ev, "a", -1) == pytest.approx([1, 0, 0])
    assert center(ev, "b", -1) == pytest.approx([2, .5, 0])
    assert np.ptp(ev.points("b", -1), axis=0)[0] == pytest.approx(2 ** .5)


@pytest.mark.parametrize("live", [False, True])
def test_an_item_is_scaled_at_one_instant_where_its_row_puts_it(pld_ir, release, live):  # noqa: F811
    t = P.ValueTracker(0.)
    a, b = P.Square(1., key="a"), P.Square(1., key="b")
    if live:
        b.node.translation = (0., t.value, 0.)
    row = P.Flex(a, b, gap=.5)

    def play(s):
        s.play(row.animate(run_time=0).layout(gap=1.))
        s.play(b.animate(run_time=0).scale(2))
        s.play(P.Rotate(P.Group(row), np.pi, about_point=P.ORIGIN, run_time=0))

    ev = _laid_out(pld_ir, _instant(pld_ir, play, t, row))
    assert center(ev, "b", 0) == pytest.approx([.75, 0, 0])
    assert center(ev, "b", -1) == pytest.approx([-1, 0, 0], abs=1e-6)
    assert np.ptp(ev.points("b", -1), axis=0)[0] == pytest.approx(2)


def test_an_instant_turn_after_an_updater_finds_where_it_left_the_object(pld_ir):
    sq = P.Rectangle(width=2, height=1, key="sq").shift(P.RIGHT)
    s = P.Scene(fps=10)
    s.add(sq)
    s.play(P.Rotate(sq, .5, about_point=P.ORIGIN))
    s.play(P.VGroup(sq).animate(run_time=0).scale(2))
    s.wait(.1)
    ev = Evaluated(pld_ir.exe, s, pld_ir.tmp)
    assert center(ev, "sq", -1) == pytest.approx([np.cos(.5), np.sin(.5), 0])


@pytest.mark.parametrize("verb, args", [("put_start_and_end_on", (P.DOWN, P.UP)), ("set_angle", (1.,))])
def test_a_line_drawn_from_expressions_says_what_to_animate(verb, args):
    t = P.ValueTracker(1.)
    line = P.Line(P.LEFT, (t.value, 0., 0.))
    with pytest.raises(NotImplementedError, match="Animate what the ends follow"):
        getattr(line.animate, verb)(*args)


@pytest.mark.parametrize("off", [0., .6])
def test_two_moves_of_a_followed_place_add_up_where_each_only_carries_it(pld_ir, off):
    t = P.ValueTracker(0.)
    sq = P.VMobject(key="sq").set_points_as_corners([[off, 0, 0], [off + 1, 0, 0], [off + 1, 1, 0], [off, 0, 0]])
    sq.node.translation = (t.value, 0., 0.)
    s = P.Scene(fps=10)
    s.add(t, sq)
    s.play(t.animate(rate_func=P.linear).set_value(1), sq.animate(rate_func=P.linear, run_time=2).shift(2 * P.UP),
           P.Sequential(P.Wait(.5), sq.animate(rate_func=P.linear).shift(P.LEFT)),
           P.Sequential(P.Wait(1), P.Indicate(sq, rate_func=P.there_and_back)))
    s.play(t.animate(rate_func=P.linear).set_value(2))
    ev = Evaluated(pld_ir.exe, s, pld_ir.tmp)
    for f in range(30):
        at = [min(f / 10, 1) + max(f / 10 - 2, 0) - min(max(f / 10 - .5, 0), 1), min(f / 10, 2), 0]
        assert center(ev, "sq", f) == pytest.approx([off + .5 + at[0], .5 + at[1], 0]), f


def test_moves_of_a_followed_place_that_do_not_add_up_are_refused():
    t = P.ValueTracker(0.)
    sq = P.Square(key="sq").shift((t.value, 0., 0.))
    s = P.Scene(fps=10)
    s.add(t, sq)
    s.play(sq.animate.shift(P.UP), sq.animate.move_to(P.RIGHT))
    from palladion.ir.diagnostics import DiagnosticError

    with pytest.raises(DiagnosticError, match="PROPERTY_CONFLICT.*follows a value.*Sequential"):
        s.to_wire()


@pytest.mark.parametrize("first", [lambda g: g.scale(2), lambda g: g.shift(P.UP), lambda g: g.rotate(1.)],
                         ids=["scale", "shift", "turn"])
@pytest.mark.parametrize("then", [lambda g: g.to_corner(P.DR), lambda g: g.scale(.5, about_edge=P.RIGHT)], ids=["corner", "edge"])
def test_a_chain_places_a_group_by_where_a_member_that_follows_another_has_gone(pld_ir, first, then):
    ends = []
    for i, chained in enumerate((True, False)):
        a, b = P.Square(1, key="a").shift(P.LEFT), P.Square(.5, key="b")
        b.always.next_to(a, P.RIGHT, buff=1)
        g, s = P.VGroup(a, b), P.Scene(fps=10)
        s.add(g)
        for step in ((lambda x: then(first(x)),) if chained else (first, then)):
            s.play(step(g.animate))
        s.wait(.2)
        (folder := pld_ir.tmp / str(i)).mkdir()
        ev = Evaluated(pld_ir.exe, s, folder)
        ends.append([ev.points(k, len(ev.frames) - 1) for k in "ab"])
    for one, other in zip(*ends, strict=True):
        np.testing.assert_allclose(one, other, atol=1e-6)


def test_what_follows_an_object_that_a_play_took_off_another_goes_with_the_first_alone(pld_ir):
    a, b, c = (P.Square(1, key=k) for k in "abc")
    b.shift(a.live.get_center() + P.RIGHT)
    c.shift(b.live.get_center() + P.UP)
    s = P.Scene(fps=10)
    s.add(a, b, c)
    s.play(b.animate.move_to((1, 1, 0)))  # which ends its following of `a`
    s.play(P.VGroup(c, a).animate(run_time=0).scale(1.5, about_point=P.RIGHT))
    s.play(P.VGroup(a, b, c).animate.shift((1, .5, 0)).move_to(P.ORIGIN))
    s.wait(.1)
    ev = Evaluated(pld_ir.exe, s, pld_ir.tmp)
    assert center(ev, "c", 10) == pytest.approx([1, 3, 0])
    # the shift takes `c`, half as far again as `b`, to (2.5, 3.75): the middle of the three is then (1.5, 2.125)
    for key, at in (("a", [-1, -1.625, 0]), ("b", [.5, -.625, 0]), ("c", [.25, .5625, 0])):
        assert center(ev, key, 20) == pytest.approx(at, abs=1e-6), key


@pytest.mark.parametrize("held", [None, True], ids=["lasts", "given_back"])
@pytest.mark.parametrize("of", [lambda v: X.minimum(v, 0.), lambda v: X.where(v < 0, v, 0.), lambda v: 2 * X.floor(v / 2),
                                lambda v: X.maximum(v, -9.) * X.maximum(-v, 0.) / 4], ids=["held_at_most", "where", "step", "product"])
def test_what_a_value_comes_to_does_not_say_that_a_move_took_its_place_off_it(pld_ir, of, held):
    """A shift takes no coordinate off its value, though the value comes to one number over a range of it."""
    v = P.ValueTracker(-2.)
    d = P.Dot((of(v.value), 0, 0), key="d")
    s = P.Scene(fps=10)
    s.add(d, v)
    s.play(d.animate.shift(P.UP))
    read = [d.get_center()]
    s.play(d.animate(**{} if held is None else {"suspend_mobject_updating": held}).shift(P.UP))
    read.append(d.get_center())
    s.play(v.animate.set_value(-4.))
    read.append(d.get_center())
    s.wait(.1)
    x, y = [float(of(k)) for k in (-2., -4.)], 2 if held is None else 1
    assert np.allclose(read, [(x[0], 1, 0), (x[0], y, 0), (x[1], y, 0)])
    ev = Evaluated(pld_ir.exe, s, pld_ir.tmp)
    for frame, at in zip((10, 20, 30), read):
        assert center(ev, "d", frame) == pytest.approx(at, abs=1e-6), frame


def _beside(d, hold):
    first, then = d.animate.move_to(P.RIGHT), d.animate(suspend_mobject_updating=hold).shift(P.UP)
    return then.at(first.end), first


def _remapped(d, hold):  # written after the leaves
    first = P.Succession(d.animate.move_to(P.RIGHT), P.Wait(.5), rate_func=P.smooth)
    return P.Sequential(first, d.animate(suspend_mobject_updating=hold).shift(P.UP)),


def _with_an_instant(d, hold):
    return d.animate(suspend_mobject_updating=hold).shift(P.UP), d.animate(run_time=0).move_to(P.RIGHT)


@pytest.mark.parametrize("hold", [True, False])
@pytest.mark.parametrize("plays", [_beside, _remapped, _with_an_instant])
def test_a_placement_that_the_film_plays_first_is_first_wherever_the_script_writes_it(pld_ir, plays, hold):
    v = P.ValueTracker(-2.)
    d = P.Dot((v.value, 0, 0), key="d")
    s = P.Scene(fps=10)
    s.add(d, v)
    s.play(*plays(d, hold))
    assert np.allclose(d.get_center(), (1, 1, 0))
    s.play(v.animate.set_value(-4.))
    s.wait(.1)
    ev = Evaluated(pld_ir.exe, s, pld_ir.tmp)
    for frame in (len(ev.frames) - 11, len(ev.frames) - 1):
        assert center(ev, "d", frame) == pytest.approx((1, 1, 0), abs=1e-6), frame


def test_an_authors_animation_may_keep_its_own_subjects(pld_ir):
    from palladion.timeline.animation import Animation

    class Cut(Animation):
        introducer, remover = False, True

        def __init__(self, *mobjects):
            super().__init__(P.Group(*mobjects), run_time=0)
            self.subjects = mobjects

        def introduces(self):
            return ()

        def removes(self):
            return self.subjects

    v = P.ValueTracker(-2.)
    d, other = P.Dot((v.value, 0, 0), key="d"), P.Square()
    s = P.Scene(fps=10)
    s.add(d, v, other)
    s.play(d.animate.move_to(P.RIGHT))
    s.play(Cut(other), d.animate.shift(P.UP))
    ev = Evaluated(pld_ir.exe, s, pld_ir.tmp)
    assert center(ev, "d", len(ev.frames) - 1) == pytest.approx((1, 1, 0), abs=1e-6)


LATER = {
    "shift": lambda b, whole, now: whole.animate(**now).shift((.5, .25, 0)),
    "move_to": lambda b, whole, now: whole.animate(**now).move_to((-1, .5, 0)),
    "set_x": lambda b, whole, now: whole.animate(**now).set_x(1.5),
    "turn": lambda b, whole, now: whole.animate(**now).rotate(.5, about_point=(0, 0, 0)),
    "scale": lambda b, whole, now: whole.animate(**now).scale(1.3),
    "path": lambda b, whole, now: P.MoveAlongPath(b, P.Line((0, 0, 0), (2, 1, 0)), **now),
    "Rotate": lambda b, whole, now: P.Rotate(whole, 1., about_point=(1, 1, 0), **now),
    "Transform": lambda b, whole, now: P.Transform(b, P.Triangle().scale(.3).move_to((2, 1, 0)), **now),
    "Indicate": lambda b, whole, now: P.Indicate(whole, **now),
    "Wiggle": lambda b, whole, now: P.Wiggle(b, **now),
    "SpringTo": lambda b, whole, now: P.SpringTo(P.VGroup(b), (.5, -.5, 0), stiffness=90, damping=12),
    "Homotopy": lambda b, whole, now: P.Homotopy(lambda x, y, z, t: (x + t / 2, y, z), b, **now),
    "ApplyWave": lambda b, whole, now: P.ApplyWave(b, **now),
    "Swap": lambda b, whole, now: P.Swap(*whole, **now),
    "pointwise": lambda b, whole, now: P.ApplyPointwiseFunction(lambda p: p + (.5, 0, 0), b, **now),
    "matrix": lambda b, whole, now: P.ApplyMatrix([[1, .5], [0, 1]], b, **now),
    "ScaleInPlace": lambda b, whole, now: P.ScaleInPlace(b, 1.5, **now),
    "lagged": lambda b, whole, now: P.LaggedStart(b.animate.shift((.5, 0, 0)), b.animate.set_opacity(.5), lag_ratio=.5, **now),
}


@pytest.mark.parametrize("seed", [*range(24), 219, 330])
def test_what_a_placement_took_off_its_value_plays_as_an_object_of_numbers(pld_ir, seed):
    """`x.animate.move_to(point)` ends what `x` was made to follow, so no later animation, whatever it says of
    `suspend_mobject_updating`, has a value to give the place back to."""
    films = []
    for live in (True, False):
        r, t = random.Random(seed), P.ValueTracker(.25)
        a, b = P.Rectangle(width=.6, height=.3, key="a").shift(P.LEFT), P.Rectangle(width=.4, height=.5, key="b")
        b.move_to((t.value if live else .25, 0, 0))
        g, s = P.VGroup(a, b), P.Scene(fps=8)
        s.add(g, t)
        s.play(b.animate(run_time=.5).move_to((1, 0, 0)))
        plays = []
        for _ in range(r.randrange(1, 4)):
            name, whole, hold = r.choice(list(LATER)), r.choice([b, b, g]), r.choice([None, None, True, False])
            now = {"run_time": .5} | ({} if hold is None else {"suspend_mobject_updating": hold})
            plays.append(f"{name} of {'b' if whole is b else 'both'} {hold}")
            s.play(LATER[name](b, whole, now), t.animate(run_time=.5).set_value(r.uniform(-1, 2)))
        s.wait(.25)
        (folder := pld_ir.tmp / str(live)).mkdir()
        ev = Evaluated(pld_ir.exe, s, folder)
        films.append([[np.asarray(x[:4], float) for x, *_ in look(ev, k)] for k in range(len(ev.frames))])
    for k, (one, other) in enumerate(zip(*films, strict=True)):
        np.testing.assert_allclose(one, other, atol=1e-5, err_msg=f"frame {k} of {plays}")

"""Transforms of a live place compose in the package, including at the cuts."""

import numpy as np
import pytest

import palladion as P
from palladion.animation.tests.golden import Evaluated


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


def test_a_conflicting_accent_cannot_hide_a_move_of_the_same_property(pld_ir):
    s = P.Scene(fps=10)
    t = P.ValueTracker(0.)
    d = P.Dot((t.value, 0., 0.), key="d")
    s.add(t, d)
    s.play(d.animate.shift(P.RIGHT), P.Indicate(d))
    from palladion.ir.diagnostics import DiagnosticError

    with pytest.raises(DiagnosticError, match="PROPERTY_CONFLICT"):
        s.to_wire()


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

"""A number that follows a value, placed in an area: the room is its widest value's."""

from __future__ import annotations

import warnings

import numpy as np
import pytest

import palladion as P
from palladion.animation.tests.conftest import pld_ir  # noqa: F401
from palladion.animation.tests.test_transform_owned_build import _run
from palladion.ir.diagnostics import DiagnosticError
from palladion.layout.fitting import AreaFitWarning
from palladion.layout.tests.test_number_items import measured  # noqa: F401
from palladion.runner.tests.test_runner import needs_daemon, runtime  # noqa: F401

pytestmark = [needs_daemon, pytest.mark.usefixtures("measured")]


def live(low, high, start=0., **more):
    v = P.ValueTracker(start, key="v")
    return v, P.DecimalNumber(v.value, value_range=(low, high), key="n", **more)


@pytest.mark.parametrize("align", [P.LEFT, P.ORIGIN, P.RIGHT, P.UL, P.DR])
@pytest.mark.parametrize("fixed", [P.LEFT, P.RIGHT, P.ORIGIN])
def test_the_widest_value_is_inside_the_area(align, fixed):
    from palladion.layout.fitting import _kept_room

    area = P.Area(1., -1., 3.6, .5)
    v, n = live(0, 1000, 1., edge_to_fix=fixed)
    assert area.place(n, align=align) is n
    x0, y0, x1, y1 = _kept_room(n)
    assert x0 >= area.x0 - 1e-6 and x1 <= area.x1 + 1e-6 and y0 >= area.y0 - 1e-6 and y1 <= area.y1 + 1e-6
    # what it is worth: as wide as the same constant, from the edge that stays
    wide = P.DecimalNumber(888.88).width
    assert x1 - x0 >= wide - 1e-6


def test_the_slots_of_a_number_are_against_the_side_it_starts_at():
    """The slot of its first digit has the area's edge, whatever digit is in it: a 1 stands a little in."""
    from palladion.layout.fitting import _kept_room

    area, em = P.Area(1., -1., 5., .5), P.DecimalNumber(1.).node.style.font_size
    for value in (1., 4.):
        _, n = live(0, 1000, value)
        area.place(n, align=P.LEFT)
        assert _kept_room(n)[0] == pytest.approx(1., abs=1e-6)
        np.testing.assert_allclose(n.get_left(), (1. + (.061 * em if value == 1. else 0.), -.25, 0.), atol=1e-4)
        _, right = live(0, 1000, value, edge_to_fix=P.RIGHT)
        area.place(right, align=P.RIGHT)
        assert _kept_room(right)[2] == pytest.approx(5., abs=1e-6)
        np.testing.assert_allclose(right.get_right(), (5. - .025 * em, -.25, 0.), atol=1e-4)


def test_a_number_too_wide_at_its_widest_is_smaller_or_stops_the_build():
    now, most = P.DecimalNumber(1.).width, P.DecimalNumber(8888.88).width
    assert now < 1. < most
    area = P.Area(0., 0., .93 * most, 1., "sum")
    _, n = live(0, 9999, 1., group_with_commas=False)
    with pytest.warns(AreaFitWarning, match=r"DecimalNumber 'n' at its widest"):
        area.place(n)
    assert area.type_scale < 1
    _, n = live(0, 9999, 1., group_with_commas=False)
    P.Area(0., 0., .6 * most, 1., "sum").place(n)
    s = P.Scene(fps=30)
    s.add(n)
    with pytest.raises(DiagnosticError, match=r"DecimalNumber 'n' at its widest in area 'sum' is .* wide where there is"):
        s.to_wire()


def test_a_row_and_a_stack_keep_the_room_of_the_number_in_them():
    from palladion.layout.fitting import _kept_room

    area = P.Area(0., 0., 4., 2.)
    _, n = live(0, 1000, 1.)
    row = P.VGroup(P.Text("sold", font_size=36), n).arrange(P.RIGHT)
    area.place(row, align=P.RIGHT)
    assert _kept_room(row)[2] == pytest.approx(4., abs=1e-6) and n.get_right()[0] < 3.8
    _, m = live(0, 1000, 1.)
    stack = P.VGroup(P.Text("sold", font_size=36), m).arrange(P.DOWN)
    area.place(stack, align=P.DR)
    assert _kept_room(stack)[2] == pytest.approx(4., abs=1e-6)


def test_a_number_that_would_grow_over_its_neighbour_is_refused():
    _, n = live(0, 10000, 1.)
    row = P.VGroup(n, P.Text("grams", font_size=36)).arrange(P.RIGHT)
    with pytest.raises(ValueError, match=r"DecimalNumber 'n' .*grows .*over Text 'grams'.*unit="):
        P.Area(0., 0., 6., 2.).place(row)


def test_a_number_that_does_not_say_how_far_it_goes_is_placed_as_it_starts_and_said_so():
    v = P.ValueTracker(1., key="v")
    n = P.DecimalNumber(v.value, key="n")
    with pytest.warns(AreaFitWarning, match=r"value_range=\(low, high\)"):
        P.Area(0., 0., 4., 2.).place(n, align=P.RIGHT)
    assert n.get_right()[0] == pytest.approx(4., abs=1e-6)


def test_a_constant_number_is_placed_as_before():
    with warnings.catch_warnings():
        warnings.simplefilter("error")
        n = P.Area(0., 0., 4., 2.).place(P.DecimalNumber(3.25), align=P.RIGHT)
    assert n.get_right()[0] == pytest.approx(4., abs=1e-6)


def test_the_built_number_stays_inside_at_every_frame(tmp_path, pld_ir):  # noqa: F811
    area = P.Area(-1., 0., .9, 1.)
    v, n = live(-100, 1000, 1., num_decimal_places=1, font_size=36)
    area.place(n, align=P.RIGHT)
    s = P.Scene(fps=30)
    ends = P.Dot(n.live.get_corner(P.DL), key="low"), P.Dot(n.live.get_corner(P.UR), key="high")
    s.add(v, n, *ends)
    s.play(v.animate(run_time=.5, rate_func=P.linear).set_value(1000))
    s.play(v.animate(run_time=.5, rate_func=P.linear).set_value(-100))
    ev, widths = _run(s, tmp_path, pld_ir), []
    for f in range(len(ev.frames)):
        low, high = (ev.points(k, f)[:, :2].mean(axis=0) for k in ("low", "high"))
        assert np.all(low >= (area.x0 - 1e-6, area.y0 - 1e-6)) and np.all(high <= (area.x1 + 1e-6, area.y1 + 1e-6)), f
        widths.append(high[0] - low[0])
    assert max(widths) > 2 * widths[0]  # it did grow


@pytest.mark.parametrize("fixed", [P.LEFT, P.RIGHT, P.ORIGIN])
@pytest.mark.parametrize("angle", [P.PI / 2, -P.PI / 2, P.PI])
def test_a_turned_number_keeps_its_room_the_way_it_grows(angle, fixed, tmp_path, pld_ir):  # noqa: F811
    v, n = live(0, 10000, 1., edge_to_fix=fixed)
    area = P.Area(-2., -2., 2., 2.)
    area.place(n.rotate(angle), align=P.UL)
    s = P.Scene(fps=10)
    s.add(v, n, P.Dot(n.live.get_corner(P.DL), key="low"), P.Dot(n.live.get_corner(P.UR), key="high"))
    s.play(v.animate(run_time=.5).set_value(10000.))
    ev = _run(s, tmp_path, pld_ir)
    for f in range(len(ev.frames)):
        for k in ("low", "high"):
            assert np.all(np.abs(ev.points(k, f)[:, :2].mean(axis=0)) <= 2 + 1e-3)


@pytest.mark.parametrize("group, says", [
    (lambda x: P.VGroup(P.Line(P.LEFT, P.RIGHT), P.Dot((x.value, 0, 0))), r"the Dot of .*py:\d+ in it follows the ValueTracker 'speed' of "
     r".*py:\d+, so its edges move.*Place what stands still.*P\.interpolate"),
    (lambda x: P.Rectangle(width=x.value), r"place\(Rectangle\): it follows the ValueTracker 'speed'.*of a bar that grows, its full"),
    (lambda x: P.VGroup(P.Rectangle(width=x.value), P.DecimalNumber(x.value, value_range=(0, 3))), "the Rectangle .* follows the Value"),
    (lambda x: P.VGroup(P.Square(), P.Text("fast").move_to((x.value, 0, 0))), r"the Text 'fast' .*P\.Readout\(.*value_range="),
    (lambda x: (lambda ax: P.VGroup(ax, ax.plot(lambda t: x.value*t)))(P.Axes((0, 2), (0, 2), x_length=3, y_length=3)),
     r"the ParametricFunction .*P\.Axes\(\.\.\., within=area\)"),
    (lambda x: (lambda d: P.VGroup(P.Dot(), P.Square().next_to(d.live, P.UP)))(P.Dot()), r"the Square .* follows what the .* draws \(`\.live`\)"),
    (lambda x: P.VGroup(P.Square(), P.Dot((P.expr.time(), 0, 0)), P.Dot((x.value, 0, 0))), "follows the time, as does 1 more of its parts")])
def test_a_group_whose_edge_follows_a_value_names_it_and_what_to_write(group, says):
    x = P.ValueTracker(1., key="speed")
    with pytest.raises(ValueError, match=says) as e:
        P.Area(0., 0., 4., 2.).place(group(x))
    assert "TIME_VARYING_READ" not in str(e.value)

"""Axes and number lines `within=` an area, with their names and numbers (the adaptive
layout design, sections 1 and 2): everything drawn stands inside, numbers keep apart, and
the conversions, the plots and the built package follow. Boxes are measured from what was
made, not from the fit's own arithmetic."""

from __future__ import annotations

import math
import random
import re

import numpy as np
import pytest

import palladion as P
from palladion.animation.tests.conftest import pld_ir  # noqa: F401
from palladion.animation.tests.test_transform_typeset_build import daemon, release  # noqa: F401
from palladion.layout.areas import Area
from palladion.mobject import MeasureProvider, using_measure_provider
from palladion.timeline import Scene

AREA = Area(-1.0, -3.0, 5.5, 3.0, "plot")


class Letters(MeasureProvider):
    """Ink boxes as wide as their text is long, and off centre as real ones are."""

    def ink_box(self, request):
        text = request.source.replace(r"\times", "x").replace("{", "").replace("}", "")
        return 0.05, -0.02, 0.05 + 0.5 * max(1, len(text)), 0.7


@pytest.fixture(autouse=True)
def letters(request):
    if "release" in request.fixturenames:  # measured as it is built
        yield
        return
    with using_measure_provider(Letters()):
        yield


def box(m) -> np.ndarray:
    return np.array([*m.get_corner(P.DL)[:2], *m.get_corner(P.UR)[:2]], dtype=float)


def labels(ax) -> list:
    out = [m for axis in (ax.x_axis, ax.y_axis) for part in ("numbers", "labels") for m in getattr(axis, part, ())]
    return [*out, *(n for n in (ax.x_name, ax.y_name) if n is not None)]


def clear(ax, room: float = .079) -> None:
    boxes = [box(m) for m in labels(ax)]
    for i, a in enumerate(boxes):
        for b in boxes[:i]:
            assert any(a[k] >= b[k + 2] + room or b[k] >= a[k + 2] + room for k in (0, 1)), (a, b)


def inside(m, area) -> None:
    x0, y0, x1, y1 = box(m)
    assert x0 >= area.x0 - 1e-6 and y0 >= area.y0 - 1e-6 and x1 <= area.x1 + 1e-6 and y1 <= area.y1 + 1e-6, box(m)


def written(axis) -> list[str]:
    return [m.node.source for m in axis.numbers]


def test_everything_drawn_stands_inside_the_area_and_fills_it() -> None:
    ax = P.Axes(x_range=(0, 1), y_range=P.data_range([.32, .36, 1], zero=True), within=AREA,
                names=("year", "grams"), numbers=True)
    inside(ax, AREA)
    np.testing.assert_allclose(box(ax), (AREA.x0, AREA.y0, AREA.x1, AREA.y1), atol=.02)
    clear(ax)
    assert written(ax.x_axis)[-1] == "1.0" == written(ax.y_axis)[-1]  # the tip does not take the last number's place
    np.testing.assert_allclose(ax.p2c(ax.c2p(.3, .7)), (.3, .7), atol=1e-12)
    for m, v in zip(ax.x_axis.numbers, (float(s) for s in written(ax.x_axis))):
        assert m.get_center()[0] == pytest.approx(ax.c2p(v, 0)[0])
    assert ax.x_axis.get_end()[0] > ax.c2p(1, 0)[0] + .2


@pytest.mark.parametrize("seed", range(120))
def test_any_ranges_that_fit_are_clear_and_inside(seed) -> None:
    rng = random.Random(seed)
    def rand_range():
        size = 10. ** rng.uniform(-8, 6)
        low = rng.choice((0., -size * rng.random(), size * rng.random(), -size))
        return low, low + size * rng.uniform(.1, 1)
    area = Area(-6, -3.5, -6 + rng.uniform(5, 12), -3.5 + rng.uniform(4, 7))
    ranges = rand_range(), rand_range()
    try:
        ax = P.Axes(*ranges, within=area, numbers=True, tips=rng.random() < .5,
                    names=(rng.choice(("t", "seconds", None)), rng.choice(("grams left", "y", None))),
                    axis_config={"font_size": rng.choice((20, 28))})
    except ValueError as refused:  # numbers of many places, as those of a range of a few millionths, may have no room
        assert re.search(r"the numbers \S+ and \S+ touch on an axis", str(refused)) and min(map(np.ptp, ranges)) < 1e-4, (refused, ranges)
        return
    inside(ax, area)
    clear(ax)
    for axis in (ax.x_axis, ax.y_axis):
        assert 1 <= len(axis.numbers) <= 11 and len(axis.ticks) >= 1


@pytest.mark.parametrize("ranges", [((0, 40.8), (0, 19.1)), ((0, 10), (0, 40)), ((-3, 3), (-3, 3))])
def test_equal_units_draw_both_axes_at_one_scale_in_the_middle_of_the_area(ranges) -> None:
    free = P.Axes(*ranges, within=AREA, names=("across", "up"), numbers=True)
    ax = P.Axes(*ranges, within=AREA, names=("across", "up"), numbers=True, equal_units=True)
    o = ax.c2p(0, 0)
    unit = np.linalg.norm(ax.c2p(1, 0) - o)
    assert np.linalg.norm(ax.c2p(0, 1) - o) == pytest.approx(unit)
    # The scarcer axis is as long as it was.
    assert unit == pytest.approx(min(np.linalg.norm(free.c2p(*e) - free.c2p(0, 0)) for e in ((1, 0), (0, 1))))
    for m in (ax, *labels(ax)):
        inside(m, AREA)
    clear(ax)
    x0, y0, x1, y1 = box(ax)
    left = (x0 - AREA.x0, AREA.x1 - x1, y0 - AREA.y0, AREA.y1 - y1)
    assert left[0] == pytest.approx(left[1], abs=.02) and left[2] == pytest.approx(left[3], abs=.02), left


def test_a_scaled_axis_reads_back_what_it_shows_and_has_the_units_of_its_numbers() -> None:
    twice = {"scaling": P.LinearBase(2)}
    for tips in (True, False):
        ax = P.Axes((1, 4), (0, 3), within=AREA, numbers=True, equal_units=True, x_axis_config=twice, tips=tips)
        np.testing.assert_allclose(ax.p2c(ax.c2p(6, 2)), (6, 2), atol=1e-9)
        assert ax.c2p(7, 0)[0] - ax.c2p(6, 0)[0] == pytest.approx(ax.c2p(2, 1)[1] - ax.c2p(2, 0)[1])
        inside(ax, AREA)


def test_a_line_over_tiny_data_has_a_few_ticks_and_numbers_that_tell_them_apart() -> None:
    for size in (1e-4, 1e-9, 1e-12):
        for data in ([0, size], [-size, size], [size, 2 * size], [-2 * size, -size]):
            r = P.data_range(data)
            line = P.NumberLine(r, length=8, include_numbers=True, numbers_with_elongated_ticks=[r.low])
            want = np.arange(round(r.low / r.step), round(r.high / r.step) + 1) * r.step
            np.testing.assert_allclose(line.get_tick_range(), want, atol=1e-6 * r.step)
            assert len(set(written(line))) == len(written(line)) >= 4
            assert [round(t.get_length(), 6) for t in line.ticks].count(.4) == 1
    assert len(P.NumberLine(P.data_range([1e12, 1e12 + 5]), length=8).ticks) == 6


@pytest.mark.parametrize("args, words", [
    (dict(x_range=(0, 5), y_range=(0, 5)), "give within= too"),
    (dict(x_range=(0, 1000), y_range=(0, 5), within=AREA), r"y_range=\(0, 5\) is only 0\.0"),
    (dict(x_range=(0, 3), y_range=(0, 5), within=AREA, x_axis_config={"scaling": P.LogBase()}), "x_range is not a linear"),
])
def test_equal_units_that_cannot_be_are_said(args, words) -> None:
    with pytest.raises((TypeError, ValueError), match=words):
        P.Axes(**args, equal_units=True)


def test_labels_written_as_strings_take_the_numbers_color() -> None:
    ax = P.Axes((0, 2), (0, 4), within=AREA, axis_config={"decimal_number_config": {"color": "#ff0000"}},
                numbers=({1: "one", 2: P.Text("two", color="#00ff00")}, True))
    assert [m.get_color() for m in ax.x_axis.labels] == [P.Text("a", color=c).get_color() for c in ("#ff0000", "#00ff00")]


def test_a_range_of_two_numbers_takes_coarser_steps_as_the_area_narrows() -> None:
    steps = [P.Axes((0, 100), (0, 1), within=Area(0, 0, w, 4), numbers=True).x_range[2] for w in (13, 6, 3.4)]
    assert steps == sorted(steps) and steps[0] < steps[-1]


def test_a_given_step_is_kept_and_refused_by_name_when_its_numbers_touch() -> None:
    ax = P.Axes((0, 100, 50), (0, 1, .5), within=AREA, numbers=True)
    assert written(ax.x_axis) == ["0", "50", "100"] and ax.x_range == [0, 100, 50]
    with pytest.raises(ValueError, match=r"the numbers \d+ and \d+ touch .* step 5 of x_range: give a step of \d+ or "
                                         r"more, or leave the step out \(x_range=\(0, 100\)\)") as e:
        P.Axes((0, 100, 5), (0, 1), within=AREA, numbers=True)
    better = float(str(e.value).split("give a step of ")[1].split()[0])
    P.Axes((0, 100, better), (0, 1), within=AREA, numbers=True)
    with pytest.raises(ValueError, match="x_range"):  # the same check at lengths the author gave
        P.Axes((0, 100, 5), (0, 1), x_length=5, y_length=4, numbers=True)


def test_the_step_of_data_range_is_the_axes_to_change() -> None:
    r = P.data_range([1, 99])
    ax = P.Axes(r, r, within=Area(0, 0, 4, 2.4), numbers=True)
    assert ax.x_range[:2] == [0, 100] and ax.x_range[2] > r.step and ax.y_range[2] > r.step
    clear(ax)


def test_the_number_at_the_crossing_shows_where_no_line_covers_it() -> None:
    corner = P.Axes((0, 2, 1), (0, 2, 1), within=AREA, numbers=True)
    assert written(corner.x_axis)[0] == "0" == written(corner.y_axis)[0]
    middle = P.Axes((-2, 2, 1), (-2, 2, 1), within=AREA, numbers=True)
    assert written(middle.x_axis) == ["-2", "-1", "1", "2"] == written(middle.y_axis)
    beside = P.Axes((0, 2, 1), (-1, 1, 1), within=AREA, numbers=True)
    assert written(beside.x_axis) == ["1", "2"] and written(beside.y_axis) == ["-1", "0", "1"]
    excluded = P.Axes((0, 2, 1), (0, 2, 1), within=AREA, numbers=True, axis_config={"numbers_to_exclude": [0, 1]})
    assert written(excluded.x_axis) == ["2"]


@pytest.mark.parametrize("within", [{"within": AREA}, {"x_length": 9, "y_length": 5}], ids=["area", "lengths"])
def test_a_number_asked_for_at_the_crossing_stands_beside_the_other_line(within) -> None:
    def beside(ax, m) -> bool:
        x0, y0, x1, y1 = box(m)
        ox, oy, _ = ax.c2p(ax._crosses_at(0, ax.x_axis), ax._crosses_at(1, ax.y_axis))
        return x1 < ox and (y1 < oy or y0 > oy)

    x, y = [-2, -1, 0, 1], [-1, 0, 1]
    ax = P.Axes((-2, 2), (-2, 2), numbers=(x, True), **within)
    assert written(ax.x_axis) == ["-2", "-1", "0", "1"] and beside(ax, ax.x_axis.numbers[2])
    ax = P.Axes((-2, 2), (-2, 2), numbers=(True, y), **within)
    assert written(ax.y_axis) == ["-1", "0", "1"] and beside(ax, ax.y_axis.numbers[1])
    ax = P.Axes((-2, 2), (-2, 2), numbers=(x, y), **within)  # one 0 for both
    assert written(ax.x_axis) == ["-2", "-1", "0", "1"] and written(ax.y_axis) == ["-1", "1"]
    clear(ax)
    ax = P.Axes((0, 4), (0, 5), cross_at=(2, 3), numbers=([1, 2, 3], [1, 3]), **within)  # two that differ
    two, three = ax.x_axis.numbers[1], ax.y_axis.numbers[1]
    assert beside(ax, two) and beside(ax, three) and box(two)[3] < box(three)[1]
    clear(ax)
    ax = P.Axes((-2, 2), (-2, 2), numbers=({0: "O"}, False), **within)
    assert beside(ax, ax.x_axis.labels[0])


def test_numbers_are_written_as_their_values_need() -> None:
    def xs(*terms, **kw):
        return written(P.Axes(terms, (0, 1), within=Area(-6, -3, 6, 3), numbers=(True, False), **kw).x_axis)

    assert xs(2000, 2020, 10) == ["2000", "2010", "2020"]
    assert xs(0, 40000, 20000) == ["0", "20{,}000", "40{,}000"]  # as TeX sets a comma between figures
    assert xs(0, .5, .25) == ["0.00", "0.25", "0.50"]
    assert xs(1.5, 4.5, 1) == ["1.5", "2.5", "3.5", "4.5"]
    assert xs(0, 6e-7, 3e-7) == ["0", r"3\times 10^{-7}", r"6\times 10^{-7}"]
    assert xs(0, 6e-7, 3e-7, axis_config={"decimal_number_config": {"num_decimal_places": 7}})[1] == "0.0000003"
    logs = P.Axes((0, 3), (0, 1), within=AREA, numbers=(True, False), x_axis_config={"scaling": P.LogBase()})
    assert [m.node.source for m in logs.x_axis.labels] == ["10^{0}", "10^{1}", "10^{2}", "10^{3}"]
    inside(logs, AREA)


def test_numbers_can_be_listed_or_named_by_value() -> None:
    ax = P.Axes((0, 2), (0, 1), within=AREA, numbers=({1: "1 year", 2: P.MathTex("T")}, [0, .5]),
                names=(None, "$g$"))
    assert [m.node.source for m in ax.x_axis.labels] == ["1 year", "T"] and written(ax.y_axis) == ["0.0", "0.5"]
    assert len(ax.x_axis.ticks) == 2 and ax.x_name is None and isinstance(ax.y_name, P.Tex)
    inside(ax, AREA)
    with pytest.raises(ValueError, match=r"numbers= asks for 3, outside x_range=\(0, 2\)"):
        P.Axes((0, 2), (0, 1), within=AREA, numbers=([1, 3], True))


def test_manims_keywords_ask_for_and_style_the_numbers() -> None:
    ax = P.Axes((0, 2), (0, 1), within=AREA, axis_config={"include_numbers": True, "font_size": 20})
    assert len(ax.x_axis.numbers) > 1 and all(m.font_size == 20 for m in ax.x_axis.numbers)
    inside(ax, AREA)
    only = P.Axes((0, 2), (0, 1), within=AREA, x_axis_config={"numbers_to_include": [2]})
    assert written(only.x_axis) == ["2"] and not hasattr(only.y_axis, "numbers")


def test_names_and_numbers_are_members_and_keyed() -> None:
    ax = P.Axes((0, 1), (0, 1), within=AREA, names=("year", "grams"), numbers=True, key="ax")
    assert ax.x_name in ax.submobjects and ax.x_name.node.source == "year"
    assert (ax.x_name.key, ax.y_name.key) == ("x_name", "y_name")
    assert ax.x_axis.numbers in ax.x_axis.submobjects
    assert len(ax.coordinate_labels) == 2
    before = ax.x_name.get_center() - ax.c2p(1, 0)
    ax.shift(P.UP).scale(.5)
    np.testing.assert_allclose(ax.x_name.get_center() - ax.c2p(1, 0), .5 * before)
    ax.x_name.set_color("#ff0000")


def test_names_and_numbers_work_at_lengths_the_author_gave() -> None:
    plain = P.Axes((0, 4, 1), (0, 2, 1), x_length=6, y_length=4)
    ax = P.Axes((0, 4, 1), (0, 2, 1), x_length=6, y_length=4, names=("time", "v"), numbers=True)
    for at in ((0, 0), (4, 2), (1.3, .2)):
        np.testing.assert_allclose(ax.c2p(*at), plain.c2p(*at), atol=1e-12)
    assert written(ax.x_axis) == ["0", "1", "2", "3"]  # as in Manim, the tip is drawn over the last
    clear(ax)
    named = P.Axes((0, 4), (0, 2), x_length=6, y_length=4, names=("time", None))
    assert len(named.x_axis.ticks) == len(P.Axes((0, 4), (0, 2), x_length=6, y_length=4).x_axis.ticks)
    chosen = P.Axes((0, 100), (0, 2), x_length=6, y_length=4, numbers=True)
    assert len(chosen.x_axis.numbers) < 11
    clear(chosen)


@pytest.mark.parametrize("later", [
    lambda ax: ax.add_coordinates(), lambda ax: ax.get_axis_labels("a", "b"), lambda ax: ax.get_x_axis_label("a"),
    lambda ax: ax.x_axis.add_numbers([1]), lambda ax: ax.y_axis.add_labels({1: "one"})])
def test_labels_added_later_are_refused_and_the_constructor_named(later) -> None:
    ax = P.Axes((0, 1), (0, 1), within=AREA)
    with pytest.raises(ValueError, match=r"Axes\(within=..., (numbers|names)="):
        later(ax)


@pytest.mark.parametrize("kwargs, words", [
    (dict(within=AREA, x_length=5), "x_length"),
    (dict(within=AREA, y_length=6.0), "y_length"),
    (dict(within=(0, 0, 1, 1)), r"page.area\(\"plot\"\)"),
    (dict(within=AREA, names="xy"), r'names=\("year", "grams"\)'),
    (dict(within=AREA, names=("x", 3)), "string or an object"),
    (dict(within=AREA, numbers=[1, 2]), "numbers=True"),
    (dict(within=AREA, x_range=(1, 0)), "low below high"),
    (dict(within=AREA, x_range=(0, 1, 0)), "step above 0"),
    (dict(within=Area(0, 0, 1, 4, "slit"), numbers=True), r"area 'slit' is 1.00 wide, .* needs \d\.\d\d"),
    (dict(within=Area(0, 0, 4, 1), numbers=True, names=("a", "b")), "is 1.00 high"),
    (dict(within=AREA, names=(None, "a name " * 9)), "name of the y axis is .* wide"),
    (dict(within=AREA, x_axis_config={"rotation": 1}), "x_axis_config"),
])
def test_what_cannot_be_is_said(kwargs, words) -> None:
    with pytest.raises((TypeError, ValueError), match=words):
        P.Axes(**kwargs)


def test_a_polar_plane_refuses_and_a_number_plane_fits() -> None:
    with pytest.raises(TypeError, match="PolarPlane.*size="):
        P.PolarPlane(within=AREA)
    for kwargs in ({}, {"x_range": (-2, 2), "y_range": (-1, 1)}):
        plane = P.NumberPlane(within=AREA, numbers=True, names=("x", "y"), **kwargs)
        inside(plane, AREA)
        clear(plane)


def test_in_the_built_package_marks_and_plots_follow_and_labels_stay_inside(release, pld_ir, tmp_path) -> None:
    """Measured by the build's typesetting: the corners of every label, a mark by `c2p` and
    one by the live view, before and after the plot moves."""
    from palladion.animation.tests.test_transform_owned_build import _run

    ax = P.Axes((0, 2), (0, 4), within=AREA, names=("t", "s"), numbers=True, key="ax")
    g = ax.plot(lambda t: t * t, key="g")
    np.testing.assert_allclose(g.get_end(), ax.c2p(2, 4), atol=1e-9)
    inside(ax, AREA)
    clear(ax)
    count, want = len(labels(ax)), {f: (ax.c2p(v, v * v), dx) for f, v, dx in ((0, 1, 0), (15, 2, 0), (31, 2, 1))}
    t = P.ValueTracker(1., key="t")
    plot = P.VGroup(ax, g)
    s = Scene(fps=30)
    s.add(t, plot, P.Dot(key="still").move_to(ax.c2p(t.value, t.value**2)),
          P.Dot(key="live").move_to(ax.live.i2gp(t.value, g.live)),
          *(P.Dot(key=f"corner{i}{k}").move_to(m.live.get_corner(d)) for i, m in enumerate(labels(ax))
            for k, d in enumerate((P.DL, P.UR))))
    s.play(t.animate(run_time=.5).set_value(2.))
    s.play(plot.animate(run_time=.5).shift(P.RIGHT))
    s.wait(.1)
    ev = _run(s, tmp_path, pld_ir)
    for frame, (at, dx) in want.items():
        np.testing.assert_allclose(ev.points("still", frame).mean(0)[:2], at[:2], atol=1e-5)
        np.testing.assert_allclose(ev.points("live", frame).mean(0)[:2], (at + dx * P.RIGHT)[:2], atol=1e-5)
        for i in range(count):
            (x0, y0), (x1, y1) = (ev.points(f"corner{i}{k}", frame).mean(0)[:2] - (dx, 0) for k in (0, 1))
            assert AREA.x0 - 1e-5 <= x0 < x1 <= AREA.x1 + 1e-5 and AREA.y0 - 1e-5 <= y0 < y1 <= AREA.y1 + 1e-5


@pytest.mark.parametrize("tip", [False, True])
def test_a_number_line_fits_the_same_way(tip) -> None:
    area = Area(-5, -1, 5, 1)
    line = P.NumberLine((0, 1 / math.e), within=area, include_numbers=True, include_tip=tip)
    inside(line, area)
    assert line.width == pytest.approx(area.width, abs=.05)
    assert line.p2n(line.n2p(.2)) == pytest.approx(.2)
    assert line.get_center()[1] == pytest.approx(0, abs=.4) and len(line.numbers) > 3
    with pytest.raises(ValueError, match=r"NumberLine\(within=..., include_numbers=True\)"):
        line.add_numbers()
    with pytest.raises(TypeError, match="length=3"):
        P.NumberLine((0, 1), length=3, within=area)
    with pytest.raises(ValueError, match="touch"):
        P.NumberLine((0, 1, .01), within=area, include_numbers=True)
    up = P.NumberLine((0, 10), within=Area(0, -3, 2, 3), rotation=90 * P.DEGREES, label_direction=P.LEFT,
                      include_numbers=True)
    inside(up, Area(0, -3, 2, 3))


def xs_of(lines) -> list[float]:
    return sorted({round(float(m.get_center()[0]), 9) for m in lines})


@pytest.mark.parametrize("terms, wanted", [
    ((.2, 10), True), ((0, 10), True), ((-3, 3), True), ((-9.5, -1.2), True), ((0, 10, 2.5), True),
    ((0, 10), [1, 2, 7])])
@pytest.mark.parametrize("ratio", [1, 2])
def test_the_lines_of_a_fitted_plane_stand_at_its_ticks(terms, wanted, ratio) -> None:
    plane = P.NumberPlane(terms, (0, 5), within=Area(0, 0, 7, 5), numbers=(wanted, True), faded_line_ratio=ratio)
    shown = [float(m.node.source) for m in plane.x_axis.numbers]
    at = [round(float(plane.c2p(v, 0)[0]), 9) for v in shown]
    lines = xs_of(plane.y_lines)
    assert set(at) <= set(lines) and len(lines) <= len(at) + 1  # (the number the other axis covers has a line)
    faded = xs_of(m for m in plane.faded_lines if m.width < 1e-6)
    assert not faded if ratio == 1 else all(a not in lines for a in faded) and len(faded) >= len(lines) - 1
    lattice = plane._lattices
    if ratio == 1 and wanted is True and terms[0] in (0, -3):  # steps from where the axes cross: lines for any zoom
        node, step = lattice["grid"].node, plane.x_range[2]
        np.testing.assert_allclose([node.origin[0] + i * node.step[0] for i in range(node.first[0], node.last[0] + 1)],
                                   lines, atol=1e-9)
        assert node.step[0] == pytest.approx(plane.c2p(step, 0)[0] - plane.c2p(0, 0)[0])
    else:
        assert not lattice


def test_a_fitted_complex_plane_numbers_its_second_axis_in_i() -> None:
    plane = P.ComplexPlane((-2, 2, 1), (-2, 2, 1), within=AREA, numbers=True)
    assert written(plane.x_axis) == ["-2", "-1", "0", "1", "2"] and written(plane.y_axis) == ["-2i", "-1i", "1i", "2i"]
    corner = P.ComplexPlane((0, 2, 1), (0, 2, 1), within=AREA, numbers=True)
    assert written(corner.y_axis) == ["1i", "2i"]
    small = P.ComplexPlane((0, 1), (0, 6e-7, 3e-7), within=AREA, numbers=True)
    assert written(small.y_axis)[-1] == r"6\times 10^{-7}i"
    for p in (plane, corner, small):
        inside(p, AREA)
        clear(p)


@pytest.mark.parametrize("low, high", [(0, 1e20), (0, 1e-20), (1e16, 1e16 + 64), (-3e200, 1e200)])
@pytest.mark.parametrize("tips", [True, False])
def test_data_of_any_size_are_drawn_at_the_scenes_size(low, high, tips) -> None:
    area = Area(0, 0, 7, 4)
    wide = low == 1e16  # its numbers have 17 digits: no two fit
    ax = P.Axes((low, high), (0, 1), within=area, numbers=(not wide, True), tips=tips)
    inside(ax, area)
    clear(ax)
    a, b = ax.c2p(low, 0)[0], ax.c2p(high, 0)[0]
    middle = ax.c2p(low / 2 + high / 2, 0)[0]
    assert b - a > 4 and middle == pytest.approx((a + b) / 2)
    assert ax.p2c(ax.c2p(high, 0))[0] == pytest.approx(high, rel=1e-12)
    centers = [m.get_center()[0] for m in (ax.x_axis.ticks if wide else ax.x_axis.numbers)]
    assert len(centers) > 1 and min(np.diff(centers)) > .3
    line = P.NumberLine((low, high), within=area, include_numbers=not wide)
    inside(line, area)
    assert line.n2p(high)[0] - line.n2p(low)[0] > 4


def test_no_numbers_asked_for_and_an_empty_list_of_them_differ() -> None:
    for none in ([], {}, ()):
        ax = P.Axes((0, 2), (0, 1), within=AREA, numbers=(none, True))
        assert len(ax.x_axis.ticks) > 1 and not any(len(getattr(ax.x_axis, k, ())) for k in ("numbers", "labels"))
        assert len(ax.y_axis.numbers) > 1
    line = P.NumberLine((0, 2), within=AREA, numbers_to_include=[])
    assert len(line.numbers) == 0


def test_numbers_an_author_excludes_are_left_out_of_a_list_too() -> None:
    ax = P.Axes((0, 3), (0, 1), within=AREA, numbers=([1, 2, 3], [0, 1]),
                x_axis_config={"numbers_to_exclude": [2]}, y_axis_config={"numbers_to_exclude": [0, 1]})
    assert written(ax.x_axis) == ["1", "3"] and len(ax.y_axis.numbers) == 0
    assert len(ax.x_axis.ticks) == 3  # the tick stays, as in Manim
    line = P.NumberLine((0, 3), within=AREA, numbers_to_include=[1, 2, 3], numbers_to_exclude=[2])
    assert written(line) == ["1", "3"]


@pytest.mark.parametrize("terms, whole", [((0, 10), True), ((-4, -1), True), ((.2, 10), False)])
def test_a_fitted_plane_builds_in_either_form(release, pld_ir, tmp_path, terms, whole) -> None:
    from palladion.animation.tests.test_transform_owned_build import _run

    plane = P.NumberPlane(terms, (0, 5), within=AREA, numbers=True, key="plane")
    s = Scene(fps=10)
    s.add(plane)
    s.wait(.2)
    _run(s, tmp_path, pld_ir)
    assert (getattr(plane, "_lowered", "fixed") is None) == whole

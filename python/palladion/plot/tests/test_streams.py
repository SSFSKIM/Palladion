"""`StreamLines`: where its lines go, what they are coloured by, and how the flow along them goes and ends."""

from __future__ import annotations

import math

import numpy as np
import pytest

import palladion as P
from palladion.animation.tests.conftest import pld_ir  # noqa: F401
from palladion.animation.tests.golden import Evaluated

FPS = 20


def one(func, x=0., y=0., **more) -> P.StreamLines:
    """The line of the point that starts at `(x, y)`."""
    return P.StreamLines(func, **{"x_range": (x, x, 1), "y_range": (y, y, 1), "noise_factor": 0, "key": "s", **more})


def anchors(line) -> np.ndarray:
    return np.concatenate([line.points[::4], line.points[-1:]])[:, :2].astype(float)


def at(line, share: float) -> np.ndarray:
    """The point of a line at a share of its curves, as a sliver goes by them."""
    points = np.asarray(line.points, dtype=float).reshape(-1, 4, 3)
    k = min(int(share * len(points)), len(points) - 1)
    s = share * len(points) - k
    return ((1 - s) ** 3 * points[k, 0] + 3 * s * (1 - s) ** 2 * points[k, 1] + 3 * s * s * (1 - s) * points[k, 2] + s ** 3 * points[k, 3])[:2]


def trims(ev, frame: int, i: int = 0) -> list[float]:
    return [ev.prop(f"s.line.{i}", p, frame)[0] for p in ("trim_start", "trim_end")]


# -- the lines --------------------------------------------------------------------------------------
@pytest.mark.parametrize("func", [
    lambda p: (-p[1], p[0], 0),
    lambda p: P.UP * p[0] + P.LEFT * p[1],
    lambda p: (-p[1], p[0]) if p[0] < 100 else (0, 0),  # which only numbers can be given to
], ids=["tuple", "vectors", "a branch"])
def test_a_point_goes_round_in_the_circle_it_is_on(func) -> None:
    line, = one(func, 2., virtual_time=math.pi / 2, dt=.05).stream_lines
    drawn = np.array([at(line, t) for t in np.linspace(0, 1, 40)])
    np.testing.assert_allclose(np.hypot(*drawn.T), 2, atol=.005)
    end = 1.6  # whole steps of twice dt
    np.testing.assert_allclose(drawn[-1], [2 * math.cos(end), 2 * math.sin(end)], atol=1e-3)
    assert len(anchors(line)) < 8, "few curves carry it"


def test_half_of_a_line_is_half_of_its_time() -> None:
    line, = one(lambda p: (1 + p[0], 0, 0), 0., virtual_time=2, padding=100).stream_lines
    assert at(line, .5)[0] == pytest.approx(math.e - 1, abs=.01), "it goes faster and faster"


def test_lines_start_near_their_places_and_end_outside_the_grid() -> None:
    lines = P.StreamLines(lambda p: (2, 0, 0), x_range=(0, 3, 1), y_range=(0, 2, 1), n_repeats=2, padding=1, virtual_time=10)
    assert len(lines.stream_lines) == 24
    starts, ends = (np.array([anchors(m)[k] for m in lines]) for k in (0, -1))
    places = np.array([(x, y) for _ in range(2) for x in range(4) for y in range(3)])
    away = np.abs(starts - places)
    assert 0 < away.max() <= .25 and len(np.unique(away)) > 20
    assert (ends[:, 0] <= 4).all() and (ends[:, 0] > 3.6).all()


def test_a_swift_field_is_asked_more_often_and_one_without_a_value_ends_the_line() -> None:
    line, = one(lambda p: np.array([-p[1], p[0], 0]) / (p[0] ** 2 + p[1] ** 2), .1, virtual_time=1).stream_lines
    drawn = np.array([at(line, t) for t in np.linspace(0, 1, 200)])
    np.testing.assert_allclose(np.hypot(*drawn.T), .1, atol=.01)
    assert np.abs(np.diff(np.unwrap(np.arctan2(*drawn.T[::-1])))).sum() == pytest.approx(100, abs=1), "about 16 times round"
    line, = one(lambda p: (1 / (1 - p[0]), 0, 0) if p[0] < .9 else (math.nan, 0, 0), virtual_time=5).stream_lines
    assert .5 < line.get_right()[0] < 1


def test_a_place_where_nothing_moves_has_no_line() -> None:
    lines = P.StreamLines(lambda p: (p[0], 0, 0), x_range=(-1, 1, 1), y_range=(0, 0, 1), noise_factor=0)
    assert len(lines) == 2
    with pytest.raises(ValueError, match="the field is 0 at every place"):
        one(lambda p: (0, 0, 0))


# -- their colours ------------------------------------------------------------------------------------
def test_colours_go_by_the_magnitude_along_a_line() -> None:
    black, white = P.ManimColor("#000000"), P.ManimColor("#FFFFFF")
    line, = one(lambda p: (1, 0, 0), colors=(black, white), magnitude_range=(0, 4)).stream_lines
    assert line.get_stroke_color().to_hex() == P.ManimColor((.25, .25, .25)).to_hex()
    line, = one(lambda p: (1 + p[0], 0, 0), colors=(black, white), magnitude_range=(1, 5), virtual_time=1.6, padding=9).stream_lines
    paint = line.get_stroke_color()
    first, last = paint.stops[0].color, paint.stops[-1].color
    assert first[0] == pytest.approx(0, abs=.02) and last[0] == pytest.approx((math.e ** 1.6 - 1) / 4, abs=.02)
    line, = one(lambda p: (1, 0, 0), color=P.RED, stroke_width=3, opacity=.5).stream_lines
    assert line.get_stroke_color() == P.ManimColor(P.RED) and (line.get_stroke_width(), line.get_stroke_opacity()) == (3, .5)
    line, = one(lambda p: (1, 1, 0), color_scheme=lambda v: v[1], colors=(black, white), magnitude_range=(0, 1)).stream_lines
    assert line.get_stroke_color() == white


def test_a_gradient_runs_the_way_the_field_grows() -> None:
    line, = one(lambda p: (0, -p[1], 0), 0., 2., colors=("#000000", "#FFFFFF")).stream_lines
    paint = line.get_stroke_color()
    low, high = paint.stops[0].color[0], paint.stops[-1].color[0]
    direction = np.subtract(paint.ends[1][:2], paint.ends[0][:2])
    assert (direction[1] > 0) == (high > low), "the brightest is above, where it is swiftest"


# -- the flow -----------------------------------------------------------------------------------------
def test_a_sliver_goes_at_the_speed_of_the_field(pld_ir, tmp_path) -> None:  # noqa: F811
    lines = P.StreamLines(lambda p: (2, 0, 0), x_range=(-4, 2, 6), y_range=(0, 0, 1), noise_factor=0, padding=2, virtual_time=3, key="s")
    long, short = [float(m.width) for m in lines]
    assert long > 5 and short < 2.01
    scene = P.Scene(fps=FPS)
    scene.add(lines)
    lines.start_animation(warm_up=False, flow_speed=1.5, time_width=.4)
    scene.wait(4)
    ev = Evaluated(pld_ir, scene, tmp_path)
    for i, length in enumerate((long, short)):
        seen = np.array([trims(ev, f, i) for f in range(80)])
        assert (seen[:, 1] - seen[:, 0]).max() == pytest.approx(.4, abs=1e-6)
        inside = (seen[:-1, 0] > 0) & (seen[1:, 1] < 1) & (seen[1:, 0] > seen[:-1, 0])
        assert inside.sum() > 5
        np.testing.assert_allclose(np.diff(seen[:, 1])[inside] * length * FPS, 3, rtol=1e-3)


def test_a_flow_begins_where_the_script_says_so_and_ends_with_whole_lines(pld_ir, tmp_path) -> None:  # noqa: F811
    lines = P.StreamLines(lambda p: (1 + .2 * p[0], .5, 0), x_range=(-1, 1, 1), y_range=(0, 1, 1), virtual_time=1, key="s")
    scene = P.Scene(fps=FPS)
    scene.add(lines)
    scene.wait(.5)
    lines.start_animation()
    scene.wait(2)
    end = lines.end_animation()
    assert end.run_time == pytest.approx(1 * (1.3 + math.pi / 2))
    scene.play(end)
    scene.wait(.2)
    ev = Evaluated(pld_ir, scene, tmp_path)
    for i in range(6):
        seen = np.array([trims(ev, f, i) for f in range(len(ev.frames))])
        np.testing.assert_array_equal(seen[:10], [[0, 1]] * 10)
        np.testing.assert_array_equal(seen[11], seen[11] * 0), "they begin one after another"
        assert (np.ptp(seen[30:50], axis=0) > .5).all()
        np.testing.assert_allclose(seen[-4:], [[0, 1]] * 4, atol=1e-6)
        head = np.diff(seen[45:-4, 1])
        assert head.max() < 1.3 / FPS + 1e-6, "it goes on as fast as it went, and nothing jumps"
    with pytest.raises(ValueError, match=r"start_animation\(\) has not begun one"):
        lines.end_animation()


def test_after_a_flow_the_lines_are_read_placed_copied_and_set_flowing_again(pld_ir, tmp_path) -> None:  # noqa: F811
    scene, lines = P.Scene(fps=FPS), one(lambda p: (1, 0, 0), virtual_time=1)
    dot = P.Dot(key="dot")
    scene.add(lines)
    scene.play(lines.animate.shift(P.UP), run_time=.1)
    lines.start_animation(warm_up=False)
    scene.wait(.3)
    other = lines.copy()
    other.stream_lines[0].node.key = "other"
    scene.add(other.shift(P.DOWN))
    scene.play(lines.end_animation(), other.end_animation())
    dot.next_to(lines, P.UP, buff=0)
    assert float(lines.width) == pytest.approx(1) and dot.get_y() == pytest.approx(1.08)
    whole = lines.copy().shift(P.UP)
    whole.stream_lines[0].node.key = "whole"
    scene.add(dot, whole)
    lines.start_animation(warm_up=False)
    scene.wait(.5)
    ev = Evaluated(pld_ir, scene, tmp_path)
    last = len(ev.frames) - 1
    assert [ev.prop("other", p, last)[0] for p in ("trim_start", "trim_end")] == pytest.approx([0, 1])
    assert [ev.prop("whole", p, last)[0] for p in ("trim_start", "trim_end")] == [0, 1]
    assert trims(ev, last - 11) == pytest.approx([0, 1], abs=1e-6) and trims(ev, last)[0] > .02
    assert np.ptp([ev.prop("other", "trim_end", f)[0] for f in range(9, 20)]) > .3
    with pytest.raises(ValueError, match="has not begun one"):
        whole.end_animation()


def test_lines_are_drawn_one_after_another_in_half_as_long_again(pld_ir, tmp_path) -> None:  # noqa: F811
    lines = P.StreamLines(lambda p: (1, 0, 0), x_range=(-2, 2, 1), y_range=(-2, 2, 1), virtual_time=1, key="s")
    play = lines.create()
    assert play.run_time == pytest.approx(1 + 24 * .5 / 25)
    scene = P.Scene(fps=FPS)
    scene.play(play)
    scene.wait(.1)
    ev = Evaluated(pld_ir, scene, tmp_path)
    middle = [trims(ev, 10, i)[1] for i in range(25)]
    assert sorted(middle) != middle and len({round(v, 3) for v in middle}) > 5
    assert all(trims(ev, len(ev.frames) - 1, i) == [0, 1] for i in range(25))


# -- what is refused ----------------------------------------------------------------------------------
@pytest.mark.parametrize("make, says", [
    (lambda: one(lambda p: (1, 0, 1)), "z=0"),
    (lambda: one(lambda p: (1, 0, 0), three_dimensions=True), "its lines lie in the plane"),
    (lambda: one(lambda p: (1, 0, 0), max_color_scheme_value=3), r"write magnitude_range=\(low, high\)"),
    (lambda: one(lambda p: (1, 0, 0), dt=0), "dt and virtual_time are more than 0"),
    (lambda: one(lambda p: (P.expr.time(), 0, 0)), "can't follow a value or the time"),
    (lambda: one(lambda p: (P.ValueTracker(1).value if p[0] < 9 else 0, 0, 0)), "can't follow a value or the time"),
    (lambda: one(lambda p: (1, 0, 0)).start_animation(line_animation_class=P.ShowPassingFlash), "time_width"),
])
def test_what_has_no_meaning_here_is_refused_by_name(make, says) -> None:
    with pytest.raises((ValueError, TypeError), match=says):
        make()

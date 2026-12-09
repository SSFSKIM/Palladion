"""Manim's creation animations against evaluation of the built package (`golden.py`)."""

from __future__ import annotations

import pytest

from palladion import rate as R
from palladion.animation import Create, DrawBorderThenFill, ShowSubmobjectsOneByOne, Write
from palladion.geometry import Line, Square
from palladion.mobject import VGroup

from . import golden

CASES = golden.load("v5_creation")
# The reveals that end with every member drawn: their rate function is not reversed.
DRAWN = ("Create", "DrawBorderThenFill", "Write")


@pytest.mark.parametrize("case", CASES, ids=[c["name"] for c in CASES])
def test_the_evaluated_package_equals_manim_at_every_frame(case, pld_ir, tmp_path) -> None:
    ev, keys = golden.compare(case, pld_ir, tmp_path)
    *_, cls, _subject, kwargs = case["steps"][-1]
    if cls not in DRAWN or kwargs.get("reverse_rate_function"):
        return
    # A finished reveal leaves the whole path: its range is exactly [0, 1] from the play's
    # end on, where the engine draws a node by its resource again (no cost left behind).
    for key in keys:
        if case["present"]["after"][keys.index(key)]:
            for frame in (1 + case["frames"], 2 + case["frames"]):
                assert ev.prop(key, "trim_start", frame) == [0.0] and ev.prop(key, "trim_end", frame) == [1.0]


def test_each_reveals_default_rate_function_ends_at_exactly_one() -> None:
    """What lets a finished reveal leave the range [0, 1] with no clean-up clip."""
    for f in (R.smooth, R.double_smooth, R.linear):
        assert f(1.0) == 1.0, f.__name__
    assert (Create(Square()).rate_func, DrawBorderThenFill(Square()).rate_func, Write(Square()).rate_func) == (
        R.smooth, R.double_smooth, R.linear)


def _strokes(n: int) -> list:
    return [Line([i, 0, 0], [i, 1, 0]) for i in range(n)]


def test_writes_defaults_count_the_members_when_they_are_read_not_at_the_authors_line() -> None:
    """Manim's `_set_default_config_from_length`, counted where the timeline reads it:
    a family that grows after the line is counted as it stands then."""
    g = VGroup(*_strokes(3))
    w = Write(g)
    assert (w.run_time, w.lag_ratio) == (1, 0.2)
    g.add(*_strokes(18))
    assert (w.run_time, w.lag_ratio) == (2, 4.0 / 21)
    given = Write(g, run_time=0.5, lag_ratio=0.5)
    assert (given.run_time, given.lag_ratio) == (0.5, 0.5)


def test_show_submobjects_one_by_one_takes_a_list_as_manim_does() -> None:
    a, b = Square(), Square()
    anim = ShowSubmobjectsOneByOne([a, b])
    assert list(anim.mobject) == [a, b]


def test_spiral_in_refuses_a_shape_whose_points_python_does_not_hold() -> None:
    """Its turn is about each shape's centre of mass, the mean of its control points."""
    from palladion.animation import SpiralIn
    from palladion.core import Path
    from palladion.mobject import Group, Mobject
    from palladion.timeline import Scene, Sequential

    wrapped = Mobject(Path([0, 1], [(0.0, 0.0), (1.0, 0.0)]))
    s = Scene(fps=30)
    s.timeline = Sequential(SpiralIn(Group(Square(), wrapped)))
    with pytest.raises(NotImplementedError, match="centre of mass"):
        s.to_wire()

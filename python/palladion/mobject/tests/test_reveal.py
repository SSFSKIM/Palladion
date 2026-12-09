"""The reveal question (C3 AD8; `Mobject._reveal`): a path answers with its visible range,
and a handle that has no proportion to show refuses, naming why."""

from __future__ import annotations

import pytest

from palladion import expr as X
from palladion.core import Tracker
from palladion.mobject import Mobject, VGroup, VMobject


def _path() -> VMobject:
    return VMobject().set_points_as_corners([(0, 0, 0), (1, 0, 0), (1, 1, 0)])


def test_a_path_answers_with_its_trim_for_the_ends_given() -> None:
    path = _path()
    (end,) = path._reveal(None, lambda p: 0.5 * p)
    assert end.node is path.node and end.prop == "trim_end"
    assert end.value(0.5, (1.0,)) == (0.25,)
    start, end = path._reveal(lambda p: p * p, lambda p: p)
    assert (start.prop, end.prop) == ("trim_start", "trim_end")
    assert start.value(0.5, (0.0,)) == (0.25,) and end.value(0.5, (1.0,)) == (0.5,)
    assert path._reveal(None, None) == []


def test_the_proportion_may_be_an_expression_of_progress() -> None:
    (end,) = _path()._reveal(None, lambda p: p * 0.5)
    (value,) = end.value(X.param(0), (1.0,))
    assert isinstance(value, X.Expr)


@pytest.mark.parametrize("handle", [lambda: VGroup(_path()), lambda: Mobject(Tracker())], ids=["collection", "wrapped"])
def test_a_handle_with_no_path_refuses_and_names_why(handle) -> None:
    with pytest.raises(NotImplementedError, match="visible range"):
        handle()._reveal(None, lambda p: p)


def test_a_path_measured_by_arc_length_refuses_and_names_the_mode() -> None:
    """Manim reveals by proportion of curves: on segments of lengths 1 and 3, half of the
    reveal ends at x = 1, where arc length would end at x = 2."""
    from palladion.ir import schema_fb as fb

    path = VMobject().set_points_as_corners([(0, 0, 0), (1, 0, 0), (4, 0, 0)])
    path.node.trim_mode = fb.TrimMode.ArcLength
    with pytest.raises(NotImplementedError, match="ArcLength"):
        path._reveal(None, lambda p: p)

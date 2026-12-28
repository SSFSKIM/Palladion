"""A layout read after a play that morphed one of its items: the room its items were laid out in."""

from __future__ import annotations

import numpy as np
import pytest

import palladion as P
from palladion.ir.diagnostics import DiagnosticError
from palladion.layout.tests.test_number_items import measured, read  # noqa: F401
from palladion.runner.tests.test_runner import needs_daemon, runtime  # noqa: F401

pytestmark = [needs_daemon, pytest.mark.usefixtures("measured")]

CHANGES = {
    "matching": lambda a, c: P.TransformMatchingTex(a, c),
    "transform": lambda a, c: P.Transform(a, c),
    "scale": lambda a, c: a.animate.scale(2),
    "fade": lambda a, c: P.FadeOut(a),
}


@pytest.mark.parametrize("inside", [False, True])
@pytest.mark.parametrize("change", CHANGES)
def test_the_room_is_read_where_the_layout_stands(change, inside):
    a, b = P.MathTex("a"), P.MathTex("b")
    grid = P.Grid(a, b, columns=2, column_gap=.2).shift(P.LEFT)
    shown = P.Group(grid, P.Dot((3, 0, 0))) if inside else grid
    c = P.MathTex(r"\frac{c}{2}+3").move_to(a)
    room, whole = read(grid), read(shown)
    s = P.Scene(fps=30)
    s.add(shown)
    s.play(CHANGES[change](a, c))
    np.testing.assert_allclose(read(grid), room, atol=1e-9)
    if change != "scale":  # a group of it answers as before: what its members draw
        np.testing.assert_allclose(read(shown), whole, atol=1e-9)
    np.testing.assert_allclose(read(P.SurroundingRectangle(grid, buff=0)), room, atol=1e-9)
    s.play(shown.animate.shift(P.UP))
    np.testing.assert_allclose(read(grid), room + [0, 1, 0, 1], atol=1e-9)
    s.to_wire()


def test_a_copy_is_laid_out_with_what_a_morphed_item_draws_and_another_layout_is_not_read():
    a = P.MathTex("a")
    grid = P.Grid(a, P.MathTex("b"), columns=2)
    s = P.Scene(fps=30)
    s.add(grid)
    s.play(P.Transform(a, P.MathTex("c")))
    assert grid.copy().width == pytest.approx(P.Grid(P.MathTex("c"), P.MathTex("b"), columns=2).width)
    assert grid.width == pytest.approx(P.Grid(P.MathTex("a"), P.MathTex("b"), columns=2).width)
    s.play(grid.animate.layout(column_gap=1))
    with pytest.raises(DiagnosticError, match="PLAY_READ_UNKNOWN"):  # laid out again: its room is the build's
        grid.get_center()

"""A constant expression is its number where the SDK branches on a value (K1.j's traced
`==` on an expression): what took a number's branch before takes it still, and only a
value that varies takes the general path."""

from __future__ import annotations

import numpy as np
import pytest

from palladion import expr as X
from palladion.mobject import VMobject
from palladion.mobject.manim_math import partial_bezier_points

CUBIC = np.array([(0.0, 0.0, 0.0), (1.0, 0.0, 0.0), (2.0, 1.0, 0.0), (3.0, 0.0, 0.0)])


@pytest.mark.parametrize("a, b, end", [(X.const(1), 1, -1), (0, X.const(0), 0)], ids=["a=1", "b=0"])
@pytest.mark.parametrize("n", [2, 3, 4])
def test_a_constant_expression_bound_takes_the_endpoint_shortcut(a, b, end, n) -> None:
    pts = CUBIC[:n]
    got = partial_bezier_points(pts, a, b)
    assert got.dtype == np.float64 and np.array_equal(got, np.repeat(pts[end][None], n, axis=0))


def test_a_constant_expression_background_stroke_width_of_zero_is_accepted() -> None:
    v = VMobject().set_points_as_corners([(0, 0, 0), (1, 0, 0), (1, 1, 0)])
    assert v.set_background_stroke(width=X.const(0)) is v
    with pytest.raises(NotImplementedError, match="background stroke"):
        v.set_background_stroke(width=X.time())  # a width that varies is still refused

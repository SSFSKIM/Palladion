"""Sites in animation/ and morph/ that compared an author's value with `==` or `!=`: an
expression there is judged as an expression, the same whether `==` of an expression is
identity or a traced condition (C1's K1.j), each beside the number that builds."""

from __future__ import annotations

import pytest

from palladion import Circle, FadeOut, FadeTransform, Homotopy, Square
from palladion import expr as X
from palladion.animation.fading import _is_zero
from palladion.timeline import Scene, Sequential, Wait

from ._warp_functions import H


def build(animation, *adds) -> None:
    s = Scene(fps=30)
    s.add(*adds)
    s.timeline = Sequential(animation, Wait(1 / 30))
    s.to_wire()


def test_a_fade_transform_along_an_arc_given_as_an_expression_is_refused_and_no_arc_builds() -> None:
    a, b = Square(), Circle()
    with pytest.raises(NotImplementedError, match="path_arc moves the points"):
        FadeTransform(a, b, path_arc=X.time())
    build(FadeTransform(a, b, path_arc=0), a)


def test_a_handle_factor_given_as_an_expression_is_refused_and_manims_builds() -> None:
    s = Square()
    s.pre_function_handle_to_anchor_scale_factor = X.time()
    with pytest.raises(NotImplementedError, match="of their distance before the map"):
        build(Homotopy(H.bend, s, run_time=1), s)
    s = Square()
    s.pre_function_handle_to_anchor_scale_factor = 0.01
    build(Homotopy(H.bend, s, run_time=1), s)


def test_a_fade_out_whose_rate_gives_an_expression_at_0_builds_on_the_general_path() -> None:
    """An expression is not the number 0 whatever its `==` builds: the fade takes the path
    that reads its value at the start, as for any rate not known to start at 0."""
    assert _is_zero(0.0) and _is_zero(0) and not _is_zero(X.const(0.0)) and not _is_zero(X.time())
    s = Square()
    build(FadeOut(s, rate_func=lambda t: X.lift(t) * 1.0), s)
    s = Square()
    build(FadeOut(s), s)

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


def test_a_fade_out_whose_rate_varies_at_0_builds_on_the_general_path() -> None:
    """An expression that varies is not known to be 0, whatever its `==` builds: the fade
    takes the path that reads its value at the start, as for any rate not known to start
    at 0. The control: an ordinary FadeOut."""
    assert not _is_zero(X.time()) and not _is_zero(X.lift(0.0) + X.time())
    s = Square()
    build(FadeOut(s, rate_func=lambda t: t + X.time()), s)
    s = Square()
    build(FadeOut(s), s)


def test_numbers_known_to_be_0_take_the_fade_out_that_ends_as_it_was() -> None:
    """A NumPy zero and a constant expression of 0 are the number 0 (`known_number`): a
    fade out with such a rate ends as it was, so a FadeTransform onto it afterwards finds
    the target as authored and builds, as with a plain rate."""
    import numpy as np

    from palladion.animation.fading import known_number

    assert all(_is_zero(v) for v in (0, 0.0, np.float32(0), np.int64(0), X.const(0.0), X.lift(0.0) * 1.0))
    assert known_number(np.float32(0.5)) == 0.5 and known_number(X.time()) is None and known_number("0") is None
    for rate in (lambda t: t * np.float32(1), lambda t: t * X.lift(1.0), None):
        a, b = Square(), Circle()
        fade = FadeOut(b) if rate is None else FadeOut(b, rate_func=rate)
        s = Scene(fps=30)
        s.add(a, b)
        s.timeline = Sequential(fade, FadeTransform(a, b), Wait(1 / 30))
        s.to_wire()


def test_change_speed_names_a_speed_that_varies_and_builds_numbers() -> None:
    """ChangeSpeed's shares and speeds are numbers its constructor reads once: a
    tracker's value (an expression that varies) is refused by name, before any arithmetic
    on it, whatever `==` of an expression builds; numbers (NumPy's and a constant
    expression's included) build."""
    import numpy as np

    from palladion import ChangeSpeed, Rotate
    from palladion.mobject import ValueTracker

    with pytest.raises(NotImplementedError, match=r"ChangeSpeed: speedinfo maps 1 to .*a value that varies"):
        ChangeSpeed(Rotate(Square()), {1: ValueTracker(2).get_value()})
    for speed in (2, np.float32(2), X.const(2.0)):
        s = Square()
        build(ChangeSpeed(Rotate(s), {1: speed}), s)

def test_a_0d_array_is_the_number_or_the_expression_it_holds() -> None:
    """NumPy's 0-d arrays (what `np.array(2.0)` and `np.where` on numbers give) are read as
    the number or the object they hold; higher-dimensional arrays are not numbers."""
    import numpy as np

    from palladion import ChangeSpeed, Rotate
    from palladion.animation.fading import known_number, unwrapped

    assert known_number(np.array(2.0)) == 2.0 and known_number(np.array(np.float32(0))) == 0.0
    assert known_number(np.array([2.0])) is None and unwrapped(np.asarray(X.time(), dtype=object)) is X.time()
    s = Square()
    build(ChangeSpeed(Rotate(s), {1: np.array(2.0)}), s)  # a 0-d speed builds, as at 171db89f
    with pytest.raises(NotImplementedError, match="a value that varies"):
        ChangeSpeed(Rotate(Square()), {1: np.asarray(X.time(), dtype=object)})
    with pytest.raises(NotImplementedError, match="a value that varies"):
        ChangeSpeed(Rotate(Square()), {1: np.array([2.0])})


def test_a_fade_rate_starting_at_a_0d_zero_ends_as_it_was() -> None:
    """`np.where` on numbers gives a 0-d array: a rate starting at such a zero is known to
    start at 0, so a FadeTransform onto the faded target afterwards builds, as with a
    plain rate. A rate starting at a 0-d array of a varying expression takes the general
    path."""
    import numpy as np

    rate = lambda t: np.where(t < 0.5, np.float32(0), t * np.float32(1))  # noqa: E731
    a, b = Square(), Circle()
    s = Scene(fps=30)
    s.add(a, b)
    s.timeline = Sequential(FadeOut(b, rate_func=rate), FadeTransform(a, b), Wait(1 / 30))
    s.to_wire()
    assert not _is_zero(np.asarray(X.time(), dtype=object)) and _is_zero(np.where(True, np.float32(0), 1.0))


def test_an_arc_or_a_handle_factor_given_as_a_0d_array_of_an_expression_is_refused_by_name() -> None:
    import numpy as np

    a, b = Square(), Circle()
    with pytest.raises(NotImplementedError, match="path_arc moves the points"):
        FadeTransform(a, b, path_arc=np.asarray(X.time(), dtype=object))
    build(FadeTransform(a, b, path_arc=np.array(0.0)), a)
    s = Square()
    s.pre_function_handle_to_anchor_scale_factor = np.asarray(X.time(), dtype=object)
    with pytest.raises(NotImplementedError, match="of their distance before the map"):
        build(Homotopy(H.bend, s, run_time=1), s)
    s = Square()
    s.pre_function_handle_to_anchor_scale_factor = np.array(0.01)
    build(Homotopy(H.bend, s, run_time=1), s)


def _deep(n: int = 5000):
    v = X.time()
    for _ in range(n):
        v = v + 1
    return v


def test_a_refusal_shows_a_deep_expression_bounded() -> None:
    """A value past the recursion limit is shown by the expression's bounded rendering,
    not by `repr`; the control, a number, is shown as it is."""
    import sys

    from palladion import ChangeSpeed, Rotate

    deep = _deep(sys.getrecursionlimit() + 100)
    with pytest.raises(NotImplementedError, match="a value that varies") as got:
        ChangeSpeed(Rotate(Square()), {1: deep})
    assert len(str(got.value)) < 1500
    s = Square()
    s.pre_function_handle_to_anchor_scale_factor = deep
    with pytest.raises(NotImplementedError, match="of their distance before the map") as got:
        build(Homotopy(H.bend, s, run_time=1), s)
    assert len(str(got.value)) < 1500
    s = Square()
    s.pre_function_handle_to_anchor_scale_factor = 0.001
    with pytest.raises(NotImplementedError, match=r"to 0\.001 of their distance"):
        build(Homotopy(H.bend, s, run_time=1), s)

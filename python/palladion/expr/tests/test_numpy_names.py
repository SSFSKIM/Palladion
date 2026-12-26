"""`X` has NumPy's functions of a value by NumPy's names, and a smooth step."""

from __future__ import annotations

import math

import numpy as np
import pytest

from palladion import expr as X

VALUES = (-3., -1., -.25, -0., 0., .25, .5, 1., 2.75, math.inf, -math.inf, math.nan)


def same(a, b) -> bool:
    return np.array_equal(np.float64(a), np.float64(b), equal_nan=True)


def test_every_numpy_function_of_a_value_is_there_under_its_name() -> None:
    x = X.param(0)
    names = [n for n in np.__all__ if X._known(getattr(np, n))]
    assert {"abs", "absolute", "clip", "sign", "square", "power", "maximum", "arctan2", "atan2"} <= set(names)
    for name in names:
        f = getattr(np, name)
        args = (x, 0., 1.) if name == "clip" else (x > 0, x, 1.) if name == "where" else \
            (x > 0, x > 1)[:f.nin] if name.startswith("logical") else (x, 2.)[:f.nin]
        got, theirs = getattr(X, name)(*args), f(*args)
        assert got is theirs or got == theirs, name  # one expression, whichever way it is written


@pytest.mark.parametrize("a", VALUES)
def test_clip_sign_and_abs_answer_as_numpy(a) -> None:
    with np.errstate(all="ignore"):
        assert same(float(X.sign(X.const(a))), np.sign(a)) and same(float(np.sign(X.const(a))), np.sign(a))
        assert math.copysign(1, float(X.sign(X.const(a)))) == math.copysign(1, np.sign(a)) or a != a
        assert same(float(X.abs(X.const(a))), np.abs(a))
        assert same(float(X.clip(a, -1, 1)), np.clip(a, -1, 1))
        assert same(float(X.clip(a, -1)), np.clip(a, -1, None))
        assert same(float(np.clip(X.const(a), None, 1)), np.clip(a, None, 1))
        assert same(float(X.clip(a, min=0, max=2)), np.clip(a, 0, 2))


def test_a_smooth_step_goes_over_its_range_either_way() -> None:
    at = lambda a, **kw: float(X.smoothstep(X.const(a), **kw))  # noqa: E731
    assert [at(a) for a in (-1, 0, .25, .5, 1, 7)] == [0, 0, .15625, .5, 1, 1]
    assert [at(a, over=(3, 1)) for a in (4, 3, 2, 1, 0)] == [0, 0, .5, 1, 1]
    from palladion.rate import smoothstep

    assert all(at(t) == smoothstep(t) for t in np.linspace(0, 1, 33))  # Manim's rate function of the name
    with pytest.raises(ValueError, match="two different values"):
        X.smoothstep(X.param(0), over=(1, 1))


def test_a_smooth_step_is_written_as_in_every_shading_language() -> None:
    x, a, b = X.param(0), X.param(1), X.param(2)
    assert X.smoothstep(3, 1, x) is X.smoothstep(x, over=(3, 1)) and X.smoothstep(a, b, x) is X.smoothstep(x, over=(a, b))
    assert X.smoothstep(0, 1, x) is X.smoothstep(x)
    assert [float(X.smoothstep(1, 3, X.const(v))) for v in (0, 1, 2, 3, 4)] == [0, 0, .5, 1, 1]
    with pytest.raises(ValueError, match="two different values"):
        X.smoothstep(1, 1, x)
    with pytest.raises(ValueError, match=r"the value stands last in smoothstep, `X.smoothstep\(1, 3, value\)`"):
        X.smoothstep(x, 1, 3)
    for given, over in (((1, x), None), ((), None), ((0, 1, x), (0, 2))):
        with pytest.raises(TypeError, match=r"`X.smoothstep\(1, 3, distance\)`"):
            X.smoothstep(*given, over=over)


def test_a_name_it_does_not_have_is_refused_with_near_ones() -> None:
    with pytest.raises(AttributeError, match="NumPy's hypot has no form that follows a value"):
        X.hypot
    with pytest.raises(AttributeError, match="no 'smooth_step'; near it: .*smoothstep"):
        X.smooth_step
    with pytest.raises(AttributeError, match="maximum"):
        X.maximun
    assert not hasattr(X, "_nothing")

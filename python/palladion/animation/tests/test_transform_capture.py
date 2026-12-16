"""What a chain or a wrapper keeps from the author across a Transform's replay: the values
its calls were given when they were made, and the defaults its held animation counted."""

from __future__ import annotations

import numpy as np
import pytest

import palladion as P
from palladion import expr as X
from palladion.animation import ChangeSpeed
from palladion.morph import Transform


def _wire(vector, *, mutate=None, copied=False, replayed=True):
    """A circle that moves by `vector(...)` and is morphed into a square: the move first
    (`replayed=False`, nothing changed its views) or after the morph (the chain is replayed
    on the morph's result). `mutate` changes the author's vector in place once the chain is
    built, as an author reusing a variable would."""
    a, b = P.Circle(), P.Square()
    v = vector()
    move = a.animate.shift(v)
    if copied:
        move = move.copy()
    if mutate is not None:
        mutate(v)
    scene = P.Scene(fps=30)
    scene.add(a)
    morph = Transform(a, b, key="t")
    scene.timeline = P.Sequential(morph, move) if replayed else P.Sequential(move, morph)
    return scene.to_wire()


def _right_array():
    return P.RIGHT.copy()


def _right_list():
    return [1.0, 0.0, 0.0]


def _to_up(v):
    v[:] = np.asarray(P.UP) if isinstance(v, np.ndarray) else list(P.UP)


@pytest.mark.parametrize("vector", [_right_array, _right_list], ids=["array", "list"])
@pytest.mark.parametrize("copied", [False, True], ids=["chain", "copied chain"])
@pytest.mark.parametrize("replayed", [True, False], ids=["after the morph", "before the morph"])
def test_a_chain_keeps_the_values_its_calls_were_given(vector, copied, replayed):
    kept = _wire(vector, copied=copied, replayed=replayed)
    assert _wire(vector, mutate=_to_up, copied=copied, replayed=replayed) == kept
    up = _wire(lambda: np.array(P.UP) if vector is _right_array else list(P.UP), copied=copied, replayed=replayed)
    assert up != kept  # the vector is part of the wire, so the comparison above can tell the two apart


def test_a_chain_keeps_its_handles_and_expressions_as_themselves():
    a, c = P.Circle(), P.Triangle()
    seconds = X.time()
    chain = c.animate.next_to(a, P.RIGHT).scale(seconds)
    (_, (target, direction), _), (_, (factor,), _) = chain._calls
    assert target is a and factor is seconds
    assert direction is not P.RIGHT and np.array_equal(direction, P.RIGHT)  # a value, copied


def _write_after_morph(n, held):
    a = P.Circle()
    b = P.VGroup(*(P.Square() for _ in range(n)))
    scene = P.Scene(fps=30)
    scene.add(a)
    scene.timeline = P.Sequential(Transform(a, b, key="grow"), held(a))
    return scene.to_wire()


def test_a_held_write_keeps_its_defaults_as_defaults():
    def held(a):
        return ChangeSpeed(P.Write(a), {0: 1})

    assert _write_after_morph(3, held)  # three members give the defaults the circle gave
    with pytest.raises(NotImplementedError, match=r"TRANSFORM_DEFAULT.*ChangeSpeed holds.*run_time=2.*lag_ratio=0.2"):
        _write_after_morph(15, held)


def test_the_remedy_for_a_held_write_is_the_unscaled_settings():
    def given(a):
        return ChangeSpeed(P.Write(a, run_time=2, lag_ratio=0.2), {0: 1})

    assert _write_after_morph(15, given)

    def half_given(a):
        return ChangeSpeed(P.Write(a, run_time=2), {0: 1})

    # Manim 0.20.1 caps Write's lag at 0.2: 15 changes only the duration,
    # whereas at 25 members the default lag falls to 4 / 25.
    assert _write_after_morph(15, half_given)
    with pytest.raises(NotImplementedError, match=r"TRANSFORM_DEFAULT.*run_time=2.*lag_ratio=0.16"):
        _write_after_morph(25, half_given)

    def both_given(a):
        return ChangeSpeed(P.Write(a, run_time=2, lag_ratio=0.16), {0: 1})

    assert _write_after_morph(25, both_given)

"""What a chain of calls keeps from the author: the values its calls were given when they were made, whatever
changes the object's shape before it."""

from __future__ import annotations

import numpy as np
import pytest

import palladion as P
from palladion import expr as X
from palladion.morph import Transform


def _wire(vector, *, mutate=None, copied=False, replayed=True):
    """A circle that moves by `vector(...)` and is morphed into a square: the move first
    (`replayed=False`) or after the morph. `mutate` changes the author's vector in place once the chain is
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

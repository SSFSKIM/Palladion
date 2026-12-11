"""The plot's samples with the axes read once (C3 V7): a plot whose samples are converted
as one array, the axes' ends read once for the plot (`Axes._held_map`, `graphing.py`
`_held_samples`), is the same bit for bit as one whose every sample calls
`coords_to_point`: its sampled rows, its placement points and the scene's wire."""

from __future__ import annotations

import contextlib
import math
import random

import numpy as np
import pytest

from palladion.plot import Axes, LogBase
from palladion.plot.axes import Axes as _Axes
from palladion.timeline import Scene


@contextlib.contextmanager
def _per_sample():
    """Every sample converted by `coords_to_point` alone, as before the hoist."""
    saved = _Axes._held_map
    _Axes._held_map = lambda self: None
    try:
        yield
    finally:
        _Axes._held_map = saved


def _fingerprint(build) -> tuple:
    """The plot's placement points and the scene's wire; or what building it raised."""
    try:
        axes, graph = build()
    except Exception as e:  # noqa: BLE001 -- compared: the same refusal either way
        return type(e), str(e)
    try:
        points = graph.points.tobytes()
    except TypeError as e:  # a plot that follows a value has no points in Python
        points = str(e)
    s = Scene()
    s.add(axes, graph)
    return points, s.to_wire()


def _same(build) -> None:
    with _per_sample():
        old = _fingerprint(build)
    new = _fingerprint(build)
    assert type(old[0]) is type(new[0]), (old, new)
    assert old[0] == new[0], "the placement points differ"
    assert old[1] == new[1], "the wire differs"


def _axes(kind: int, rng: random.Random):
    if kind == 0:
        return Axes()
    if kind == 1:
        return Axes(x_range=(0, 2.25, 0.5), y_range=(0, 4.5, 1), x_length=5.6, y_length=5.0)
    if kind == 2:
        return Axes(x_range=(-3.3, 7.1, 0.7), y_range=(2, 9, 1.5), x_length=8.1, y_length=3.7)
    if kind == 3:
        return Axes(x_range=(0, 3, 1), y_range=(-2, 3, 1), y_axis_config={"scaling": LogBase()})
    a = Axes(x_range=(rng.uniform(-9, -1), rng.uniform(1, 9), rng.uniform(0.2, 2)),
             y_range=(rng.uniform(-9, -1), rng.uniform(1, 9), rng.uniform(0.2, 2)),
             x_length=rng.uniform(2, 12), y_length=rng.uniform(2, 7))
    a.shift((rng.uniform(-3, 3), rng.uniform(-2, 2), 0.0))
    a.rotate(rng.uniform(-1, 1))
    a.scale(rng.uniform(0.3, 2.5))
    return a


FUNCTIONS = {
    "ceil": lambda x: (math.ceil(2 * x) / 2) ** 2,  # needs a number: sampled
    "int": lambda x: 1 if x < 0.5 else 3,  # an int, exactly a float
    "big int": lambda x: 2**60 if x > 1 else 0,  # an int a float does not hold: one at a time
    "float": lambda x: math.sin(x) * 1.7 + 0.25,
    "nan": lambda x: float("nan") if 0.9 < x < 1.1 else x,
}


@pytest.mark.parametrize("fn", sorted(FUNCTIONS))
@pytest.mark.parametrize("kind", range(4))
def test_sampled_plot_is_the_same(kind, fn):
    f = FUNCTIONS[fn]
    rng = random.Random(kind)

    def build():
        axes = _axes(kind, rng)
        lo, hi = axes.x_range[:2]
        return axes, axes.plot(f, x_range=(lo, hi), samples=97)

    _same(build)


@pytest.mark.parametrize("seed", range(12))
def test_moved_axes_random(seed):
    def build():
        rng = random.Random(seed)
        axes = _axes(4, rng)
        lo, hi = axes.x_range[:2]
        c = rng.uniform(-2, 2)
        return axes, axes.plot(lambda x: math.floor(x * 3) / 3 + c, x_range=(lo, hi), samples=rng.randint(2, 300))

    _same(build)


def test_traced_plot_unchanged():
    """A function that traces converts its expression as before (the held map is for numbers)."""
    _same(lambda: (lambda a: (a, a.plot(lambda x: x * x - 1, x_range=(-1, 2))))(Axes()))


def test_rows_equal_coords_to_point():
    rng = np.random.default_rng(3)
    for kind in range(5):
        axes = _axes(kind, random.Random(kind))
        held = axes._held_map()
        assert held is not None
        xs = list(rng.uniform(0.1, 2.9, 200))
        ys = [float(v) for v in rng.uniform(0.1, 2.9, 200)]
        rows = held(xs, ys)
        for x, y, row in zip(xs, ys, rows, strict=True):
            assert row.tobytes() == np.asarray(axes.coords_to_point(x, y)).tobytes()


def test_axes_moved_by_an_expression_are_not_held():
    from palladion.mobject import ValueTracker

    axes = Axes()
    axes.shift((ValueTracker(0.5).value, 0.0, 0.0))
    assert axes._held_map() is None
    _same(lambda: (lambda a: (a, a.plot(lambda x: x * x - 1, x_range=(-1, 2))))(
        Axes().shift((ValueTracker(0.5).value, 0.0, 0.0))))

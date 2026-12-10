"""Axes (C3 AD12, V7 M1): the axes are a grouping owner whose conversions follow it, and
plots traced or sampled (`test_curves.py` has the rest of M2's curves). Manim's numbers for the
furniture are the goldens (`test_goldens.py`)."""

from __future__ import annotations

import math

import numpy as np
import pytest

from palladion.core import ParametricCurve, SampledCurve
from palladion.plot import Axes, NumberLine


def test_coordinates_map_as_manims() -> None:
    a = Axes(x_range=(-1, 5, 1), y_range=(-2, 3, 1), x_length=6, y_length=4)
    assert np.allclose(a.c2p(0, 0), (-2, -0.4, 0)) and np.allclose(a.c2p(1, 2), (-1, 1.2, 0))
    assert np.allclose(a.c2p(-1, -2), (-3, -2, 0)) and np.allclose(a.c2p(5, 3), (3, 2, 0))
    assert np.allclose(a.p2c(a.c2p(1.5, 2.5)), (1.5, 2.5))


def test_the_axes_hold_their_number_lines_and_move_as_a_group() -> None:
    a = Axes(x_range=(-1, 5, 1), y_range=(-2, 3, 1), x_length=6, y_length=4)
    assert isinstance(a.x_axis, NumberLine) and a.axes.submobjects == [a.x_axis, a.y_axis]
    assert a.node.children[0] is a.x_axis.node and a.x_axis.node.parent is a.node
    assert a.x_axis.node.stroke_width == pytest.approx(0.02)
    before = a.c2p(1, 2)
    a.shift((1, 0.5, 0)).scale(2, about_point=(0, 0, 0))
    assert np.allclose(a.c2p(1, 2), 2 * (before + (1, 0.5, 0)))
    assert np.allclose(a.p2c(a.c2p(1.5, -1)), (1.5, -1))
    assert np.allclose(a.node.translation, (0, 0, 0))  # its node only scopes the number lines


def test_a_plot_is_traced_and_falls_back_to_sampling() -> None:
    a = Axes(x_range=(0, 4, 1), y_range=(0, 4, 1), x_length=4, y_length=4)
    traced = a.plot(lambda x: x * x / 4).node
    assert isinstance(traced, ParametricCurve) and traced.t_range == (0.0, 4.0)
    assert traced.stroke_width == pytest.approx(0.04)
    sampled = a.plot(lambda x: math.sqrt(x)).node  # scene points, at 1024 parameters across the range
    assert isinstance(sampled, SampledCurve) and sampled.values.shape == (1024, 2)
    assert tuple(sampled.values[0]) == pytest.approx(tuple(a.c2p(0, 0)[:2]), abs=1e-12)
    assert tuple(sampled.values[-1]) == pytest.approx(tuple(a.c2p(4, 2)[:2]), abs=1e-12)
    assert isinstance(a.plot(lambda x: x, samples=11).node, SampledCurve)


def test_a_function_that_needs_a_number_is_sampled() -> None:
    assert isinstance(Axes().plot(lambda x: x.real).node, SampledCurve)


def test_a_sampled_plot_is_called_inside_its_domain() -> None:
    Axes(x_range=(-1, 4, 1), x_length=4).plot(math.sqrt, x_range=(0, 4))


def test_a_descending_sampled_plot_keeps_its_order() -> None:
    node = Axes(x_range=(-1, 1, 1), y_range=(-1, 1, 1), x_length=2, y_length=2).plot(
        lambda x: float(x), x_range=(1, -1), samples=3).node
    assert list(node.values[:, 1]) == [1.0, 0.0, -1.0]


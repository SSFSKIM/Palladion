"""Axes (C3 AD12): Manim's placement of linear axes, their tips and ticks, and plots
traced or sampled. Values are Manim CE 0.20.1's for these inputs, read off the pinned
release; V3's M2 commits them as goldens."""

from __future__ import annotations

import math

import numpy as np
import pytest

from palladion.core import ParametricCurve, SampledCurve
from palladion.plot import Axes


def test_coordinates_map_as_manims() -> None:
    a = Axes(x_range=(-1, 5, 1), y_range=(-2, 3, 1), x_length=6, y_length=4)
    assert np.allclose(a.c2p(0, 0), (-2, -0.4, 0)) and np.allclose(a.c2p(1, 2), (-1, 1.2, 0))
    assert np.allclose(a.c2p(-1, -2), (-3, -2, 0)) and np.allclose(a.c2p(5, 3), (3, 2, 0))
    assert np.allclose(a.p2c(a.c2p(1.5, 2.5)), (1.5, 2.5))


def anchors(path) -> np.ndarray:
    return path.get_anchors()[:, :2]


def test_axis_lines_tips_and_ticks_sit_where_manims_do() -> None:
    a = Axes(x_range=(-1, 5, 1), y_range=(-2, 3, 1), x_length=6, y_length=4)
    line, tip, ticks = a.x_axis.line, a.x_axis.tip, a.x_axis.ticks
    assert np.allclose(anchors(line), ((-3, -0.4), (2.65, -0.4)))
    assert np.allclose(anchors(tip)[::2], ((3, -0.4), (2.65, -0.225), (2.65, -0.575)))
    assert np.allclose(anchors(ticks)[::2, 0], (-3, -1, 0, 1, 2))  # 0 excluded, 5 under the tip
    assert np.allclose(anchors(ticks)[:2], ((-3, -0.5), (-3, -0.3)))
    line, ticks = a.y_axis.line, a.y_axis.ticks
    assert np.allclose(anchors(line), ((-2, -2), (-2, 1.65)))
    assert np.allclose(anchors(ticks)[::2, 1], (-2, -1.2, 0.4, 1.2))
    assert line.node.stroke_width == pytest.approx(0.02)
    assert [n.type_name for n in a.node.children] == ["NumberLine", "NumberLine"]
    assert [n.type_name for n in a.x_axis.node.children] == ["VMobject"] * 3


def test_the_axes_move_as_a_group_and_their_coordinates_follow() -> None:
    a = Axes(x_range=(-1, 5, 1), y_range=(-2, 3, 1), x_length=6, y_length=4)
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
    sampled = a.plot(lambda x: math.sqrt(x)).node
    assert isinstance(sampled, SampledCurve) and sampled.values.shape == (1024,)
    assert sampled.x_range == (-2.0, 2.0) and sampled.values[-1] == pytest.approx(a.c2p(0, 2)[1])
    assert isinstance(a.plot(lambda x: x, samples=11).node, SampledCurve)


def test_ticks_across_zero_run_outward_from_it() -> None:
    a = Axes(x_range=(-0.5, 2, 1), y_range=(-3, -1, 1), x_length=5, y_length=2)
    ticks = anchors(a.x_axis.ticks)[::2, 0]
    assert np.allclose(ticks, a.c2p(1, 0)[0])  # Manim: one tick, at 1
    ys = anchors(a.y_axis.ticks)[::2, 1]
    assert np.allclose(ys, [a.c2p(0, -3)[1], a.c2p(0, -2)[1]])  # wholly negative: from the lower bound


def test_a_function_that_needs_a_number_is_sampled() -> None:
    assert isinstance(Axes().plot(lambda x: x.real).node, SampledCurve)


def test_a_sampled_plot_is_called_inside_its_domain() -> None:
    Axes(x_range=(-1, 4, 1), x_length=4).plot(math.sqrt, x_range=(0, 4))


def test_a_descending_sampled_plot_keeps_its_order() -> None:
    node = Axes(x_range=(-1, 1, 1), y_range=(-1, 1, 1), x_length=2, y_length=2).plot(
        lambda x: float(x), x_range=(1, -1), samples=3).node
    assert list(node.values) == [1.0, 0.0, -1.0]

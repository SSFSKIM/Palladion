"""Coordinate systems beyond Manim's numbers (C3 V7, M1): conversions of expressions are
expressions (AD3), the parts a keyed system makes are keyed and stable (Z4), every class
builds a package, and what waits for V6 says so."""

from __future__ import annotations

import math

import numpy as np
import pytest

import palladion
from palladion import expr as X
from palladion.core import Tracker
from palladion.ir.diagnostics import DiagnosticError
from palladion.ir.schema_fb import ExprOp as Op
from palladion.mobject import RecordedBoxes, Vector, point, using_measure_provider
from palladion.plot import Axes, LinearBase, LogBase, NumberLine, PolarPlane, UnitInterval
from palladion.plot.numbers import decimal_number, num_string
from palladion.text import Text
from palladion.timeline import Scene

S = Scene()
R = S.core.runtime_input("slider", 0.0, min=-5, max=5)
BOXES = RecordedBoxes(default=(-0.3, -0.35, 0.3, 0.35))

_OPS = {Op.Add: lambda a, b: a + b, Op.Sub: lambda a, b: a - b, Op.Mul: lambda a, b: a * b,
        Op.Div: lambda a, b: a / b, Op.Neg: lambda a: -a, Op.Log: math.log, Op.Sin: math.sin, Op.Pow: lambda a, b: a**b}


def ev(e, value: float):
    """`e` with every leaf that varies (an input, a read, time) at `value`."""
    if not isinstance(e, X.Expr):
        return float(e)
    if e.op == Op.Const:
        return e.value
    if e.op in (Op.RuntimeInput, Op.Read, Op.Time):
        return value
    return _OPS[e.op](*(ev(a, value) for a in e.args))


def at(p, value: float) -> np.ndarray:
    return np.array([ev(c, value) for c in p])


def test_a_point_given_in_axis_coordinates_follows_its_tracker() -> None:
    axes = Axes(x_range=(-1, 5, 1), y_range=(-2, 3, 1), x_length=6, y_length=4)
    value = Tracker().read("value")
    p = axes.c2p(value, 0)
    assert isinstance(p, Vector) and any(leaf is value for leaf in X.leaves(p[0]))
    assert p[1] == pytest.approx(axes.c2p(0, 0)[1]) and p[2] == 0.0  # what the tracker does not move stays a number
    for v in (-1.0, 0.5, 4.25):
        np.testing.assert_allclose(at(p, v), axes.c2p(v, 0), rtol=0, atol=1e-12)
    q = axes @ (1.5, value)
    np.testing.assert_allclose(at(q, 2.0), axes.c2p(1.5, 2.0), rtol=0, atol=1e-12)


def test_a_runtime_input_converts_to_a_point_that_cannot_be_read_as_a_number() -> None:
    axes = Axes()
    p = axes.c2p(R, R * 0.5)
    np.testing.assert_allclose(at(p, 3.0), axes.c2p(3.0, 1.5), rtol=0, atol=1e-12)
    with pytest.raises(DiagnosticError) as e:
        float(p[0])
    assert e.value.code == "RUNTIME_INPUT_READ"


def test_the_coordinates_of_a_point_that_varies_with_time_are_never_numbers() -> None:
    axes = Axes(x_range=(-1, 5, 1), y_range=(-2, 3, 1), x_length=6, y_length=4)
    t = X.time()
    xy = axes.p2c(point([t, 1.0, 0.0]))
    with pytest.raises(DiagnosticError) as e:
        float(xy[0])
    assert e.value.code == "TIME_VARYING_READ"
    for v in (-2.0, 0.3):
        np.testing.assert_allclose(at(xy, v), axes.p2c([v, 1.0, 0.0]), rtol=0, atol=1e-12)
    line = axes.x_axis
    np.testing.assert_allclose(ev(line.p2n(point([t, 0.0, 0.0])), 0.7), line.p2n([0.7, 0.0, 0.0]), atol=1e-12)


def test_a_logarithmic_axis_converts_an_expression() -> None:
    line = NumberLine(x_range=[0, 3, 1], scaling=LogBase())
    p = line.n2p(R)
    assert X.Op.Log in {n.op for n in _nodes(p[0])}
    np.testing.assert_allclose(at(p, 50.0), line.n2p(50.0), rtol=0, atol=1e-12)


def _nodes(e) -> list:
    out, stack = [], [e]
    while stack:
        n = stack.pop()
        out.append(n)
        stack.extend(n.args)
    return out


def test_axes_moved_by_an_expression_convert_both_ways() -> None:
    axes = Axes(x_range=(-1, 5, 1), y_range=(-2, 3, 1), x_length=6, y_length=4)
    still = Axes(x_range=(-1, 5, 1), y_range=(-2, 3, 1), x_length=6, y_length=4)
    axes.shift(point([R, 0.0, 0.0]))
    p = axes.c2p(1.0, 2.0)
    np.testing.assert_allclose(at(p, 1.5), still.c2p(1.0, 2.0) + (1.5, 0, 0), rtol=0, atol=1e-12)
    xy = axes.p2c([0.5, 0.0, 0.0])  # a fixed point, in coordinates that move with the axes
    np.testing.assert_allclose(at(xy, 1.5), still.p2c([-1.0, 0.0, 0.0]), rtol=0, atol=1e-12)
    back = axes.p2c(axes.c2p(1.5, -1.0))
    np.testing.assert_allclose(at(back, -2.0), (1.5, -1.0), rtol=0, atol=1e-12)
    still.y_axis.shift(point([0.0, R, 0.0]))  # one axis alone, as Manim composes it
    np.testing.assert_allclose(at(still.c2p(1.0, 2.0), 0.5), axes_c2p_moved_y(), rtol=0, atol=1e-12)


def axes_c2p_moved_y():
    a = Axes(x_range=(-1, 5, 1), y_range=(-2, 3, 1), x_length=6, y_length=4)
    a.y_axis.shift((0.0, 0.5, 0.0))
    return a.c2p(1.0, 2.0)


def _keys(mob) -> list:
    """The keys of the system and of every member it holds, walked by handle (an
    owner's `family_nodes` is its own node only)."""
    return [m.node.key for m in mob.get_family() if m.node is not None]


def _keyed_systems(key):
    def k(name):
        return None if key is None else f"{key}.{name}"

    log = Axes(x_range=(0, 4, 1), y_range=(0, 3, 1), y_axis_config={"scaling": LogBase()}, key=k("log"))
    return [
        NumberLine(x_range=[-3, 3, 1], include_numbers=True, include_tip=True, key=k("line")).add_numbers([0.5, 1.5]),
        NumberLine(x_range=[0, 3, 1], scaling=LogBase(), include_numbers=True, key=k("logline")),
        UnitInterval(include_numbers=True, key=k("unit")),
        Axes(axis_config={"include_numbers": True}, key=k("axes")).add_coordinates(),
        log.add_coordinates(),
        PolarPlane(faded_line_ratio=2, key=k("polar")).add_coordinates(),
    ]


def test_the_parts_a_keyed_system_makes_are_keyed_under_it_and_stable() -> None:
    with using_measure_provider(BOXES):
        first, second = _keyed_systems("c"), _keyed_systems("c")
        unkeyed = _keyed_systems(None)
    for a, b, u in zip(first, second, unkeyed, strict=True):
        ka = _keys(a)
        assert ka == _keys(b)
        assert all(k is not None for k in ka[1:]), (a, ka)
        assert all(k is None for k in _keys(u))
    line = first[0]
    assert [m.key for m in line.numbers] == ["c.line.number6", "c.line.number7"]  # the second add_numbers' keys
    lines = _keys(first[0])
    assert len(set(lines)) == len(lines) and "c.line.tip" in lines and "c.line.tick0" in lines
    axes = first[3]
    under = [n.key for n in axes.node.children]  # scoped by the axes' node
    assert len(set(under)) == len(under) and "x_axis" in under and "x_axis.number0" in under
    polar = first[5]
    assert {"ray0", "ring1", "azimuth3", "y_axis"} <= {n.key for n in polar.node.children}


def test_every_class_builds_a_package(pld_ir_build) -> None:
    with using_measure_provider(BOXES):
        s = Scene(fps=30)
        s.add(*_keyed_systems("k"), *_keyed_systems(None))
        p = pld_ir_build(s)
    assert p.returncode == 0, p.stderr


def test_a_string_label_is_a_tex_once_v6s_tex_is_there() -> None:
    from palladion import vocabulary

    line = NumberLine(x_range=[-2, 2, 1])
    Tex = getattr(vocabulary, "Tex", None)
    if Tex is None:
        with pytest.raises(NotImplementedError, match="Tex, which waits for V6"):
            line.add_labels({1: "one"})
    else:
        with using_measure_provider(BOXES):
            line.add_labels({1: "one"})
        assert isinstance(line.labels[0], Tex) and line.labels[0].tex_string == "one"
    with using_measure_provider(BOXES):
        line.add_labels({1: "one"}, label_constructor=Text)
    assert line.labels[0].node.source == "one"


def test_a_number_is_the_string_manims_formatter_gives() -> None:
    assert num_string(-0.001, 2) == "0.00" and num_string(-0.001, 2, include_sign=True) == "+0.00"
    assert num_string(1234.5) == "1,234.50" and num_string(1234.5, 0, group_with_commas=False) == "1234"
    assert num_string(-3, 1) == "-3.0" and num_string(2, 0, include_sign=True) == "+2"
    assert num_string(1 + 2j, 1) == "1.0+2.0i"
    n = decimal_number(-1.5, num_decimal_places=1, unit=r"\,m", show_ellipsis=True, font_size=24, color="#FC6255")
    assert n.node.source == r"-1.5\dots\,m" and n.font_size == 24 and np.allclose(n.get_fill_color(), decimal_number(1, color="#FC6255").get_fill_color())
    assert decimal_number(7, mob_class=Text).node.source == "7.00"


def test_with_a_tracker_a_number_waits_for_v6() -> None:
    with pytest.raises(DiagnosticError) as e:
        decimal_number(Tracker().read("value"))
    assert e.value.code == "TIME_VARYING_READ"


def test_the_classes_are_exported_under_manims_names() -> None:
    for cls in (NumberLine, UnitInterval, Axes, PolarPlane, LogBase, LinearBase):
        assert getattr(palladion, cls.__name__) is cls

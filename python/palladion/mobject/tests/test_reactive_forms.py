"""The forms a concrete read of a value that varies names (root I1's escape rule, `guards`),
each applied as its message words it, and built.

- a painter's sort (`items.sort(key=depth)`) names each item's `z_index` as the depth;
- a choice between two kinds of shape (`Dot(p) if length < 0.12 else Arrow(a, b)`) names
  both shapes, each `visible` where its branch holds;
- a list indexed by a value that varies (`values[int(np.floor(x))]`) names `indexed`, exact
  at every index Python's read would take, a negative one counting from the end, rows included;
- a read of a tracker's value as a number names `tracker.base`, the number Manim's
  `get_value()` gives before anything plays, and says it does not follow; where a tracker
  starts from a value that varies its base is no number, and it is not named;
- a lone Dot's or Circle's size given by an expression about its centre (`dot.set(width=w)`)
  names its radius given where it is made (`Dot(point, radius=w / 2)`), as
  MANIM_FORM_UNSUPPORTED; a group's, or one about another point, names the expression path.
"""

from __future__ import annotations

import math

import numpy as np
import pytest

from palladion import Arrow, Dot, Sequential, ValueTracker, VGroup, floor, indexed
from palladion import expr as X
from palladion.ir.diagnostics import DiagnosticError
from palladion.theme.constants import LEFT, ORIGIN, RIGHT
from palladion.timeline import Scene


def _refused(op) -> str:
    with pytest.raises(DiagnosticError) as info:
        op()
    assert info.value.code == "TIME_VARYING_READ", str(info.value)
    return str(info.value)


def test_a_painters_sort_names_the_z_index_and_that_form_builds() -> None:
    yaw = ValueTracker(0.0)
    items = [Dot(), Dot(RIGHT), Dot(2 * RIGHT)]

    order = {id(item): k for k, item in enumerate(items)}  # a list being sorted reads as empty

    def depth(item):
        return X.sin(yaw.get_value() + order[id(item)])

    text = _refused(lambda: items.sort(key=depth))
    assert "item.set_z_index(band + depth(item))" in text, text
    band = -10.0
    for item in items:  # the remedy, as worded
        item.set_z_index(band + depth(item))
    assert all(isinstance(item.node.base("z_index"), X.Expr) for item in items)
    s = Scene(fps=30)
    s.add(*items)
    s.timeline = Sequential(yaw.animate.set_value(3.0))
    s.to_wire()
    leaf = next(v for v in X.leaves(yaw.get_value()) if v.op == X.Op.Read)
    for y in (0.0, 1.2, 2.5, 3.0):  # at each yaw, the paint order is the sort's by depth there
        z = {id(item): _at(item.node.base("z_index"), leaf, y) for item in items}
        by_sort = [id(item) for item in sorted(items, key=lambda item: np.sin(y + order[id(item)]))]
        assert [id(item) for item in sorted(items, key=lambda item: z[id(item)])] == by_sort, y


def test_a_choice_between_shapes_names_visible_and_that_form_builds() -> None:
    t = ValueTracker(1.0)
    length = t.get_value()
    text = _refused(lambda: Dot() if length < 0.12 else Arrow(ORIGIN, [length, 0.0, 0.0]))
    assert "`dot.visible = length < 0.12`" in text and "`arrow.visible = length >= 0.12`" in text, text
    dot = Dot()
    arrow = Arrow(ORIGIN, [length, 0.0, 0.0])
    dot.visible = length < 0.12  # the remedy, as worded
    arrow.visible = length >= 0.12
    s = Scene(fps=30)
    s.add(dot, arrow)
    s.timeline = Sequential(t.animate.set_value(0.0))
    s.to_wire()
    read = next(leaf for leaf in X.leaves(length) if leaf.op == X.Op.Read)
    for v, dot_shown in ((0.05, 1.0), (0.11, 1.0), (0.12, 0.0), (1.0, 0.0)):  # the script's choice at each length
        shown = [_at(m.node.base("visible"), read, v) for m in (dot, arrow)]  # visible, stored as 1 or 0
        assert shown == [dot_shown, 1.0 - dot_shown], v
    # Where the arrow is hidden its points stay numbers, down to a length of 0.
    for m in arrow.get_family():
        if m.node is None or not len(m.points):
            continue
        for v in X.replace_leaves(list(np.asarray(m.points, dtype=object).reshape(-1)),
                                  lambda leaf: 0.0 if leaf is read else None):
            assert math.isfinite(float(v)), m


def _at(e, read, x: float) -> float:
    """`e` with the tracker's read `read` at `x`."""
    v, = X.replace_leaves([e], lambda leaf: x if leaf is read else None)
    return float(v)


def test_a_list_indexed_by_a_value_that_varies_names_indexed_exact_at_pythons_index() -> None:
    values = np.zeros(23)
    values[15] = 1.0  # one entry apart, at an index whose plain table position rounds below it
    values[0], values[-1] = -1.0, 2.0  # the first and the last apart
    t = ValueTracker(0.0)
    x = t.get_value()
    for op in (lambda: values[int(np.floor(x))], lambda: int(np.floor(x))):
        text = _refused(op)
        for form in ("`indexed(values, floor(x))` (from `palladion`)", "`indexed(rows, floor(x), c)`",
                     "`-len(values) <= floor(x) < len(values)`"):
            assert form in text, (form, text)
    read = indexed(values, floor(x))  # the remedy, as worded
    leaf = next(v for v in X.leaves(x) if v.op == X.Op.Read)
    for k in range(-len(values), len(values)):  # every valid index, exactly, from a fraction above it
        for xv in (float(k), k + 0.5):
            assert _at(read, leaf, xv) == values[int(np.floor(xv))], xv
    assert _at(read, leaf, -0.25) == 2.0 and _at(read, leaf, 0.25) == -1.0
    assert _at(floor(read), leaf, 15.5) == 1.0  # a decision on the read sees the entry itself
    assert _at(X.where(X.eq(read, 1.0), 1.0, 0.0), leaf, 15.0) == 1.0
    rows = np.array([[0.0, 10.0], [1.0, 20.0], [5.0, 40.0]])  # a list of rows, read at a fraction
    for xv in (1.5, 0.75, -0.5, -2.25):
        for c in range(2):
            assert _at(indexed(rows, floor(x), c), leaf, xv) == rows[int(np.floor(xv))][c], (xv, c)
    assert indexed([3.5], floor(x)) == 3.5 and indexed(values, 15) == 1.0  # a list of one; a number index
    shown = Dot([read, indexed(rows, floor(x), 1) / 40.0, 0.0])
    shown.visible = X.eq(read, 1.0)  # a choice by equality
    s = Scene(fps=30)
    s.add(shown)
    s.timeline = Sequential(t.animate.set_value(-23.0))
    s.to_wire()


def test_a_list_holding_complex_numbers_is_refused_by_name_and_read_by_its_coordinates_apart() -> None:
    points = np.exp(1j * np.linspace(0.0, np.pi, 5))  # points of the plane
    rows = np.exp(1j * np.array([[0.0, 0.5], [1.0, 1.5], [2.0, 2.5]]))  # rows of them, read at component 1

    def index():
        t = ValueTracker(0.0)
        x = t.get_value()
        return t, floor(x), next(v for v in X.leaves(x) if v.op == X.Op.Read)

    refused = [(points, 0), ([complex(v) for v in points], 0), (np.array([1.0, 2 + 3j, -1.5], dtype=object), 0),
               (rows, 1), ([[complex(v) for v in r] for r in rows], 1)]
    for values, c in refused:
        t, i, leaf = index()
        with pytest.raises(DiagnosticError) as info:
            indexed(values, i, c)
        e = info.value
        assert e.code == "INDEXED_COMPLEX" and e.file == __file__, str(e)
        for form in (f"`indexed(np.asarray(values, dtype=complex).real, i, {c})`",
                     f"`indexed(np.asarray(values, dtype=complex).imag, i, {c})`"):
            assert form in str(e), (form, str(e))
        assert "indexed(np.asarray(values, dtype=complex).real, i, c)" in str(e)  # the Fix: line's form
        point = [indexed(np.asarray(values, dtype=complex).real, i, c),  # the remedy, as worded
                 indexed(np.asarray(values, dtype=complex).imag, i, c), 0.0]
        entries = np.asarray(values, dtype=complex).reshape(len(values), -1)[:, c]
        for k, v in enumerate(entries):
            assert (_at(point[0], leaf, k + 0.5), _at(point[1], leaf, k + 0.5)) == (v.real, v.imag), (c, k)
        s = Scene(fps=30)
        s.add(Dot(point))
        s.timeline = Sequential(t.animate.set_value(float(len(entries) - 1)))
        s.to_wire()
    real = np.array([1.0, 2.0, -1.5], dtype=object)  # an object array of real numbers reads as before
    t, i, leaf = index()
    assert _at(indexed(real, i), leaf, 1.5) == 2.0
    s = Scene(fps=30)
    s.add(Dot([indexed(real, i), 0.0, 0.0]))
    s.timeline = Sequential(t.animate.set_value(2.0))
    s.to_wire()


def test_a_float_of_a_value_that_varies_names_keeping_it_an_expression_and_that_builds() -> None:
    t = ValueTracker(0.0)
    x = 0.5 + t.get_value()
    for op in (lambda: float(x), lambda: complex(x)):
        assert "keep it an expression (attach it to a property" in _refused(op)
    s = Scene(fps=30)
    s.add(Dot([x, 0.0, 0.0]))  # the remedy, as worded: the expression attached to a property
    s.timeline = Sequential(t.animate.set_value(1.0))
    s.to_wire()


def test_a_trackers_value_read_as_a_number_names_its_base() -> None:
    t = ValueTracker(2.5)
    for op in (lambda: float(t.get_value()), lambda: float(3 * t.get_value() + 1), lambda: bool(t.get_value() > 1)):
        text = _refused(op)
        assert "`tracker.base`" in text and "does not follow later changes" in text, text
    assert "maximum(a, b)" in _refused(lambda: bool(t.get_value() > 1))  # the branch's forms follow
    assert float(t.base) == 2.5  # the remedy, as worded: a number
    assert float(3 * t.base + 1) == 8.5  # Manim's `float(3 * t.get_value() + 1)` before anything plays
    for op in (lambda: float(X.time()), lambda: float(t.get_value() + X.time())):  # time is not a tracker's
        assert "tracker.base" not in _refused(op)


def test_a_tracker_that_starts_from_a_value_that_varies_names_no_base() -> None:
    other = ValueTracker(2.0)
    following = ValueTracker(other.get_value() + 1)  # a tracker following another tracker
    timed = ValueTracker(X.time())  # and one following time
    later = ValueTracker(0.0)
    later.set_value(other.get_value())  # set from another before the scene
    for t in (following, timed, later):
        for op in (lambda: float(t.get_value()), lambda: bool(2 * t.get_value() > 1)):
            assert "tracker.base" not in _refused(op)
        with pytest.raises(DiagnosticError):
            float(t.base)  # why: its base is no number
    assert "`tracker.base`" in _refused(lambda: float(other.get_value() + 1))


def test_a_read_of_a_trackers_other_property_names_no_base() -> None:
    t = ValueTracker(1.0)
    for k in range(3):  # its translation, not its value: component 2 is past the value's two
        assert "tracker.base" not in _refused(lambda: float(t.node.read("translation", k)))


@pytest.mark.parametrize("cls, form", [("Dot", "`Dot(point, radius=w / 2)`"), ("Circle", "`Circle(radius=w / 2)`")])
def test_a_circles_size_by_an_expression_names_its_radius_and_that_form_builds(cls, form) -> None:
    import palladion

    t = ValueTracker(0.0)
    w = 0.1 + t.get_value()
    shape = getattr(palladion, cls)
    with pytest.raises(DiagnosticError) as info:
        shape().set(width=w)
    e = info.value
    assert e.code == "MANIM_FORM_UNSUPPORTED" and isinstance(e, TypeError) and form in str(e), str(e)
    assert e.file == __file__, e.file
    made = palladion.Dot(RIGHT, radius=w / 2) if cls == "Dot" else palladion.Circle(radius=w / 2)  # as worded
    read = next(leaf for leaf in X.leaves(w) if leaf.op == X.Op.Read)
    width, = X.replace_leaves([made.width], lambda leaf: 0.3 if leaf is read else None)
    assert float(width) == pytest.approx(0.4)  # the width `set(width=w)` asked for
    s = Scene(fps=30)
    s.add(made)
    s.timeline = Sequential(t.animate.set_value(1.0))
    s.to_wire()


def test_a_circles_scale_by_an_expression_names_its_radius_times_k_and_that_form_builds() -> None:
    import palladion

    t = ValueTracker(0.0)
    k = 1.0 + t.get_value()
    r = 0.5
    with pytest.raises(DiagnosticError) as info:
        palladion.Circle(radius=r).scale(k)
    assert "`radius=k * r` for `scale(k)` of radius `r`" in str(info.value), str(info.value)
    made = palladion.Circle(radius=k * r)  # the remedy, as worded
    read = next(leaf for leaf in X.leaves(k) if leaf.op == X.Op.Read)
    for v in (0.0, 0.5, 2.0):  # the width Manim's `Circle(radius=r).scale(1 + v)` gives
        width, = X.replace_leaves([made.width], lambda leaf: v if leaf is read else None)
        assert float(width) == pytest.approx(palladion.Circle(radius=r).scale(1.0 + v).width), v
    s = Scene(fps=30)
    s.add(made)
    s.timeline = Sequential(t.animate.set_value(1.0))
    s.to_wire()


def test_a_scale_that_scales_the_stroke_names_no_radius_and_the_expression_path_builds() -> None:
    import palladion

    t = ValueTracker(0.0)
    k = 1.0 + t.get_value()
    for scale_stroke in (True, False):
        with pytest.raises(DiagnosticError) as info:
            palladion.Circle(stroke_width=8).scale(k, scale_stroke=scale_stroke)
        text = str(info.value)
        assert info.value.code == "MANIM_FORM_UNSUPPORTED" and "expression_points=True)`" in text, text
        assert ("`radius=k * r`" in text) is not scale_stroke, text  # a radius keeps the stroke as it is
    m = palladion.Circle(stroke_width=8, expression_points=True).scale(k, scale_stroke=True)  # the form named
    read = next(leaf for leaf in X.leaves(k) if leaf.op == X.Op.Read)
    stroke = np.asarray(m.get_stroke_width(), dtype=object).reshape(-1)[0]
    for v in (0.0, 1.0):  # k = 1 and 2: the stroke Manim's numeric scale gives, 8 and 16
        manim = palladion.Circle(stroke_width=8).scale(1.0 + v, scale_stroke=True).get_stroke_width()
        assert _at(stroke, read, v) == pytest.approx(float(np.asarray(manim).reshape(-1)[0])), v
        assert _at(stroke, read, v) == pytest.approx(8.0 * (1.0 + v)), v
    s = Scene(fps=30)
    s.add(m)
    s.timeline = Sequential(t.animate.set_value(1.0))
    s.to_wire()


@pytest.mark.parametrize("case", ["a group of dots", "a dot about another point", "a circle about an edge"])
def test_a_scale_that_moves_a_centre_names_the_expression_path_and_that_form_builds(case) -> None:
    import palladion

    t = ValueTracker(0.0)
    k = 1.0 + t.get_value()

    def made(**kw):
        if case == "a group of dots":
            return VGroup(Dot(LEFT, **kw), Dot(RIGHT, **kw)).scale(k)
        if case == "a dot about another point":
            return Dot(RIGHT, **kw).scale(k, about_point=ORIGIN)
        return palladion.Circle(**kw).scale(k, about_edge=LEFT)

    with pytest.raises(DiagnosticError) as info:
        made()
    text = str(info.value)
    assert info.value.code == "MANIM_FORM_UNSUPPORTED" and "radius" not in text, text
    assert "expression_points=True)`" in text, text
    m = made(expression_points=True)  # the remedy, as worded
    s = Scene(fps=30)
    s.add(m)
    s.timeline = Sequential(t.animate.set_value(1.0))
    s.to_wire()

"""The forms a concrete read of a value that varies names (root I1's escape rule, `guards`),
each applied as its message words it, and built.

- a painter's sort (`items.sort(key=depth)`) names each item's `z_index` as the depth;
- a choice between two kinds of shape (`Dot(p) if length < 0.12 else Arrow(a, b)`) names
  both shapes, each `visible` where its branch holds;
- a table indexed by a value that varies (`values[int(np.floor(x))]`) names a sampled table;
- a read of a tracker's value as a number names `tracker.base`, the number Manim's
  `get_value()` gives before anything plays, and says it does not follow;
- a Dot's or a Circle's size given by an expression (`dot.set(width=w)`) names its radius
  given where it is made (`Dot(point, radius=w / 2)`), as MANIM_FORM_UNSUPPORTED.
"""

from __future__ import annotations

import math

import numpy as np
import pytest

from palladion import Arrow, Dot, Sequential, ValueTracker, floor
from palladion import expr as X
from palladion.expr import SampledTable, sampled
from palladion.ir.diagnostics import DiagnosticError
from palladion.theme.constants import ORIGIN, RIGHT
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
    assert all(isinstance(item.node.base("z_index")[0], X.Expr) for item in items)
    s = Scene(fps=30)
    s.add(*items)
    s.timeline = Sequential(yaw.animate.set_value(3.0))
    s.to_wire()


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
    # Where the arrow is hidden its points stay numbers, down to a length of 0.
    read = next(leaf for leaf in X.leaves(length) if leaf.op == X.Op.Read)
    for m in arrow.get_family():
        if m.node is None or not len(m.points):
            continue
        for v in X.replace_leaves(list(np.asarray(m.points, dtype=object).reshape(-1)),
                                  lambda leaf: 0.0 if leaf is read else None):
            assert math.isfinite(float(v)), m


def test_a_table_indexed_by_a_value_that_varies_names_a_sampled_table() -> None:
    values = np.array([0.0, 2.0, 3.0, 7.0, 11.0])
    x = 0.5 + ValueTracker(0.0).get_value()
    for op in (lambda: values[int(np.floor(x))], lambda: int(np.floor(x))):
        text = _refused(op)
        assert "sampled(SampledTable(0, len(values) - 1, values), floor(x))" in text, text
    read = sampled(SampledTable(0, len(values) - 1, values), floor(x))  # the remedy, as worded
    dot = Dot([read, 0.0, 0.0])
    s = Scene(fps=30)
    s.add(dot)
    s.to_wire()
    for k, v in enumerate(values):  # the table's sample at an index, as values[k]
        assert float(sampled(SampledTable(0, len(values) - 1, values), floor(X.const(k + 0.5)))) == pytest.approx(v)


def test_a_trackers_value_read_as_a_number_names_its_base() -> None:
    t = ValueTracker(2.5)
    for op in (lambda: float(t.get_value()), lambda: float(3 * t.get_value() + 1), lambda: bool(t.get_value() > 1)):
        text = _refused(op)
        assert "`tracker.base`" in text and "does not follow later changes" in text, text
    assert "maximum(a, b)" in _refused(lambda: bool(t.get_value() > 1))  # the branch's forms follow
    assert float(t.base) == 2.5  # the remedy, as worded: a number
    for op in (lambda: float(X.time()), lambda: float(t.get_value() + X.time())):  # time is not a tracker's
        assert "tracker.base" not in _refused(op)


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

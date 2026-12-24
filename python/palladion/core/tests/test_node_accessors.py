"""What the SDK reads and writes of a node's authored properties and clips through the core's
public names (`stored`, `stated_properties`, `replace_stated_properties`, `clips`), each held to the
use it replaces: an equation's undo snapshot and a membership's, the paint an equation passes
to its glyphs, `frame.authored`'s identity test, and a compile's count of the clips of one
property."""

from __future__ import annotations

import numpy as np
import pytest

from palladion import expr as X
from palladion.core import Equation, Glyph, Scene, Tracker
from palladion.core.properties import UNSET
from palladion.ir import schema_fb as fb


def test_a_snapshot_taken_and_put_back_restores_exactly_what_was_authored() -> None:
    eq = Equation("x^2")
    eq.fill_color = (1.0, 0.0, 0.0)
    eq.fill_opacity = 0.5
    snap = eq.stated_properties()
    assert set(snap) == {"fill_color", "fill_opacity"}
    color = snap["fill_color"]

    eq.fill_color = (0.0, 1.0, 0.0)  # a conversion's writes, then its failure
    eq.stroke_width = 3.0
    eq.replace_stated_properties(snap)
    assert eq.stated_properties() == snap
    assert eq.stored("fill_color") is color, "an object put back keeps its identity"
    assert eq.stored("stroke_width") is None, "what was not stated is unset again"
    assert eq.stated_properties() is not eq.stated_properties(), "each read is a new dict"


def test_paint_is_passed_from_an_equation_to_its_glyph_by_name() -> None:
    eq = Equation("x^2")
    eq.fill_color = (1.0, 0.0, 0.0)
    eq.z_index = 2.0
    eq.translation = (1.0, 0.0, 0.0)  # not paint: stays the equation's
    glyph = Glyph((0, 1))
    glyph.stroke_width = 1.5
    paint = ("fill_color", "fill_opacity", "stroke_color", "stroke_opacity", "stroke_width", "z_index")
    theirs = eq.stated_properties()
    glyph.replace_stated_properties({**glyph.stated_properties(), **{k: theirs[k] for k in paint if k in theirs}})
    assert glyph.stated_properties() == {"stroke_width": (1.5,), "fill_color": (1.0, 0.0, 0.0), "z_index": (2.0,)}
    assert glyph.stored("fill_color") is eq.stored("fill_color")


def test_stored_tells_a_later_write_of_equal_numbers_apart_by_identity() -> None:
    eq = Equation("x")
    assert eq.stored("fill_opacity") is None and eq.base("fill_opacity") == UNSET[fb.PropertyId.FillOpacity][0]
    eq.fill_opacity = 0.25
    first = eq.stored("fill_opacity")
    assert eq.stored("fill_opacity") is first
    eq.fill_opacity = 0.25
    assert eq.stored("fill_opacity") == first and eq.stored("fill_opacity") is not first
    assert eq.base("fill_opacity") == 0.25  # base reads the same value, as a number


def test_clips_are_read_in_order_and_by_property() -> None:
    s = Scene()
    eq = Equation("x")
    a = eq.tween("fill_opacity", to=0.0, during=s.beat(1))
    b = eq.tween("translation", to=(1.0, 0.0, 0.0), during=s.beat(1))
    c = eq.tween("fill_opacity", to=1.0, during=s.beat(1))
    assert eq.clips() == (a, b, c)
    assert eq.clips("fill_opacity") == (a, c)
    assert eq.clips("stroke_width") == ()
    assert isinstance(eq.clips(), tuple), "read-only: a tuple, never the node's own list"
    assert eq.copy().clips() == ()


def test_a_name_that_is_not_a_property_changes_nothing() -> None:
    eq = Equation("x")
    eq.fill_opacity = 0.5
    before = eq.stated_properties()
    with pytest.raises(AttributeError, match="no animatable property 'source'"):
        eq.replace_stated_properties({"fill_opacity": (1.0,), "source": "y"})
    assert eq.stated_properties() == before
    for read in (lambda: eq.stored("nope"), lambda: eq.clips("nope")):
        with pytest.raises(AttributeError):
            read()


def test_a_tweens_ends_are_stored_as_every_value_is() -> None:
    from palladion.core.nodes import FROM_CURRENT, Path, coerce

    n, t = Path([0, 1], [[0, 0], [1, 1]]), Tracker()
    x = t.read("value", 0)
    given = [1., -0., 2, True, np.float64(2.), (1.,), [1.], (1., 2., 3.), (1., 2, 3.), [1., 2., 3.], np.ones(3), (x, 1., 2.), x, (1., 2.),
             FROM_CURRENT, "1", None, len, (x * 0 + 1, 1., X.const(2.))]

    def said(f) -> tuple:
        try:
            return tuple((type(v), v if isinstance(v, X.Expr) else repr(v)) for v in f()) if (got := f()) is not FROM_CURRENT else (got,)
        except Exception as e:  # noqa: BLE001 - compared
            return type(e), str(e)

    for prop in ("opacity", "translation", "scale", "rotation"):
        p = n._prop(prop)
        for v in given:
            assert said(lambda: n._as_stored(p, v)) == said(lambda: coerce(v, p.components, f"Path.{prop}")), (prop, v)  # noqa: B023

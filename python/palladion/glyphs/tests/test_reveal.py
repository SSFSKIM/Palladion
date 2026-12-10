"""A glyph's reveal (C3 V6 on AD8): `Create`, `Write` and their kin of an equation, a
text, a part or selection of either, a glyph or a group of them draw each glyph by the
visible range of its own node (the engine's trim on a Glyph node), under the animation's
lag, in the typeset's glyph order.

The layer: the compiled wire's clips, evaluated per glyph and per frame with
`timeline/tests/wiremodel.py` (the engine's clip rules, modelled). Frames rendered
through the engine stay unproven here: `pld-ir` cannot evaluate a glyph-drawn equation
until K9.b."""

from __future__ import annotations

import palladion
from palladion.mobject.typeset import using_measure_provider
from palladion.tex.tests.conftest import FakeStructures
from palladion.timeline.animation import Change


def _glyphs(eq) -> list:
    eq._resolve_for_view()
    return eq.family_members_with_points()


def test_a_glyph_answers_a_reveal_with_its_own_nodes_visible_range() -> None:
    with using_measure_provider(FakeStructures()):
        g = _glyphs(palladion.MathTex("x^2"))[1]
    start, end = (lambda p: 0.25 * p), (lambda p: 0.5 + 0.5 * p)
    changes = g._reveal(start, end)
    assert all(isinstance(c, Change) and c.node is g.node for c in changes)
    assert {c.prop: c.value(0.5, (1.0,)) for c in changes} == {"trim_start": (0.125,), "trim_end": (0.75,)}


def test_an_end_given_as_none_is_never_written() -> None:
    """A forward reveal moves the end only: the start the author set stays where it is."""
    with using_measure_provider(FakeStructures()):
        g = _glyphs(palladion.MathTex("x^2"))[0]
    assert [c.prop for c in g._reveal(None, lambda p: p)] == ["trim_end"]
    assert [c.prop for c in g._reveal(lambda p: p, None)] == ["trim_start"]

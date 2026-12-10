"""A glyph's reveal (C3 V6 on AD8): `Create`, `Write` and their kin of an equation, a
text, a part or selection of either, a glyph or a group of them draw each glyph by the
visible range of its own node (the engine's trim on a Glyph node), under the animation's
lag, in the typeset's glyph order.

The layer: the compiled wire's clips, evaluated per glyph and per frame with
`timeline/tests/wiremodel.py` (the engine's clip rules, modelled), against the pinned
Manim's decisions: V5's golden `v5_typeset_reveals` (its test,
`animation/tests/test_typeset_reveals.py`) and this one, `v6_glyph_reveal`, of the cases
V5's leaves out, compared by V5's comparison. Frames rendered through the engine stay
unproven here: `pld-ir` cannot evaluate a glyph-drawn equation until K9.b.

The trim properties of the Python `Glyph` node are V1's; until they land, the tests that
compile a reveal skip."""

from __future__ import annotations

from dataclasses import replace

import pytest

import palladion
from palladion.animation.tests import golden
from palladion.animation.tests import test_typeset_reveals as v5
from palladion.core import Glyph
from palladion.core.properties import UNSET
from palladion.glyphs.structure import Structure
from palladion.ir import schema_fb as fb
from palladion.mobject.typeset import using_measure_provider
from palladion.tex.tests.conftest import FakeStructures, fake_structure
from palladion.text.tests.conftest import Letters
from palladion.timeline import Scene, Sequential, Wait
from palladion.timeline.animation import Change
from palladion.timeline.tests.test_animate import Played

P = fb.PropertyId
CASES = golden.load("v6_glyph_reveal")
COMPILES = pytest.mark.skipif(not hasattr(Glyph, "trim_start"),
                              reason="the Python Glyph node has no trim properties until V1's land")


class InklessSpaces(FakeStructures):
    """The fake equation structures, with a space (`\\ `) set as an item that draws
    nothing (no ink), as a typesetter may give it: a glyph that is no drawn member."""

    def _get(self, request):
        if request.source not in self.structures:
            st, src = fake_structure(request.source), request.source.encode()
            items = tuple(replace(it, ink=None) if src[it.source[0]:it.source[1]] == b"\\ " else it
                          for it in st.items)
            self.structures[request.source] = Structure(items, st.syntax)
        return super()._get(request)


def _provider(case):
    return Letters() if case["steps"][0][2] == "Text" else InklessSpaces()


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


@COMPILES
@pytest.mark.parametrize("case", CASES, ids=[c["name"] for c in CASES])
def test_the_glyphs_trim_and_paint_equal_manims(case, monkeypatch) -> None:
    """Per glyph and per frame: the trim range, the stroke and the fill, and Write's run
    time and lag from the count of glyphs with ink, as Manim decides them."""
    monkeypatch.setattr(v5, "_provider", _provider)
    v5._compare(case)


def _played(subject, anim, provider_glyphs):
    anim.key = "play"
    s = Scene(fps=30)
    s.add(subject)  # on screen, so its glyph nodes are in the scene's tree (as V5's comparison has it)
    s.timeline = Sequential(anim, Wait(1 / 30, key="after"))
    pl = Played(s, "play", "after")
    index = {id(g): next(i for i, n in enumerate(pl.order) if n is g.node) for g in provider_glyphs}

    def prop(g, pid, frame):
        return pl.model.value(index[id(g)], pid, frame, pl.spans, unset=UNSET[pid])

    return pl, prop


@COMPILES
@pytest.mark.parametrize("make", ["Write", "Create", "DrawBorderThenFill"])
@pytest.mark.parametrize("typeset", ["MathTex", "Text"])
def test_a_finished_reveal_leaves_every_glyph_whole_and_painted_as_before(make, typeset) -> None:
    """From the play's end on, each glyph's range is exactly [0, 1] (the engine draws it
    from its resource again) and its paint is its own, as Manim's `finish()` leaves it."""
    with using_measure_provider(FakeStructures() if typeset == "MathTex" else Letters()):
        subject = getattr(palladion, typeset)("x+y" if typeset == "MathTex" else "abc", color=palladion.RED)
        glyphs = _glyphs(subject)
        before = {id(g): {pid: g.node.base(name) for pid, name in (
            (P.FillOpacity, "fill_opacity"), (P.StrokeWidth, "stroke_width"), (P.StrokeColor, "stroke_color"))}
            for g in glyphs}
        anim = getattr(palladion, make)(subject)
        pl, prop = _played(subject, anim, glyphs)
        end = pl.spans[pl.model.labels.index("play")][1]
        for g in glyphs:
            for frame in (end, end + 1):
                assert prop(g, P.TrimStart, frame) == (0.0,) and prop(g, P.TrimEnd, frame) == (1.0,), (g, frame)
                for pid, value in before[id(g)].items():
                    want = tuple(float(v) for v in value) if isinstance(value, tuple) else (float(value),)
                    # within rounding: a lagged member's progress at the end is 1 less an ulp
                    # or two (`1.4 - 0.4`), in Manim's arithmetic as in ours
                    assert prop(g, pid, frame) == pytest.approx(want, rel=0, abs=1e-12), (g, pid, frame)


@COMPILES
def test_a_glyph_with_no_ink_is_neither_counted_nor_revealed() -> None:
    """Manim's space has no points: Write counts and reveals the glyphs with ink only."""
    with using_measure_provider(InklessSpaces()):
        eq = palladion.MathTex(r"a\ b")
        eq._resolve_for_view()
        every = [g for part in eq for g in part]
        blank = [g for g in every if g.item.ink is None]
        assert len(every) == 3 and len(blank) == 1
        w = palladion.Write(eq)
        assert (w.run_time, w.lag_ratio) == (1, 0.2)
        pl, prop = _played(eq, w, every)
        node = next(i for i, n in enumerate(pl.order) if n is blank[0].node)
        assert not any(pl.model.clips(node, pid) for pid in (P.TrimStart, P.TrimEnd, P.FillOpacity, P.StrokeWidth))

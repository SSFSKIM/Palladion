# SPDX-License-Identifier: Apache-2.0
"""An equation the timeline has taken (C3 AD2, BASE_EDIT_AFTER_TIMELINE): declaring its
glyphs is structural and never an author's edit, so reads answer; what is declared or
selected under it afterwards is taken with it, so a base edit through a part, a glyph or
a selection is refused naming that handle."""
from __future__ import annotations

import numpy as np
import pytest

from palladion.geometry import Square
from palladion.ir.diagnostics import DiagnosticError
from palladion.tex import MathTex, TexGlyph
from palladion.tex.parts import TexSelection
from palladion.theme import RED, RIGHT, UP
from palladion.timeline import Scene, Sequential
from palladion.timeline.animation import Animation


def taken(eq, *handles) -> Scene:
    s = Scene(fps=30)
    s.add(eq)
    s.timeline = Sequential(*(Animation(h) for h in (handles or (eq,))))
    return s


EDITED = {
    "part": lambda eq: eq[0],
    "glyph of a part": lambda eq: eq[0][0],
    "selection by tex": lambda eq: eq.select_tex("a"),
    "part by tex": lambda eq: eq.get_part_by_tex("a"),
    "declared glyph": lambda eq: eq.declare_glyphs()[0],
}


@pytest.mark.parametrize("declared", [False, True], ids=["taken lazy", "taken declared"])
def test_reads_of_a_taken_equation_answer(fake, declared) -> None:
    eq = MathTex("a", "+b")
    if declared:
        eq.declare_glyphs()
    taken(eq)
    assert np.allclose(eq[0].get_center(), MathTex("a", "+b")[0].get_center())
    sq = Square(0.2).next_to(eq[0], RIGHT)
    assert sq.get_left()[0] > eq[0].get_right()[0]
    assert len(eq[0]) == 1 and [type(g) for g in eq[1]] == [TexGlyph, TexGlyph]
    assert len(eq.select_tex("b")) == 1 and len(eq.submobjects) == 2 and len(eq.declare_glyphs()) == 3


@pytest.mark.parametrize("declared", [False, True], ids=["taken lazy", "taken declared"])
@pytest.mark.parametrize("which", list(EDITED))
def test_a_base_edit_under_a_taken_equation_is_refused_naming_the_handle(fake, declared, which) -> None:
    eq = MathTex("a", "+b")
    if declared:
        eq.declare_glyphs()
    taken(eq)
    handle = EDITED[which](eq)  # reaching it is a read: never refused
    for edit in (lambda h: h.set_color(RED), lambda h: h.shift(UP)):
        with pytest.raises(DiagnosticError, match="BASE_EDIT_AFTER_TIMELINE") as e:
            edit(handle)
        named = "TexGlyph" if isinstance(handle, TexGlyph) else "TexSelection"
        assert f"edits the base of <{named}" in str(e.value) or f"edits the base of {named}" in str(e.value)


def test_a_part_taken_while_lazy_passes_its_mark_to_its_glyphs(fake) -> None:
    eq = MathTex("a", "+b")
    part = eq[1]
    assert isinstance(part, TexSelection) and not part.resolved
    taken(eq, part)
    with pytest.raises(DiagnosticError, match="BASE_EDIT_AFTER_TIMELINE"):
        part[0].set_color(RED)
    with pytest.raises(DiagnosticError, match="BASE_EDIT_AFTER_TIMELINE"):
        part.shift(UP)
    eq[0].shift(UP)  # the other part was not taken: its base is still the author's


ANIMATED = {
    "equation": lambda eq: eq,
    "part": lambda eq: eq[0],
    "glyph of a part": lambda eq: eq[1][0],
    "selection by tex": lambda eq: eq.select_tex("b"),
}


@pytest.mark.parametrize("resolved", [False, True], ids=["first named in the chain", "read before"])
@pytest.mark.parametrize("which", list(ANIMATED))
def test_animating_under_a_taken_equation_passes(fake, request, resolved, which) -> None:
    if not resolved and which in ("part", "selection by tex"):
        # A view copies a lazy selection, whose members then resolve to the real glyphs:
        # it waits for the kernel's views to resolve a selection before they copy it.
        request.applymarker(pytest.mark.xfail(strict=True, raises=DiagnosticError,
                                              reason="a view of a lazy selection edits the real glyphs"))
    eq = MathTex("a", "+b")
    s = taken(eq)
    handle = ANIMATED[which](eq)
    if resolved:
        handle.get_center()
    s.timeline = Sequential(Animation(eq), handle.animate.shift(UP))


def test_a_copy_made_after_the_take_is_not_taken(fake) -> None:
    eq = MathTex("a", "+b")
    taken(eq)
    c = eq.copy()
    c.shift(UP)
    c[0].set_color(RED)
    c[1][0].shift(UP)
    c.select_tex("b").set_color(RED)
    assert np.allclose(c[0].get_center() - eq[0].get_center(), UP)


def test_what_the_kernel_asks_of_an_equation_for_a_view_and_for_paint(fake) -> None:
    """The kernel's two hooks: the nodes that draw the equation's paint are its own node
    while it is lazy and its glyph nodes once declared; a view that needs members
    declares the real equation, and a selection resolves."""
    eq = MathTex("a", "+b")
    assert eq._paint_nodes() == [eq.node] and eq._taken_with() == list(eq._parts)
    sel = eq.select_tex("b")
    assert not sel.resolved and not eq.glyphs_declared
    sel._resolve_for_view()
    assert sel.resolved and eq.glyphs_declared
    glyphs = eq.declare_glyphs()
    assert eq._paint_nodes() == [g.node for g in eq._glyphs] and len(eq._paint_nodes()) == 3
    assert {id(h) for h in eq._taken_with()} == {id(p) for p in eq._parts} | {id(g) for g in glyphs}
    lazy = MathTex("x")
    lazy._resolve_for_view()
    assert lazy.glyphs_declared

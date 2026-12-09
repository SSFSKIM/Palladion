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
from palladion.tex import MathTex, SingleStringMathTex, TexGlyph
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
def test_a_paint_animation_under_a_taken_equation_compiles(fake, resolved, which) -> None:
    eq = MathTex("a", "+b")
    s = taken(eq)
    handle = ANIMATED[which](eq)
    if resolved:
        handle.get_center()
    s.timeline = Sequential(Animation(eq), handle.animate.set_color(RED).set_opacity(0.5))
    s.to_wire()


@pytest.mark.parametrize("which", [w for w in ANIMATED if w != "equation"])
def test_a_part_on_the_timeline_moves_through_its_equation(fake, which) -> None:
    """A glyph's node is drawn inside its equation's: a move of a part on the timeline
    is a move of its glyphs' nodes, taken into the equation's coordinates."""
    import numpy as np

    from palladion.ir import schema_fb as fb
    from palladion.timeline.tests.test_animate import Played

    eq = MathTex("a", "+b")
    s = taken(eq)
    part = ANIMATED[which](eq)
    s.timeline = Sequential(Animation(eq, key="hold"), part.animate(key="move").shift(UP))
    pl = Played(s, "hold", "move")
    pl.by_node = {pl.index(eq): eq}  # the move is taken in through the equation's world
    moved = {id(g) for g in part.family_members_with_points()}
    for g in eq.declare_glyphs():
        end = pl.prop(g, fb.PropertyId.Translation, 60)
        np.testing.assert_allclose(end, UP if id(g) in moved else (0.0, 0.0, 0.0), atol=1e-12)


def test_a_selection_saved_before_the_take_is_taken_with_its_equation(fake) -> None:
    eq = MathTex("x", "y")
    sel = eq.select_tex("y")
    taken(eq)
    for edit in (lambda: sel.set_color(RED), lambda: sel.set_color(RED, family=False), lambda: sel.shift(UP)):
        with pytest.raises(DiagnosticError, match="BASE_EDIT_AFTER_TIMELINE") as e:
            edit()
        assert "edits the base of TexSelection(tex 'y' of MathTex)" in str(e.value)
    assert tuple(eq.declare_glyphs()[1].get_color()) != tuple(RED)


@pytest.mark.parametrize("declared", [False, True], ids=["equation lazy", "equation declared"])
def test_a_glyph_of_a_taken_selection_is_taken_however_it_is_reached(fake, declared) -> None:
    eq = MathTex("x", "y")
    if declared:
        eq.declare_glyphs()
    sel = eq.select_tex("x")
    assert not sel.resolved
    taken(eq, sel)  # the selection alone is animated; the equation is on the scene
    x, y = eq.declare_glyphs()
    with pytest.raises(DiagnosticError, match="BASE_EDIT_AFTER_TIMELINE"):
        x.set_color(RED)
    y.set_color(RED)  # no glyph of the taken selection: still the author's
    assert tuple(y.get_color()) == pytest.approx(tuple(RED))


def test_split_through_a_live_view_made_before_the_glyphs_were_declared(fake) -> None:
    eq = MathTex("x", "y")
    live = eq.live
    assert len(live.split()) == 2
    eq.declare_glyphs()
    assert len(live.split()) == 2 and len(live.split()) == 2 and len(eq.split()) == 2
    single = SingleStringMathTex("xy")
    view = single.live
    single.declare_glyphs()
    assert len(view.split()) == 2 and len(single.split()) == 2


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
    assert [id(h) for h in eq._taken_with()] == [*map(id, eq._parts), id(sel)]  # a held selection too
    assert not sel.resolved and not eq.glyphs_declared
    sel._resolve_for_view()
    assert sel.resolved and eq.glyphs_declared
    glyphs = eq.declare_glyphs()
    assert eq._paint_nodes() == [g.node for g in eq._glyphs] and len(eq._paint_nodes()) == 3
    assert {id(h) for h in eq._taken_with()} == {id(p) for p in eq._parts} | {id(sel)} | {id(g) for g in glyphs}
    del sel
    assert len(eq._taken_with()) == len(eq._parts) + len(glyphs)  # a selection no one holds is forgotten
    lazy = MathTex("x")
    lazy._resolve_for_view()
    assert lazy.glyphs_declared


@pytest.mark.parametrize("through", ["a copy", "unpickled"])
def test_a_copied_or_loaded_equation_keeps_its_selections_for_the_take(fake, through) -> None:
    """Its registry starts from the selections that came with it: one it keeps among its
    own attributes is taken with it by name; one held beside it is protected through the
    equation's glyphs."""
    import pickle

    from palladion.mobject import VGroup

    eq = MathTex("x", "y")
    eq._kept = eq.select_tex("y")
    beside = eq.select_tex("x")
    eq2, beside2 = (VGroup(eq, beside).copy() if through == "a copy" else pickle.loads(pickle.dumps(VGroup(eq, beside))))
    assert eq2._kept._equation is eq2 and beside2._equation is eq2 and eq2._kept in eq2._taken_with()
    taken(eq2)
    with pytest.raises(DiagnosticError, match="BASE_EDIT_AFTER_TIMELINE") as e:
        eq2._kept.set_color(RED)
    assert "edits the base of TexSelection(tex 'y'" in str(e.value)
    for edit in (lambda: beside2.set_color(RED), lambda: beside2.shift(UP)):
        with pytest.raises(DiagnosticError, match="BASE_EDIT_AFTER_TIMELINE"):
            edit()  # one held beside the equation is refused through its glyph or by its own name
    eq._kept.set_color(RED)  # the original was never taken
    assert tuple(eq.declare_glyphs()[1].get_color()) == pytest.approx(tuple(RED))


@pytest.mark.parametrize("declared", [False, True], ids=["taken lazy", "taken declared"])
def test_a_selection_never_used_is_not_evaluated_when_its_equation_is_taken(fake, declared) -> None:
    """Taking the whole equation protects every glyph, so a saved selection is marked
    with it and its query is left alone: one that names nothing raises where it is
    read, never at the take or at another part's read."""
    eq = MathTex("x", "y")
    unused = eq.select_term("z")
    if declared:
        eq.declare_glyphs()
    taken(eq)
    assert np.allclose(eq[0].get_center(), MathTex("x", "y")[0].get_center())
    assert len(eq.declare_glyphs()) == 2 and not unused.resolved
    with pytest.raises(LookupError):
        len(unused)
    with pytest.raises(DiagnosticError, match="BASE_EDIT_AFTER_TIMELINE"):
        eq[1][0].set_color(RED)


def test_a_view_of_an_equation_never_evaluates_a_selection_that_was_not_used(fake) -> None:
    """The kernel finds a view's family through `_taken_with()`: a saved selection that
    is unresolved and not itself taken answers nothing there, so its query is left
    alone whether or not the equation's glyphs are declared."""
    for declared in (False, True):
        eq = MathTex("x", "y")
        unused = eq.select_term("z")
        if declared:
            eq.declare_glyphs()
        s = Scene(fps=30)
        s.add(eq)
        s.timeline = Sequential(eq.animate.set_color(RED))
        s.to_wire()
        assert not unused.resolved and unused._taken_with() == []


AUTHOR_EDITS = {
    "arrange": lambda eq: eq.arrange(),
    "arrange_in_grid": lambda eq: eq.arrange_in_grid(),
    "space_out_submobjects": lambda eq: eq.space_out_submobjects(),
    "add_background_rectangle": lambda eq: eq.add_background_rectangle(),
    "add_to_back": lambda eq: eq.add_to_back(Square(0.2)),
    "insert": lambda eq: eq.insert(0, Square(0.2)),
    "sort": lambda eq: eq.sort(),
    "shuffle": lambda eq: eq.shuffle(),
    "invert": lambda eq: eq.invert(),
    "sort_alphabetically": lambda eq: eq.sort_alphabetically(),
    "submobjects =": lambda eq: setattr(eq, "submobjects", [Square(0.2)]),
    "gradient": lambda eq: eq.set_color_by_gradient(RED, "#00FF00"),
    "match_style of a lazy part": lambda eq: eq.match_style(MathTex("y")[0]),
    "match_style, not the family": lambda eq: eq.match_style(Square(0.2), family=False),
}


@pytest.mark.parametrize("provider", [False, True], ids=["no provider", "provider"])
@pytest.mark.parametrize("which", list(AUTHOR_EDITS))
def test_an_author_edit_of_a_lazy_taken_equation_is_refused_naming_it_before_it_declares(fakes, provider,
                                                                                         which) -> None:
    from palladion.animation import FadeIn
    from palladion.mobject import using_measure_provider

    with using_measure_provider(fakes()) if provider else _no_provider():
        eq = MathTex("x", "y", key="eq")
        s = Scene(fps=30)
        s.add(eq)
        s.timeline = FadeIn(eq)
        with pytest.raises(DiagnosticError, match="BASE_EDIT_AFTER_TIMELINE") as e:
            AUTHOR_EDITS[which](eq)
        assert "MathTex key='eq'" in str(e.value)  # the equation, not one of its parts
        assert not eq.glyphs_declared  # refused before it declares: no provider asked


def _no_provider():
    import contextlib

    from palladion.mobject import set_measure_provider

    @contextlib.contextmanager
    def none():
        previous = set_measure_provider(None)
        try:
            yield
        finally:
            set_measure_provider(previous)

    return none()

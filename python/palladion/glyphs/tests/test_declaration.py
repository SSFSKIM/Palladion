"""What reads and parent-only paint do to an equation's or a text's glyphs before they
are declared (C3 V6; the ruling that declaration is decided once per export, before
any item prepares, and never by a read or an author's edit).

- `_drawn_count()` is the number of glyphs a typeset (or a part of one) would draw once
  declared, plus what its added members draw: it asks the provider for the structure
  and makes no node. `Write`'s run time and lag are counted with it.
- Paint set on the typeset alone (`family=False`) is its own, as Manim's parent's is:
  it changes none of the glyphs, declared later or not, and the typeset's own reads
  return it (Manim CE 0.20.1: `MathTex("x^2").set_fill(RED, family=False)` leaves each
  glyph's fill white, the parent's fill red)."""

from __future__ import annotations

import pytest

import palladion
from palladion.animation.reveal import drawn_members
from palladion.glyphs.tests.test_reveal import Composed
from palladion.ir import schema_fb as fb
from palladion.mobject.style import STROKE_WIDTH_UNIT
from palladion.mobject.typeset import using_measure_provider
from palladion.theme.colors import BLUE, RED, WHITE
from palladion.theme.colors import color as _color
from palladion.timeline import Scene
from palladion.timeline.tests.wiremodel import Model

P = fb.PropertyId


@pytest.fixture
def provider():
    with using_measure_provider(Composed()) as p:
        yield p


def _typesets(subject) -> list:
    """The typesets in `subject`'s family as it stands (nothing declared)."""
    from palladion.glyphs.typeset import GlyphTypeset

    seen, out, stack = set(), [], [subject]
    while stack:
        m = stack.pop()
        if id(m) in seen:
            continue
        seen.add(id(m))
        eq = m if isinstance(m, GlyphTypeset) else getattr(m, "_equation", None)
        if eq is not None and all(e is not eq for e in out):
            out.append(eq)
        if not isinstance(m, GlyphTypeset) and eq is None:
            stack.extend(m._submobjects)
    return out


SUBJECTS = {
    "an equation": lambda: palladion.MathTex("x^2"),
    "a long equation": lambda: palladion.MathTex("a+b+c+d+e+f+g+h"),
    "a text": lambda: palladion.Text("Hello world"),
    "a part": lambda: palladion.MathTex("a", "+", "b")[1],
    "a group of two parts": lambda: (lambda eq: palladion.VGroup(eq[0], eq[2]))(palladion.MathTex("xy", "+", "z")),
    "a part shared by two groups": lambda: (lambda p: palladion.VGroup(palladion.VGroup(p), palladion.VGroup(p)))(
        palladion.MathTex("xy")[0]),
    "a group of a typeset and paths": lambda: palladion.VGroup(palladion.Square(), palladion.MathTex("x+y"),
                                                               palladion.Line(), palladion.Text("ab")),
    "an equation with added members": lambda: palladion.MathTex("x^2").add(palladion.Square(), palladion.Dot()),
    "an equation with a space": lambda: palladion.MathTex(r"a\ b"),
    "an equation with an empty part": lambda: palladion.MathTex("a", "", "b"),
    "a part and its whole equation": lambda: (lambda eq: palladion.VGroup(eq[1], eq))(palladion.MathTex("a", "+", "b")),
    "two overlapping selections": lambda: (lambda eq: palladion.VGroup(eq.select_tex("a+"), eq.select_tex("+b")))(
        palladion.MathTex("a+b")),
    "a part listed twice": lambda: (lambda eq: palladion.VGroup(eq[0], eq[0], eq[2]))(palladion.MathTex("a", "+", "b")),
    "a DecimalNumber": lambda: palladion.DecimalNumber(3.14),
    "a BraceLabel": lambda: palladion.BraceLabel(palladion.Square(), "x"),
}


@pytest.mark.parametrize("name", list(SUBJECTS))
def test_the_count_of_drawn_glyphs_equals_the_declared_walk_and_declares_nothing(name, provider) -> None:
    from palladion.animation.creation import Write, _drawn_count

    subject = SUBJECTS[name]()
    typesets = _typesets(subject)
    before = [t.glyphs_declared for t in typesets]  # a DecimalNumber declares its digits as it is made
    assert typesets and not all(before) or name == "a DecimalNumber", "the subject starts undeclared"
    w = Write(subject)
    timing = (w.run_time, w.lag_ratio)  # Write's count: it declares nothing
    assert [t.glyphs_declared for t in typesets] == before, f"{name}: Write's timing read declared"
    count = _drawn_count(subject)
    assert [t.glyphs_declared for t in typesets] == before, f"{name}: the count declared"
    declared = len(drawn_members(subject))
    assert all(t.glyphs_declared for t in typesets)
    assert count == declared, (name, count, declared)
    assert (1 if declared < 15 else 2, min(4.0 / max(1.0, declared), 0.2)) == timing, name


def test_the_count_asks_for_the_structure_and_makes_no_node(provider) -> None:
    eq = palladion.MathTex("x^2")
    before = list(eq.node.children)
    assert eq._drawn_count() == 2
    assert provider.asked and not eq.glyphs_declared
    assert len(eq.node.children) == len(before) and all(a is b for a, b in zip(eq.node.children, before))


def test_a_glyph_with_no_ink_is_not_counted(provider) -> None:
    eq = palladion.MathTex(r"a\ b")
    assert eq._drawn_count() == 2  # `\ ` is an item with no ink here (`InklessSpaces`)
    assert not eq.glyphs_declared


# -- paint set on the typeset alone -------------------------------------------------------------

def _rgb(c) -> tuple:
    return tuple(float(v) for v in _color(c))


PARENT_ONLY = {
    "set_fill": (lambda m: m.set_fill(RED, family=False), {"fill_color": RED}),
    "set_fill opacity": (lambda m: m.set_fill(opacity=0.3, family=False), {"fill_opacity": 0.3}),
    "set_stroke": (lambda m: m.set_stroke(BLUE, 3, family=False), {"stroke_color": BLUE, "stroke_width": 3.0}),
    "set_color": (lambda m: m.set_color(RED, family=False), {"fill_color": RED, "stroke_color": RED}),
    "set_opacity": (lambda m: m.set_opacity(0.25, family=False), {"fill_opacity": 0.25, "stroke_opacity": 0.25}),
}
READ = {"fill_color": lambda m: m.get_fill_color(), "fill_opacity": lambda m: m.get_fill_opacity(),
        "stroke_color": lambda m: m.get_stroke_color(), "stroke_width": lambda m: m.get_stroke_width(),
        "stroke_opacity": lambda m: m.get_stroke_opacity()}


def _drawn(node) -> dict:
    return {name: node.base(name) for name in READ}


def _same(a, b) -> bool:
    if isinstance(a, tuple) or isinstance(b, tuple):
        return tuple(float(x) for x in a) == tuple(float(x) for x in b)
    return float(a) == float(b)


@pytest.mark.parametrize("make", ["MathTex", "Text"])
@pytest.mark.parametrize("paint", list(PARENT_ONLY))
def test_paint_of_the_typeset_alone_changes_no_glyph_declared_after_it(make, paint, provider) -> None:
    subject = palladion.MathTex("x^2") if make == "MathTex" else palladion.Text("ab")
    subject.node.key = "t"
    drawn = _drawn(subject.node)  # what the glyphs would start from
    edit, wanted = PARENT_ONLY[paint]
    edit(subject)
    assert not subject.glyphs_declared, "a paint of the typeset alone declares nothing"
    assert all(_same(subject.node.base(k), v) for k, v in drawn.items()), "the node still draws the glyphs as before"
    for k, v in wanted.items():  # the typeset's own reads return what was set
        got = READ[k](subject)
        assert _same(_rgb(got) if k.endswith("color") else got, _rgb(v) if k.endswith("color") else v), (k, got)
    subject._resolve_for_view()
    glyphs = subject.family_members_with_points()
    assert glyphs and all(g is not subject for g in glyphs)
    for g in glyphs:
        assert all(_same(g.node.base(k), v) for k, v in drawn.items()), (g, _drawn(g.node), drawn)
    for k, v in wanted.items():  # the typeset's node holds its own paint now, drawing nothing
        got = READ[k](subject)
        assert _same(_rgb(got) if k.endswith("color") else got, _rgb(v) if k.endswith("color") else v), (k, got)
        on_node = subject.node.base(k)
        want = _rgb(v) if k.endswith("color") else v * STROKE_WIDTH_UNIT if k == "stroke_width" else v
        assert _same(on_node, want), (k, on_node)
    # built: every glyph node on the wire has the paint it started from
    s = Scene(fps=10)
    s.add(subject)
    model = Model(s.to_wire())
    at = model.node("t")
    wired = [i for i, parent in enumerate(model.parents) if parent == at]
    assert len(wired) == len(glyphs)
    for i in wired:
        assert model.base.get((i, P.FillColor)) == tuple(drawn["fill_color"]), model.base.get((i, P.FillColor))
        assert model.base.get((i, P.FillOpacity), (1.0,)) == (float(drawn["fill_opacity"]),)
        assert model.base.get((i, P.StrokeWidth), (0.0,)) == (float(drawn["stroke_width"]),)


def test_paint_of_the_whole_after_paint_of_the_typeset_alone_reaches_every_glyph(provider) -> None:
    """Manim: `set_fill(RED, family=False)` then `set_fill(BLUE)` leaves the parent and
    every glyph blue."""
    eq = palladion.MathTex("x^2")
    eq.set_fill(RED, family=False)
    eq.set_fill(BLUE)
    assert _rgb(eq.get_fill_color()) == _rgb(BLUE)
    eq._resolve_for_view()
    for g in eq.family_members_with_points():
        assert _same(g.node.base("fill_color"), _rgb(BLUE))
    assert _same(eq.node.base("fill_color"), _rgb(BLUE))


def test_paint_of_the_whole_is_unchanged(provider) -> None:
    """`family=True` (the default) paints the node, which draws the glyphs, and every
    glyph declared after it starts from it; `fade` of the whole reaches them too."""
    eq = palladion.MathTex("x^2")
    eq.set_color(RED).set_stroke(width=2).fade(0.5)
    assert _same(eq.node.base("fill_color"), _rgb(RED)) and _same(eq.node.base("fill_opacity"), 0.5)
    assert _same(eq.node.base("stroke_width"), 2 * STROKE_WIDTH_UNIT)
    eq._resolve_for_view()
    for g in eq.family_members_with_points():
        assert _same(g.node.base("fill_color"), _rgb(RED)) and _same(g.node.base("fill_opacity"), 0.5)
        assert _same(g.node.base("stroke_width"), 2 * STROKE_WIDTH_UNIT)


def test_paint_of_a_declared_typeset_alone_stays_its_own(provider) -> None:
    eq = palladion.MathTex("x^2")
    eq._resolve_for_view()
    eq.set_fill(RED, family=False)
    for g in eq.family_members_with_points():
        assert _same(g.node.base("fill_color"), _rgb(WHITE))
    assert _rgb(eq.get_fill_color()) == _rgb(RED)


def test_a_background_stroke_of_the_typeset_alone_is_not_the_glyphs(provider) -> None:
    eq = palladion.MathTex("x^2")
    eq.set_stroke(RED, opacity=0.5, background=True, family=False)
    assert _rgb(eq.get_stroke_color(background=True)) == _rgb(RED)
    eq._resolve_for_view()
    for g in eq.family_members_with_points():
        assert _rgb(g.get_stroke_color(background=True)) != _rgb(RED)
        assert g.get_stroke_opacity(background=True) == 1.0

"""What reads and parent-only paint do to an equation's or a text's glyphs before they
are declared (C3 V6; the ruling that declaration is decided once per export, before
any item prepares, and never by a read or an author's edit).

- `_drawn_count()` is the number of glyphs a typeset (or a part of one) would draw once
  declared, plus what its added members draw: it asks the provider for the structure
  and makes no node. `Write`'s run time and lag are counted with it.
- Paint set on the typeset alone (`family=False`) is its own, as Manim's parent's is:
  it changes none of the glyphs, declared later or not, and the typeset's own reads
  return it (Manim CE 0.20.1: `MathTex("x^2").set_fill(RED, family=False)` leaves each
  glyph's fill white, the parent's fill red). A later paint of the whole that reads
  paint (`fade`, `fade_to`, `match_style`) treats each from its own, as Manim's walk
  reads each member's."""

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
    from palladion.animation.reveal import declared as declare
    declare(subject)  # the hand-over's declaration (`_members_needed`); drawn_members walks, declaring nothing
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


# -- each member painted from its own paint (Manim CE 0.20.1, measured) ---------------------------

def _glyph_paint(subject) -> list:
    subject._resolve_for_view()
    return [(_rgb(g.get_fill_color()), float(g.get_fill_opacity()), _rgb(g.get_stroke_color()),
             float(g.get_stroke_opacity()), float(g.get_stroke_opacity(background=True)))
            for g in subject.family_members_with_points()]


@pytest.mark.parametrize("make", ["MathTex", "Text"])
def test_a_fade_of_the_whole_fades_the_typeset_and_its_glyphs_each_from_its_own(make, provider) -> None:
    """Manim: `Text("ab").set_opacity(0.2, family=False).fade(0.5)` leaves the parent at
    0.1 (fill, stroke, background) and each glyph at 0.5; a background stroke of the
    parent alone at 0.4, faded, is 0.2 on it and 0.5 on the glyphs."""
    def made():
        return palladion.MathTex("ab") if make == "MathTex" else palladion.Text("ab")

    t = made().set_opacity(0.2, family=False).fade(0.5)
    assert not t.glyphs_declared
    assert (float(t.get_fill_opacity()), float(t.get_stroke_opacity()),
            float(t.get_stroke_opacity(background=True))) == (0.1, 0.1, 0.1)
    assert {p[1:2] + p[3:] for p in _glyph_paint(t)} == {(0.5, 0.5, 0.5)}
    assert (float(t.get_fill_opacity()), float(t.get_stroke_opacity())) == (0.1, 0.1)

    t = made().set_stroke(RED, opacity=0.4, background=True, family=False).fade(0.5)
    assert float(t.get_stroke_opacity(background=True)) == pytest.approx(0.2)
    assert {p[4] for p in _glyph_paint(t)} == {0.5}
    assert float(t.get_stroke_opacity(background=True)) == pytest.approx(0.2)


@pytest.mark.parametrize("make", ["MathTex", "Text"])
def test_fade_to_blends_the_glyphs_from_their_colour_and_leaves_the_typeset_its_own(make, provider) -> None:
    """Manim: after `set_color(RED, family=False)`, `fade_to(BLUE, 0.5)` leaves the parent
    red (it has no points) and blends each glyph from white: #ABE1EE. Without a paint of
    its own the parent's colour stays too."""
    def made():
        return palladion.MathTex("ab") if make == "MathTex" else palladion.Text("ab")

    blend = pytest.approx(_rgb("#ABE1EE"), abs=1 / 255)  # Manim's colour is held in 8 bits
    t = made().set_color(RED, family=False).fade_to(BLUE, 0.5)
    assert not t.glyphs_declared
    assert _rgb(t.get_fill_color()) == _rgb(RED) and _rgb(t.get_stroke_color()) == _rgb(RED)
    assert all(p[0] == blend and p[2] == blend for p in _glyph_paint(t))
    assert _rgb(t.get_fill_color()) == _rgb(RED)

    t = made()
    before = _rgb(t.get_fill_color())
    t.fade_to(BLUE, 0.5)
    assert _rgb(t.get_fill_color()) == before
    assert all(p[0] == blend for p in _glyph_paint(t))


@pytest.mark.parametrize("make", ["MathTex", "Text"])
def test_match_style_takes_the_sources_own_paint_and_its_glyphs_paint_apart(make, provider) -> None:
    """Manim: `Text("cd").match_style(Text("ab").set_color(RED, family=False))` gives a
    red parent and white glyphs; with `set_opacity(0.3, family=False)`, a parent at 0.3
    and glyphs at 1."""
    def made(s):
        return palladion.MathTex(s) if make == "MathTex" else palladion.Text(s)

    src = made("ab").set_color(RED, family=False)
    t = made("cd").match_style(src)
    assert not src.glyphs_declared and not t.glyphs_declared
    assert _rgb(t.get_fill_color()) == _rgb(RED) and _rgb(t.get_stroke_color()) == _rgb(RED)
    assert {p[0] for p in _glyph_paint(t)} == {p[2] for p in _glyph_paint(t)} == {_rgb(WHITE)}

    t = made("cd").match_style(made("ab").set_opacity(0.3, family=False))
    assert float(t.get_fill_opacity()) == pytest.approx(0.3)
    assert {p[1] for p in _glyph_paint(t)} == {1.0}


def test_paint_of_the_typeset_alone_is_refused_at_the_call_as_the_nodes_would_be(provider) -> None:
    t = palladion.Text("ab")
    with pytest.raises(TypeError):
        t.set_fill(opacity="bad", family=False)
    with pytest.raises(TypeError):
        t.set_stroke(width="bad", family=False)
    assert not t.glyphs_declared
    t._resolve_for_view()  # nothing was kept to fail here


# -- the count through views, after a change of the source, and in one ask per count --------------

def test_an_equation_and_its_view_count_its_glyphs_once(provider) -> None:
    from palladion.animation.creation import Write, _drawn_count

    e = palladion.MathTex("abcdefgh")
    assert _drawn_count(palladion.VGroup(e, e[0]).live) == 8
    assert _drawn_count(palladion.VGroup(e.live, e[0])) == 8
    assert Write(palladion.VGroup(e, e[0]).live).run_time == 1
    assert not e.glyphs_declared
    copy = e.copy()
    assert Write(palladion.VGroup(e, copy)).run_time == 2  # a copy's glyphs are its own: 16


def test_a_view_made_before_declaring_counts_the_declared_equation(provider) -> None:
    from palladion.animation.creation import Write, _drawn_count

    e = palladion.MathTex("abcdefgh")
    v = e.live
    e._resolve_for_view()
    asked = len(provider.asked)
    assert _drawn_count(v) == 8
    assert len(provider.asked) == asked, "declared: counted from its glyphs, asking nothing"
    assert Write(v).run_time == 1


def test_the_count_refuses_a_source_changed_behind_the_handle(provider) -> None:
    from palladion.animation.creation import _drawn_count

    e = palladion.MathTex("x", "+", "y")
    part = e[0]
    e.node.source = "y"
    asked = len(provider.asked)
    for subject in (e, part):
        with pytest.raises(ValueError, match="source was changed"):
            _drawn_count(subject)
    assert len(provider.asked) == asked


def test_one_count_asks_each_equation_once(provider) -> None:
    from palladion.animation.creation import _drawn_count

    e = palladion.MathTex("a", "b", "c")
    assert _drawn_count(e[0]) == 1
    assert len(provider.asked) == 1
    calls = []
    assign = e._assign_parts
    e.__dict__["_assign_parts"] = lambda structure: calls.append(1) or assign(structure)
    assert _drawn_count(palladion.VGroup(e[0], e[1], e[2], e)) == 3
    assert len(provider.asked) == 2 and len(calls) == 1


def test_a_background_stroke_of_the_whole_after_one_of_the_typeset_alone_reaches_the_glyphs(provider) -> None:
    eq = palladion.MathTex("x^2")
    eq.set_stroke(RED, opacity=0.5, background=True, family=False)
    eq.set_stroke(BLUE, background=True)
    assert _rgb(eq.get_stroke_color(background=True)) == _rgb(BLUE)
    assert eq.get_stroke_opacity(background=True) == 0.5
    eq._resolve_for_view()
    for g in eq.family_members_with_points():
        assert _rgb(g.get_stroke_color(background=True)) == _rgb(BLUE)
        assert g.get_stroke_opacity(background=True) == 1.0


# -- a match at the declared match's levels, without declaring (Manim CE 0.20.1, measured) --------

MATCH_SOURCES = {
    "a part's own paint apart from its glyphs'": lambda: palladion.MathTex("x", color=RED).set_color(
        WHITE, family=False),
    "an equation": lambda: palladion.MathTex("x"),
    "an equation coloured as made": lambda: palladion.MathTex("x", color=RED),
    "an equation's own paint": lambda: palladion.MathTex("x").set_color(RED, family=False),
    "a part painted alone": lambda: (lambda m: (m[1].set_color(RED, family=False), m)[1])(palladion.MathTex("x", "y")),
    "a text's own paint": lambda: palladion.Text("ab").set_color(RED, family=False),
    "an equation with an empty part": lambda: palladion.MathTex("a", "{}", "b", color=RED),
}
MATCH_DESTS = {"Text": lambda: palladion.Text("ab"), "MathTex": lambda: palladion.MathTex("ab"),
               "MathTex of two parts": lambda: palladion.MathTex("a", "b")}


def _members_paint(t) -> list:
    return [(_rgb(m.get_fill_color()), float(m.get_fill_opacity()), _rgb(m.get_stroke_color()),
             float(m.get_stroke_width())) for m in t.get_family()]


@pytest.mark.parametrize("dest", list(MATCH_DESTS))
@pytest.mark.parametrize("source", list(MATCH_SOURCES))
def test_a_match_of_an_undeclared_source_is_the_declared_match_and_declares_no_source(source, dest, provider) -> None:
    lazy_source, lazy = MATCH_SOURCES[source](), MATCH_DESTS[dest]()
    lazy.match_style(lazy_source)
    assert not lazy_source.glyphs_declared
    declared_source, declared = MATCH_SOURCES[source](), MATCH_DESTS[dest]()
    declared_source.declare_glyphs()
    declared.declare_glyphs()
    declared.match_style(declared_source)
    lazy.declare_glyphs()
    assert _members_paint(lazy) == _members_paint(declared)


def test_a_text_matched_to_an_equation_takes_its_parts_paint(provider) -> None:
    """Manim: `Text("ab").match_style(MathTex("x", color=RED).set_color(WHITE, family=False))`
    gives each glyph the part's paint, white at fill opacity 0; a MathTex destination's
    glyphs take the source's red glyphs' paint."""
    def source():
        return palladion.MathTex("x", color=RED).set_color(WHITE, family=False)

    t = palladion.Text("ab").match_style(source())
    assert {(p[0], p[1]) for p in _glyph_paint(t)} == {(_rgb(WHITE), 0.0)}
    m = palladion.MathTex("ab").match_style(source())
    assert {(p[0], p[1]) for p in _glyph_paint(m)} == {(_rgb(RED), 1.0)}


@pytest.mark.parametrize("make", ["MathTex", "Text"])
def test_a_typeset_matched_to_itself_keeps_its_own_paint_and_its_glyphs(make, provider) -> None:
    """Manim: `t = Text("ab").set_color(RED, family=False); t.match_style(t)` leaves the
    parent red and the glyphs white."""
    t = palladion.MathTex("ab") if make == "MathTex" else palladion.Text("ab")
    t.set_color(RED, family=False)
    t.match_style(t)
    assert _rgb(t.get_fill_color()) == _rgb(RED) and _rgb(t.get_stroke_color()) == _rgb(RED)
    assert {p[0] for p in _glyph_paint(t)} == {_rgb(WHITE)}


def test_a_stroke_width_of_the_typeset_alone_is_refused_at_the_call_in_engine_units(provider) -> None:
    from palladion import expr as X

    t = palladion.Text("ab")
    with pytest.raises(TypeError):
        t.set_stroke(width=X.time() > 0, family=False)
    t._resolve_for_view()  # nothing was kept to fail here


def test_a_failed_part_assignment_leaves_no_structure_on_the_equation(provider) -> None:
    from palladion.animation.creation import _drawn_count

    e = palladion.MathTex("a", "b")

    def fails(structure):
        raise RuntimeError("assignment failed")

    e.__dict__["_assign_parts"] = fails
    with pytest.raises(RuntimeError, match="assignment failed"):
        _drawn_count(e[0])
    assert e._structure is None and not e.glyphs_declared
    assert all("_part_items" not in p.__dict__ for p in e._parts)


def test_a_destination_with_no_part_takes_the_sources_own_style_only(provider) -> None:
    d = palladion.MathTex("")
    d.match_style(palladion.MathTex("x").set_color(RED, family=False))
    assert _rgb(d.get_fill_color()) == _rgb(RED) and not d.glyphs_declared


class _Failing:
    """`inner`, except that it cannot answer for `source`: asking it of that raises."""

    def __init__(self, inner, source: str):
        self.inner, self.source = inner, source

    def structure(self, request):
        if request.source == self.source:
            raise RuntimeError("the provider failed")
        return self.inner.structure(request)

    def ink_box(self, request):
        if request.source == self.source:
            raise RuntimeError("the provider failed")
        return self.inner.ink_box(request)


@pytest.mark.parametrize("dest", ["declared", "lazy with an added member"])
def test_a_match_whose_source_count_fails_changes_nothing(dest, provider) -> None:
    from palladion.mobject.typeset import using_measure_provider

    d = palladion.Text("abc")
    if dest == "declared":
        d.declare_glyphs()
    else:
        d.add(palladion.Square())
    source = palladion.Text("xyz").set_color(RED, family=False)  # its glyphs' paint differs: counted
    before = _members_paint(d) if dest == "declared" else None
    with using_measure_provider(_Failing(provider, "xyz")):
        with pytest.raises(RuntimeError, match="the provider failed"):
            d.match_style(source)
    if dest == "declared":
        assert _members_paint(d) == before
    else:
        assert not d.glyphs_declared and _rgb(d.get_fill_color()) == _rgb(WHITE)


def test_two_styles_sharing_one_expression_are_the_same(provider) -> None:
    from palladion import expr as X
    from palladion.glyphs.typeset import _same_style

    e = 0.5 + 0.25 * X.time()
    assert _same_style({"fill_opacity": e}, {"fill_opacity": e})
    assert not _same_style({"fill_opacity": e}, {"fill_opacity": 0.5 + 0.5 * X.time()})


def test_a_source_whose_number_of_members_changes_no_paint_asks_nothing() -> None:
    from palladion.mobject.typeset import set_measure_provider

    previous = set_measure_provider(None)
    try:
        d, source = palladion.MathTex("x"), palladion.Text("abc")
        d.match_style(source)
        assert not d.glyphs_declared and not source.glyphs_declared
    finally:
        set_measure_provider(previous)


def test_the_parts_of_a_source_are_counted_from_one_assignment(provider) -> None:
    source = palladion.MathTex(*"abcdefgh", color=RED)  # its parts' own paint differs from its glyphs'
    calls = []
    found = source._found
    source.__dict__["_found"] = lambda *a, **k: calls.append(1) or found(*a, **k)
    palladion.MathTex(*"xyzw").match_style(source)
    assert len(calls) == 1  # one assignment of the parts, not one per part

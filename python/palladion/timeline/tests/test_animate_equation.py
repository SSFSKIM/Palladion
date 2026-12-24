"""`.animate` on a handle whose members are declared on demand (a lazy equation, its
parts and selections; C3 AD7, AD9): a view declares the real equation when the chain
needs members, a whole-equation paint chain stays lazy, and the paint it records is
written at the hand-over on the nodes that draw it (`Mobject._paint_nodes`), each from
its own value then. The equation's answers are V6's (`tex/`); this is the kernel's side."""

from __future__ import annotations

import numpy as np
import pytest

from palladion import mobject as M
from palladion import timeline as TL
from palladion.animation.fading import FadeIn
from palladion.ir import schema_fb as fb
from palladion.mobject.style import STROKE_WIDTH_UNIT
from palladion.mobject.typeset import using_measure_provider
from palladion.rate import smooth
from palladion.tex import MathTex, TexGlyph
from palladion.theme import constants as C
from palladion.theme.colors import BLUE, GREEN, RED, WHITE

from palladion.glyphs.tests.test_reveal_built import built  # noqa: F401 (a fixture: daemon, pld-ir, typesetting tool)

from .test_animate import Played

P = fb.PropertyId


@pytest.fixture(autouse=True)
def fake():
    from palladion.tex.tests.conftest import FakeStructures

    with using_measure_provider(FakeStructures()) as p:
        yield p


def play(eq, *anims) -> Played:
    s = TL.Scene(fps=30)
    s.add(eq)
    keys = [f"a{i}" for i in range(len(anims))]
    for a, k in zip(anims, keys, strict=True):
        a.key = k
    s.timeline = TL.Sequential(*anims)
    pl = Played(s, *keys)
    pl.by_node = {}
    return pl


def mix(a, b, frame: int) -> np.ndarray:
    r = smooth((frame % 30) / 30)
    return np.asarray(tuple(a)) + r * (np.asarray(tuple(b)) - np.asarray(tuple(a)))


def tracks(pl: Played, handle) -> set:
    i = pl.index(handle)
    return {k[1] for k in pl.model.tracks if k[0] == i}


# -- the question asked of any handle -----------------------------------------------------------
def test_a_handle_draws_its_own_paint_by_default() -> None:
    sq = M.VMobject().set_points_as_corners([[0, 0, 0], [1, 0, 0], [1, 1, 0]])
    assert sq._paint_nodes() == [sq.node]
    assert sq._resolve_for_view() is None


# -- each glyph from its own value ---------------------------------------------------------------
def test_a_whole_equation_paint_starts_each_glyph_from_its_own_value() -> None:
    eq = MathTex("x", "y")
    eq[0].set_color(BLUE)  # declares: the chain records on each glyph's view
    pl = play(eq, eq.animate.set_color(RED))
    (g0,), (g1,) = eq[0].submobjects, eq[1].submobjects
    np.testing.assert_allclose(pl.prop(g0, P.FillColor, 12), mix(BLUE, RED, 12), atol=1e-6)
    np.testing.assert_allclose(pl.prop(g1, P.FillColor, 12), mix(WHITE, RED, 12), atol=1e-6)


def test_paint_recorded_lazy_reaches_the_glyphs_declared_after_it_in_timeline_order() -> None:
    eq = MathTex("x", "y")
    first = eq.animate.set_color(RED)  # lazy: recorded on the equation
    assert not eq.glyphs_declared
    second = eq[0].animate.set_color(BLUE)  # a part as the animated handle: declares
    third = eq.animate.set_color(GREEN)
    pl = play(eq, first, second, third)
    (g0,), (g1,) = eq[0].submobjects, eq[1].submobjects
    np.testing.assert_allclose(pl.prop(g0, P.FillColor, 12), mix(WHITE, RED, 12), atol=1e-6)
    np.testing.assert_allclose(pl.prop(g1, P.FillColor, 12), mix(WHITE, RED, 12), atol=1e-6)
    np.testing.assert_allclose(pl.prop(g0, P.FillColor, 42), mix(RED, BLUE, 42), atol=1e-6)
    np.testing.assert_allclose(pl.prop(g0, P.FillColor, 72), mix(BLUE, GREEN, 72), atol=1e-6)
    np.testing.assert_allclose(pl.prop(g1, P.FillColor, 72), mix(RED, GREEN, 72), atol=1e-6)
    assert tuple(g0.get_color()) == pytest.approx(tuple(WHITE))  # the base is the author's, untouched


@pytest.mark.parametrize("order", ["chain first", "declaring animation first"])
def test_paint_reaches_glyphs_the_hand_over_declares(order) -> None:
    eq = MathTex("x", "y")
    chain, fade = eq.animate.set_color(RED), FadeIn(eq[0])
    pl = play(eq, *((chain, fade) if order == "chain first" else (fade, chain)))
    at = 12 if order == "chain first" else 42
    for g in eq.declare_glyphs():
        np.testing.assert_allclose(pl.prop(g, P.FillColor, at), mix(WHITE, RED, at), atol=1e-6)
        np.testing.assert_allclose(pl.prop(g, P.StrokeColor, at), mix(WHITE, RED, at), atol=1e-6)


# -- nothing twice --------------------------------------------------------------------------------
def test_what_the_subtree_carries_stays_on_the_equation_and_paint_is_written_once() -> None:
    eq = MathTex("x", "y")
    pl = play(eq, eq.animate.set_color(RED).scale(2).set_opacity(0.5), FadeIn(eq[0]))
    for g in eq.declare_glyphs():
        assert P.Scale not in tracks(pl, g) and P.Translation not in tracks(pl, g)
        for prop in (P.FillColor, P.StrokeColor, P.FillOpacity, P.StrokeOpacity):
            assert len(pl.model.clips(pl.index(g), prop)) == 1
    assert P.Scale in tracks(pl, eq)


def test_a_declared_equation_is_painted_through_its_glyph_views_alone() -> None:
    eq = MathTex("x", "y")
    eq.declare_glyphs()
    pl = play(eq, eq.animate.set_color(RED))
    for g in eq.declare_glyphs():
        assert len(pl.model.clips(pl.index(g), P.FillColor)) == 1


# -- a read never changes the picture ------------------------------------------------------------
@pytest.mark.parametrize("frame", [0, 12, 30, 42, 60])
def test_a_declaring_read_does_not_change_what_is_drawn(frame) -> None:
    """Undeclared, the equation's node draws its items with its paint; declared, its
    glyph nodes draw them with theirs. At every frame the paint each item is drawn with
    is the same, and so is what the subtree carries. (Where inks overlap, `\\not=`, the
    glyph form blends the overlap twice, as Manim does, and the one node fills the union
    once: C3 AD9 accepts that difference.)"""
    def scene(read: bool):
        eq = MathTex("a + b")
        if read:
            eq[0].get_center()
        pl = play(eq, eq.animate.set_color(RED).set_opacity(0.4), eq.animate.set_fill(BLUE, opacity=0.7))
        return eq, pl

    lazy, pl_lazy = scene(False)
    read, pl_read = scene(True)
    assert not lazy.glyphs_declared and read.glyphs_declared
    for prop in (P.FillColor, P.FillOpacity, P.StrokeColor, P.StrokeOpacity):
        drawn = pl_lazy.prop(lazy, prop, frame)
        for g in read.declare_glyphs():
            assert pl_read.prop(g, prop, frame) == pytest.approx(drawn)
    for prop in (P.Opacity, P.Scale, P.Translation):
        assert pl_read.prop(read, prop, frame) == pytest.approx(pl_lazy.prop(lazy, prop, frame))


# -- views of what is declared on demand ---------------------------------------------------------
def test_a_part_first_named_in_a_chain_is_animated_through_views() -> None:
    eq = MathTex("x", "y")
    pl = play(eq, eq[0].animate(lag_ratio=0.5).set_color(RED))
    (g0,), (g1,) = eq[0].submobjects, eq[1].submobjects
    assert tuple(g0.get_color()) == pytest.approx(tuple(WHITE))  # the base is untouched
    np.testing.assert_allclose(pl.prop(g0, P.FillColor, 30), tuple(RED), atol=1e-6)
    assert not pl.model.clips(pl.index(g1), P.FillColor)


def test_lag_ratio_declares_the_equation_and_staggers_its_glyphs() -> None:
    eq = MathTex("x", "y")
    pl = play(eq, eq.animate(lag_ratio=1.0).set_color(RED))
    g0, g1 = eq.declare_glyphs()
    # two members, lag 1: the first runs over [0, 1/2], the second over [1/2, 1]
    assert pl.prop(g0, P.FillColor, 15) == pytest.approx(tuple(RED))
    assert pl.prop(g1, P.FillColor, 15) == pytest.approx(tuple(WHITE))


def test_a_live_part_reads_through_the_live_view() -> None:
    eq = MathTex("x", "y")
    p = eq.live[0]
    assert type(p).__name__ == "TexSelection_LiveView" and p._real is eq[0]
    assert isinstance(eq.live[1][0]._real, TexGlyph)


def test_fade_to_a_whole_equation() -> None:
    """Manim's `fade_to` reads each member's colour: the view declares the real equation
    and each glyph's view records its blend."""
    eq = MathTex("x", "y")
    pl = play(eq, eq.animate.fade_to(RED, 0.5))
    pl.by_node = {pl.index(g): g for g in eq.declare_glyphs()}  # the blend reads each glyph's own colour
    half = np.asarray(tuple(WHITE)) + 0.5 * (np.asarray(tuple(RED)) - np.asarray(tuple(WHITE)))
    for g in eq.declare_glyphs():
        np.testing.assert_allclose(pl.prop(g, P.FillColor, 30), half, atol=1e-6)


def test_nothing_declares_once_the_clips_are_being_written() -> None:
    """An invariant the paint emission rests on: a leaf that asks for an equation's glyphs
    only while its clips are written would leave a paint clip written before it off them."""
    class Late(TL.Animation):
        def changes(self):
            self.mobjects[0].declare_glyphs()
            return []

    eq = MathTex("x", "y")
    s = TL.Scene(fps=30)
    s.add(eq)
    s.timeline = TL.Sequential(eq.animate.set_color(RED), Late(eq))
    with pytest.raises(RuntimeError, match="declared before emission starts"):
        s.to_wire()
    assert not eq.glyphs_declared


# -- a high review's cases (b18dbb6a..3156f969) ------------------------------------------------
def test_an_animation_groups_given_group_is_settled_at_the_hand_over() -> None:
    eq = MathTex("x", "y")
    s = TL.Scene(fps=30)
    s.add(eq)
    s.timeline = TL.AnimationGroup(eq.animate.set_color(RED), group=eq[0])
    s.to_wire()  # the part resolves at the hand-over, not while clips are written


def test_a_part_view_made_before_the_equation_declared_follows_it() -> None:
    eq = MathTex("x", "y")
    pl = play(eq, eq.animate.set_color_by_tex("x", RED))
    (g0,), (g1,) = eq[0].submobjects, eq[1].submobjects
    np.testing.assert_allclose(pl.prop(g0, P.FillColor, 30), tuple(RED), atol=1e-6)
    assert not pl.model.clips(pl.index(g1), P.FillColor)


@pytest.mark.parametrize("read", [False, True], ids=["lazy", "read first"])
def test_paint_recorded_before_a_declaring_call_is_where_the_glyphs_start(read) -> None:
    eq = MathTex("x", "y")
    if read:
        eq[0].get_center()
    pl = play(eq, eq.animate.set_color(RED).fade_to(BLUE, 0.5))
    pl.by_node = {pl.index(g): g for g in eq.declare_glyphs()}
    half = np.asarray(tuple(RED)) + 0.5 * (np.asarray(tuple(BLUE)) - np.asarray(tuple(RED)))
    for g in eq.declare_glyphs():
        np.testing.assert_allclose(pl.prop(g, P.FillColor, 30), half, atol=1e-6)


def test_a_relative_paint_recorded_lazy_is_relative_to_each_glyph() -> None:
    eq = MathTex("x", "y")
    fade = eq.animate.fade(0.5)
    pl = play(eq, eq[0].animate.set_opacity(0.2), fade)
    pl.by_node = {pl.index(g): g for g in eq.declare_glyphs()}
    g0, g1 = eq.declare_glyphs()
    assert pl.prop(g0, P.FillOpacity, 60) == pytest.approx((0.1,))
    assert pl.prop(g1, P.FillOpacity, 60) == pytest.approx((0.5,))


@pytest.mark.parametrize("read", [False, True], ids=["lazy", "read first"])
def test_a_paint_of_the_equation_alone_draws_on_none_of_its_glyphs(read) -> None:
    eq = MathTex("x", "y")
    if read:
        eq[0].get_center()
    pl = play(eq, eq.animate.set_fill(RED).set_fill(BLUE, family=False))
    assert eq.glyphs_declared == read  # the paint of the equation alone declares nothing
    for g in (eq.declare_glyphs() if read else [eq]):  # lazy: its node draws the glyphs
        np.testing.assert_allclose(pl.prop(g, P.FillColor, 30), tuple(RED), atol=1e-6)


@pytest.mark.parametrize("declared", [False, True])
def test_a_stagger_takes_an_equation_inside_a_group_whole(declared) -> None:
    first, second = MathTex("x", "y"), MathTex("a", "b")
    if declared:
        first.declare_glyphs(), second.declare_glyphs()
    group = M.VGroup(first, second)
    pl = play(group, group.animate(lag_ratio=1.0).set_color(RED))
    assert first.glyphs_declared == declared  # the stagger declares neither
    for eq, color in ((first, RED), (second, WHITE)):
        for g in eq.declare_glyphs() if declared else [eq]:
            assert pl.prop(g, P.FillColor, 15) == pytest.approx(tuple(color))


@pytest.mark.parametrize("taken", [False, True])
def test_a_lazy_part_copies(taken) -> None:
    eq = MathTex("x", "y")
    s = TL.Scene(fps=30)
    s.add(eq)
    if taken:
        s.timeline = TL.Sequential(TL.Animation(eq))
    c = eq[0].copy()
    c.shift(C.UP)
    np.testing.assert_allclose(c.get_center() - eq[0].get_center(), C.UP, atol=1e-9)


def test_a_copied_chain_keeps_its_own_record_of_whole_paint() -> None:
    eq = MathTex("x", "y")
    a = eq.animate.set_color(RED)
    b = a.copy()
    b.set_color(BLUE, family=False)
    pl = play(eq, a, FadeIn(eq[0]))
    for g in eq.declare_glyphs():
        np.testing.assert_allclose(pl.prop(g, P.FillColor, 30), tuple(RED), atol=1e-6)


def test_a_glyph_view_made_by_an_argument_starts_from_the_chains_earlier_paint() -> None:
    eq = MathTex("x", "y")
    chain = eq.animate.set_color(RED).align_to(eq[0][0], C.UP).fade_to(BLUE, 0.5)
    pl = play(eq, chain)
    pl.by_node = {pl.index(g): g for g in eq.declare_glyphs()}
    half = np.asarray(tuple(RED)) + 0.5 * (np.asarray(tuple(BLUE)) - np.asarray(tuple(RED)))
    for g in eq.declare_glyphs():
        np.testing.assert_allclose(pl.prop(g, P.FillColor, 30), half, atol=1e-6)


def test_a_part_with_no_glyph_is_painted_by_tex() -> None:
    eq = MathTex("{}", "x")
    pl = play(eq, eq.animate.set_color_by_tex("{}", RED))
    (g,) = eq.declare_glyphs()
    assert not pl.model.clips(pl.index(g), P.FillColor)


@pytest.mark.parametrize("read", [False, True], ids=["lazy", "read first"])
def test_a_blend_of_the_equation_alone_draws_on_none_of_its_glyphs(read) -> None:
    eq = MathTex("x", "y")
    if read:
        eq[0].get_center()
    pl = play(eq, eq.animate.fade_to(RED, 0.5, family=False))
    for g in eq.declare_glyphs():
        assert not pl.model.clips(pl.index(g), P.FillColor)


def test_a_paint_method_with_a_keyword_only_family_is_forwarded_as_called() -> None:
    class Tile(M.VMobject):
        def set_fill(self, color=None, opacity=None, *, family=True):
            return super().set_fill(color, opacity, family=family)

    t = Tile().set_points_as_corners([[0, 0, 0], [1, 0, 0], [1, 1, 0]])
    pl = play(t, t.animate.set_fill(RED))
    np.testing.assert_allclose(pl.prop(t, P.FillColor, 30), tuple(RED), atol=1e-6)


def test_an_animations_own_group_attribute_is_not_a_handle() -> None:
    sq = M.VMobject().set_points_as_corners([[0, 0, 0], [1, 0, 0], [1, 1, 0]])
    a = sq.animate.shift(C.UP)
    a.group = "axes"
    s = TL.Scene(fps=30)
    s.add(sq)
    s.timeline = a
    s.to_wire()


def test_an_item_asks_for_members_at_the_hand_over() -> None:
    """`Item._prepare`: what an animation needs of its subjects' members it asks at the
    hand-over, before the clips are written (where a declaration is refused)."""
    class Reveal(TL.Animation):
        def _prepare(self):
            self.glyphs = self.mobjects[0].declare_glyphs()

        def changes(self):
            return []

    eq = MathTex("x", "y")
    s = TL.Scene(fps=30)
    s.add(eq)
    r = Reveal(eq)
    s.timeline = TL.Sequential(r)
    s.to_wire()
    assert eq.glyphs_declared and r.glyphs == eq.declare_glyphs()


def test_a_views_member_list_follows_the_members_it_declares() -> None:
    from palladion.mobject.handle import Mobject
    from palladion.tex import SingleStringMathTex, TexGlyph

    eq = SingleStringMathTex("ab")
    v = eq.live
    members = Mobject.submobjects.fget(v)  # bound before the glyphs are declared: none yet
    assert members == []
    eq.declare_glyphs()
    assert Mobject.submobjects.fget(v) is members
    assert [type(m._real) for m in members] == [TexGlyph, TexGlyph]



# -- paint of an undeclared typeset alone (`family=False`) under `.animate` ---------------------
# Manim CE 0.20.1: the parent of a typeset has no points, so `eq.animate.set_fill(RED,
# family=False)` draws nothing and leaves every glyph as it was; the parent's own paint
# becomes red. As the direct call (V6's `_own_paint`), the edit declares nothing: the end
# value goes to the typeset's own record, and the view reads that record.

OWN = {
    "set_fill": (lambda a: a.set_fill(RED, family=False), {"fill_color": RED}),
    "set_fill opacity": (lambda a: a.set_fill(opacity=0.3, family=False), {"fill_opacity": 0.3}),
    "set_stroke": (lambda a: a.set_stroke(BLUE, 3, family=False), {"stroke_color": BLUE, "stroke_width": 3.0}),
    "set_color": (lambda a: a.set_color(RED, family=False), {"fill_color": RED, "stroke_color": RED}),
    "set_opacity": (lambda a: a.set_opacity(0.25, family=False), {"fill_opacity": 0.25, "stroke_opacity": 0.25,
                                                                  "background_opacity": 0.25}),
}
OWN_READ = {"fill_color": lambda m: m.get_fill_color(), "fill_opacity": lambda m: m.get_fill_opacity(),
            "stroke_color": lambda m: m.get_stroke_color(), "stroke_width": lambda m: m.get_stroke_width(),
            "stroke_opacity": lambda m: m.get_stroke_opacity(),
            "background_opacity": lambda m: m.get_stroke_opacity(background=True)}
DRAWN = ("fill_color", "fill_opacity", "stroke_color", "stroke_width", "stroke_opacity")
PAINT = (P.FillColor, P.FillOpacity, P.StrokeColor, P.StrokeWidth, P.StrokeOpacity)


@pytest.fixture
def composed():
    """A provider answering an equation and a text alike, recording every structure asked."""
    from palladion.glyphs.tests.test_reveal import Composed

    with using_measure_provider(Composed()) as p:
        yield p


def _typeset(make):
    from palladion.text import Text

    return MathTex("x", "y") if make == "MathTex" else Text("ab")


def _same(a, b) -> bool:
    if isinstance(a, (str, tuple)) or isinstance(b, (str, tuple)) or hasattr(b, "__iter__"):
        return tuple(float(x) for x in _rgb(a)) == tuple(float(x) for x in _rgb(b))
    return float(a) == pytest.approx(float(b))


def _rgb(c) -> tuple:
    from palladion.theme.colors import color

    return tuple(float(v) for v in color(c))


@pytest.mark.parametrize("make", ["MathTex", "Text"])
@pytest.mark.parametrize("edit", list(OWN))
def test_an_animate_paint_of_an_undeclared_typeset_alone_declares_nothing_and_draws_nothing(make, edit,
                                                                                         composed) -> None:
    t = _typeset(make)
    base = {n: t.node.base(n) for n in DRAWN}
    pl = play(t, OWN[edit][0](t.animate))
    assert t._glyphs is None and not composed.asked, "the edit decided the declaration"
    for prop in PAINT:
        assert not pl.model.clips(pl.index(t), prop), f"a clip on the node that draws the glyphs: {prop}"
    assert {n: t.node.base(n) for n in DRAWN} == base, "the glyphs' paint changed"
    for name, want in OWN[edit][1].items():  # the typeset's own reads, as after the direct call
        assert _same(OWN_READ[name](t), want), name


@pytest.mark.parametrize("edit", list(OWN))
def test_an_animate_paint_of_a_typeset_alone_draws_on_no_glyph_another_item_declares(edit, composed) -> None:
    eq = _typeset("MathTex")
    pl = play(eq, OWN[edit][0](eq.animate), FadeIn(eq[0]))
    glyphs = eq.declare_glyphs()
    for h in (eq, *glyphs):
        for prop in PAINT:
            assert not pl.model.clips(pl.index(h), prop), (h, prop)
    for g in glyphs:
        assert _same(g.get_fill_color(), WHITE) and _same(g.get_fill_opacity(), 1.0)
    for name, want in OWN[edit][1].items():  # settled on the equation's node, which draws nothing
        assert _same(OWN_READ[name](eq), want), name


@pytest.mark.parametrize("make", ["MathTex", "Text"])
def test_the_view_reads_the_paint_of_the_typeset_alone(make, composed) -> None:
    t = _typeset(make)
    t.set_fill(RED, opacity=0.4, family=False).set_stroke(BLUE, 3, family=False)
    chain = t.animate
    v = chain._views.view(t)
    assert _same(v.get_fill_color(), RED) and _same(v.get_fill_opacity(), 0.4)
    assert _same(v.get_stroke_color(), BLUE) and _same(v.get_stroke_width(), 3.0)
    chain.fade(0.5, family=False)  # Manim's fade of the parent alone, from the parent's own opacity
    assert _same(v.get_fill_opacity(), 0.2) and _same(t.get_fill_opacity(), 0.2)
    assert t._glyphs is None and not composed.asked


@pytest.mark.parametrize("make", ["MathTex", "Text"])
def test_the_view_reads_its_chains_last_paint_of_the_typeset_alone(make, composed) -> None:
    t = _typeset(make)
    chain = t.animate.set_fill(BLUE).set_fill(RED, family=False)
    assert _same(chain._views.view(t).get_fill_color(), RED)
    t = _typeset(make)
    t.set_fill(RED, family=False)
    chain = t.animate.set_fill(BLUE)  # the whole: the parent's own fill too, as Manim's walk sets it
    assert _same(chain._views.view(t).get_fill_color(), BLUE)
    assert t._glyphs is None and not composed.asked


def test_an_animate_paint_of_a_declared_equation_alone_is_recorded_on_its_node() -> None:
    eq = MathTex("x", "y")
    eq.declare_glyphs()
    pl = play(eq, eq.animate.set_fill(RED, family=False))
    np.testing.assert_allclose(pl.prop(eq, P.FillColor, 30), tuple(RED), atol=1e-6)
    for g in eq.declare_glyphs():
        assert not pl.model.clips(pl.index(g), P.FillColor)


def _holds_a_captured_read(value) -> bool:
    from palladion import expr as X
    from palladion.mobject.values import fold, is_expr

    for v in (value if isinstance(value, (tuple, list)) else (value,)):
        v = fold(v)
        if is_expr(v) and any(leaf.op == fb.ExprOp.Read and getattr(leaf.owner, "captured", False)
                              for leaf in X.leaves(v)):
            return True
    return False


@pytest.mark.parametrize("edit", ["fade", "fade and a number"])
def test_the_typesets_own_record_holds_only_what_a_base_can_hold(edit, composed) -> None:
    """A paint of the typeset alone computed from its own paint (`fade`) reads it as a
    number: the record a declaration settles on its node as base holds no captured read."""
    eq = _typeset("MathTex")
    chain = eq.animate.fade(0.5, family=False)
    if edit == "fade and a number":
        chain.set_stroke(width=2, family=False)  # a number beside the read: the record keeps it
    pl = play(eq, chain, FadeIn(eq[0]))
    assert eq.glyphs_declared
    for name in DRAWN:
        assert not _holds_a_captured_read(eq.node.base(name)), name
    if edit == "fade and a number":
        assert _same(eq.get_stroke_width(), 2.0)
    for g in eq.declare_glyphs():
        assert not pl.model.clips(pl.index(g), P.FillOpacity)


def test_a_paint_of_the_whole_after_the_typesets_own_paint_is_what_a_later_chain_reads(composed) -> None:
    """Manim: a paint of the whole sets the parent too, so the parent's own width set
    alone before it is gone: `scale(2, scale_stroke=True)` after `set_stroke(width=4)`
    doubles 4, not the 1 set on the typeset alone."""
    eq = _typeset("MathTex")
    eq.set_stroke(width=1, family=False)
    pl = play(eq, eq.animate.set_stroke(width=4), eq.animate.scale(2, scale_stroke=True))
    assert not eq.glyphs_declared
    pl.by_node = {pl.index(eq): eq}  # the scale reads the width the node has when it starts
    assert pl.prop(eq, P.StrokeWidth, 60)[0] == pytest.approx(8 * STROKE_WIDTH_UNIT)


def test_the_typesets_own_paint_is_what_a_chain_reads_with_no_paint_of_the_whole_before_it(composed) -> None:
    """Manim: `scale(2, scale_stroke=True)` sets the family's width from the parent's own."""
    eq = _typeset("MathTex")
    eq.set_stroke(width=1, family=False)
    pl = play(eq, eq.animate.scale(2, scale_stroke=True))
    assert pl.prop(eq, P.StrokeWidth, 30)[0] == pytest.approx(2 * STROKE_WIDTH_UNIT)


def test_a_chain_that_read_the_typesets_own_paint_before_a_paint_of_the_whole_it_follows_is_refused(
        composed) -> None:
    """Written in the other order, the chain read the record before the paint of the whole
    that plays first: the value it read is not the one Manim's parent holds then."""
    eq = _typeset("MathTex")
    eq.set_stroke(width=1, family=False)
    scaled = eq.animate.scale(2, scale_stroke=True)
    widened = eq.animate.set_stroke(width=4)
    with pytest.raises(NotImplementedError, match="stroke_width"):
        play(eq, widened, scaled)


def test_a_live_read_of_a_typeset_is_the_engines_not_its_own_record(composed) -> None:
    eq = _typeset("MathTex")
    eq.set_fill(opacity=0.3, family=False)
    from palladion.mobject.values import is_expr

    assert is_expr(eq.live.get_fill_opacity())


@pytest.mark.parametrize("read", ["get_fill_opacity", "get_fill_opacities"])
def test_a_paint_of_the_typeset_alone_that_reads_the_start_is_refused(read, composed) -> None:
    """The typeset's own record is a base once its glyphs are declared: a value read at a
    clip's start (one opacity, or the plural getter's one-element array) cannot be held."""
    eq = _typeset("MathTex")
    with pytest.raises(NotImplementedError, match="fill_opacity"):
        eq.animate.set_fill(opacity=getattr(M.at_start(eq), read)(), family=False)


def test_a_fade_of_the_typeset_alone_is_held_and_read_by_a_later_chain(composed) -> None:
    """Manim: the parent alone faded to 0.5, then the whole set to the parent's opacity:
    every glyph at 0.5."""
    eq = _typeset("MathTex")
    faded = eq.animate.fade(0.5, family=False)
    matched = eq.animate.set_fill(opacity=eq.get_fill_opacity())
    pl = play(eq, faded, matched)
    assert pl.prop(eq, P.FillOpacity, 60) == pytest.approx((0.5,))


def test_a_read_of_the_typesets_own_paint_a_chain_of_the_whole_cleared_and_plays_after_is_refused(
        composed) -> None:
    """The chain of the whole, written first, cleared the width set alone; played after the
    chain that reads it, the parent's width there is still the one set alone."""
    eq = _typeset("MathTex")
    eq.set_stroke(width=1, family=False)
    widened = eq.animate.set_stroke(width=4)
    scaled = eq.animate.scale(2, scale_stroke=True)
    with pytest.raises(NotImplementedError, match="stroke_width"):
        play(eq, scaled, widened)


def test_a_paint_of_the_typeset_alone_from_its_own_paint_a_chain_of_the_whole_cleared_is_refused(composed) -> None:
    eq = _typeset("MathTex")
    eq.set_fill(opacity=0.4, family=False)
    eq.animate.set_fill(opacity=1.0)
    with pytest.raises(NotImplementedError, match="fill_opacity"):
        eq.animate.fade(0.5, family=False)


def test_a_paint_of_the_typeset_alone_from_a_paint_of_the_whole_before_it_is_refused(composed) -> None:
    """The parent's opacity when the fade starts is what the whole was painted with, a value
    of the start that its record cannot hold."""
    eq = _typeset("MathTex")
    with pytest.raises(NotImplementedError, match="fill_opacity") as refused:
        play(eq, eq.animate.set_fill(opacity=0.4), eq.animate.fade(0.5, family=False))
    assert str(refused.value).endswith(REMEDY["fill_opacity"])
    assert "Play" not in str(refused.value) and "Write" not in str(refused.value)  # they already play in order
    eq = _typeset("MathTex")  # the remedy, as written
    whole = eq.animate.set_fill(opacity=0.4)
    pl = play(eq, whole, eq.animate.set_fill(opacity=0.4, family=False).fade(0.5, family=False))
    assert not eq.glyphs_declared and _same(eq.get_fill_opacity(), 0.2)
    assert pl.prop(eq, P.FillOpacity, 60) == pytest.approx((0.4,))


@pytest.mark.parametrize("order", ["width chain first", "scale first"])
def test_a_cleared_paint_read_after_the_glyphs_are_declared_is_checked_against_the_order(order, composed) -> None:
    """The width set alone, cleared by a chain of the whole written first; the glyphs then
    declared; a chain that reads the width written after. Played after the width chain it
    reads 4 (each glyph ends at 8); played before, the parent still holds the width set
    alone, which it did not read: refused."""
    eq = _typeset("MathTex")
    eq.set_stroke(width=1, family=False)
    widened = eq.animate.set_stroke(width=4)
    glyphs = eq.declare_glyphs()
    scaled = eq.animate.scale(2, scale_stroke=True)
    if order == "scale first":
        with pytest.raises(NotImplementedError, match="stroke_width"):
            play(eq, scaled, widened)
        return
    pl = play(eq, widened, scaled)
    pl.by_node = {pl.index(h): h for h in (eq, *glyphs)}
    for g in glyphs:
        assert pl.prop(g, P.StrokeWidth, 60)[0] == pytest.approx(8 * STROKE_WIDTH_UNIT)


def test_a_paint_of_the_typeset_alone_read_from_a_value_that_varies_is_refused(composed) -> None:
    """Its own record is kept as plain numbers: a fade of it alone from an opacity a
    tracker drives would keep half the tracker."""
    eq = _typeset("MathTex")
    k = M.ValueTracker(0.5)
    eq.set_fill(opacity=k.get_value())
    with pytest.raises(NotImplementedError, match="fill_opacity"):
        eq.animate.fade(0.5, family=False)


@pytest.mark.parametrize("darkness", ["a live read of itself", "a parameter"])
def test_a_paint_of_the_typeset_alone_to_a_value_that_varies_is_refused(darkness, composed) -> None:
    from palladion import expr as X

    eq = _typeset("MathTex")
    d = eq.live.get_fill_opacity() if darkness == "a live read of itself" else X.param(0)
    with pytest.raises(NotImplementedError, match="fill_opacity"):
        eq.animate.fade(d, family=False)


def test_a_colour_of_the_typeset_alone_given_as_a_generator_is_its_own(composed) -> None:
    eq = _typeset("MathTex")
    eq.animate.set_fill((i / 2 for i in range(3)), family=False)
    assert _rgb(eq.get_fill_color()) == (0.0, 0.5, 1.0)


# -- each refusal of a typeset's own paint, and its remedy as the message words it -------------------
# The refusal's scene, the remedy's exact words, and each scene the remedy makes of it, which builds.
REMEDY = {name: f"Set its {name} in this chain first, as `.{call}<a number>, family=False)` before the call that "
                "reads it" for name, call in (("fill_opacity", "set_fill(opacity="),
                                              ("stroke_width", "set_stroke(width="))}
REMEDY["opacities"] = ("Set its fill_opacity and stroke_opacity in this chain first, as `.set_opacity(<a number>, "
                       "family=False)` before the call that reads them")
SET_AS_NUMBER = "Set it as `.set_fill(opacity=<a number>, family=False)` instead"
PASS_THE_VALUE = ("Pass the chain the value itself instead of reading it from <MathTex> (for `match_color(x)`, "
                  "`set_color(<a colour>)`; for `match_style(x)`, the style's values)")


def _refusal_scene(case):
    """`(handles, timeline)` for each refused case; the chains are written in this order."""
    from palladion import expr as X
    from palladion.core import FROM_CURRENT

    eq = _typeset("MathTex")
    if case in ("captured value", "live value", "parameter", "FROM_CURRENT"):
        if case == "captured value":
            chain = eq.animate.set_fill(opacity=M.at_start(eq).get_fill_opacities(), family=False)
        elif case == "FROM_CURRENT":
            chain = eq.animate.set_fill(opacity=FROM_CURRENT, family=False)
        else:
            chain = eq.animate.fade(eq.live.get_fill_opacity() if case == "live value" else X.param(0), family=False)
        return [eq], TL.Sequential(chain)
    if case == "varying read":
        k = M.ValueTracker(0.5)
        eq.set_fill(opacity=k.get_value())
        return [eq], TL.Sequential(eq.animate.fade(0.5, family=False))
    if case == "cleared own read":
        eq.set_fill(opacity=0.4, family=False)
        whole = eq.animate.set_fill(opacity=1.0)
        return [eq], TL.Sequential(whole, eq.animate.fade(0.5, family=False))
    if case == "whole before own":
        return [eq], TL.Sequential(eq.animate.set_fill(opacity=0.4), eq.animate.fade(0.5, family=False))
    if case == "opacities whole before own":
        return [eq], TL.Sequential(eq.animate.set_opacity(0.4), eq.animate.fade(0.5, family=False))
    if case == "argument read":
        shape = M.VMobject().set_points_as_corners([[0, 0, 0], [1, 0, 0], [1, 1, 0]])
        eq.set_fill(RED, opacity=1, family=False)
        matched = shape.animate.match_color(eq)
        return [eq, shape], TL.Sequential(eq.animate.set_fill(BLUE), matched)
    eq.set_stroke(width=1, family=False)
    if case in ("record read, whole first", "record read, whole beside"):
        scaled, widened = eq.animate.scale(2, scale_stroke=True), eq.animate.set_stroke(width=4)
        return [eq], (TL.Sequential(widened, scaled) if case.endswith("first") else TL.Parallel(widened, scaled))
    if case == "cleared read, two wholes after":
        a, b = eq.animate.set_stroke(width=4), eq.animate.set_stroke(width=3)
        return [eq], TL.Sequential(eq.animate.scale(2, scale_stroke=True), b, a)
    widened, scaled = eq.animate.set_stroke(width=4), eq.animate.scale(2, scale_stroke=True)
    return [eq], (TL.Sequential(scaled, widened) if case.endswith("after") else TL.Parallel(scaled, widened))


REFUSED = {  # case -> (refused when, the remedy's words, its scenes)
    "captured value": ("called", SET_AS_NUMBER, ["set as a number"]),
    "live value": ("called", SET_AS_NUMBER, ["set as a number"]),
    "parameter": ("called", SET_AS_NUMBER, ["set as a number"]),
    "FROM_CURRENT": ("called", SET_AS_NUMBER, ["set as a number"]),
    "varying read": ("called", REMEDY["opacities"], ["opacities set in the chain"]),
    "cleared own read": ("called", REMEDY["opacities"], ["opacities set in the chain"]),
    "whole before own": ("compiled", REMEDY["fill_opacity"], ["opacity set in the chain"]),
    "opacities whole before own": ("compiled", REMEDY["opacities"], ["opacities set in the chain"]),
    "argument read": ("compiled", PASS_THE_VALUE, ["the value passed"]),
    "record read, whole first": ("compiled", REMEDY["stroke_width"], ["width set in the chain"]),
    "record read, whole beside": ("compiled", "Play this chain before the `.animate` chain at ", ["played first"]),
    "cleared read, whole after": ("compiled", REMEDY["stroke_width"], ["width set in the chain"]),
    "cleared read, two wholes after": ("compiled", REMEDY["stroke_width"], ["width set in the chain"]),
    "cleared read, whole beside": ("compiled", "Play the `.animate` chain at ", ["whole played first"]),
}


def _remedy_scene(case, remedy):
    """`(handles, timeline, own)`: the scene of `case` with `remedy` applied as the message
    words it, and the equation's own paint once it is written (`own`, name -> value)."""
    eq = _typeset("MathTex")
    if remedy == "set as a number":
        return [eq], TL.Sequential(eq.animate.set_fill(opacity=0.5, family=False)), {"fill_opacity": 0.5}
    if remedy == "the value passed":
        shape = M.VMobject().set_points_as_corners([[0, 0, 0], [1, 0, 0], [1, 1, 0]])
        eq.set_fill(RED, opacity=1, family=False)
        matched = shape.animate.set_color(BLUE)  # the colour the equation has when the match would start
        return [eq, shape], TL.Sequential(eq.animate.set_fill(BLUE), matched), {}
    if remedy.startswith("opacit"):
        def own():  # the remedy as written: set before the fade that reads
            if remedy == "opacities set in the chain":
                return eq.animate.set_opacity(0.5, family=False).fade(0.5, family=False)
            return eq.animate.set_fill(opacity=0.5, family=False).fade(0.5, family=False)

        if case == "varying read":
            k = M.ValueTracker(0.5)
            eq.set_fill(opacity=k.get_value())  # installed first, as the refused scene has it
            return [eq], TL.Sequential(own()), {"fill_opacity": 0.25}
        if case == "cleared own read":
            eq.set_fill(opacity=0.4, family=False)
            whole = eq.animate.set_fill(opacity=1.0)
            return [eq], TL.Sequential(whole, own()), {"fill_opacity": 0.25}
        whole = eq.animate.set_opacity(0.4) if case.startswith("opacities") else eq.animate.set_fill(opacity=0.4)
        return [eq], TL.Sequential(whole, own()), {"fill_opacity": 0.25}
    eq.set_stroke(width=1, family=False)
    if case.startswith("record read"):
        if remedy == "played first":  # the same chains, written as before, this one played first
            scaled, widened = eq.animate.scale(2, scale_stroke=True), eq.animate.set_stroke(width=4)
            return [eq], TL.Sequential(scaled, widened), {}
        scaled = eq.animate.set_stroke(width=4, family=False).scale(2, scale_stroke=True)
        return [eq], TL.Sequential(eq.animate.set_stroke(width=4), scaled), {}
    if remedy == "whole played first":
        widened, scaled = eq.animate.set_stroke(width=4), eq.animate.scale(2, scale_stroke=True)
        return [eq], TL.Sequential(widened, scaled), {}
    if case == "cleared read, two wholes after":
        a, b = eq.animate.set_stroke(width=4), eq.animate.set_stroke(width=3)
        scaled = eq.animate.set_stroke(width=1, family=False).scale(2, scale_stroke=True)
        return [eq], TL.Sequential(scaled, b, a), {}
    widened = eq.animate.set_stroke(width=4)
    scaled = eq.animate.set_stroke(width=1, family=False).scale(2, scale_stroke=True)
    return [eq], TL.Sequential(scaled, widened), {}


def _scene(handles, timeline):
    s = TL.Scene(fps=30)
    s.add(*handles)
    s.timeline = timeline
    return s


@pytest.mark.parametrize("case", list(REFUSED))
def test_an_own_paint_refusal_names_its_remedy(case, composed) -> None:
    when, words, _ = REFUSED[case]
    if when == "called":
        with pytest.raises(NotImplementedError) as refused:
            _refusal_scene(case)
    else:
        handles, timeline = _refusal_scene(case)
        with pytest.raises(NotImplementedError) as refused:
            _scene(handles, timeline).to_wire()
    message = str(refused.value)
    assert (message.endswith(words) if words.startswith("Set") else words in message), message
    if words.startswith("Set"):
        assert "Play" not in message and "Write" not in message, "an order remedy where none applies"
    if "beside" in case:  # a value set in the chain leaves the two chains' clips unordered
        assert "in this chain first" not in message


@pytest.mark.parametrize("case,remedy", [(c, r) for c, (_, _, rs) in REFUSED.items() for r in rs])
def test_an_own_paint_refusal_remedy_as_written_builds(case, remedy, composed) -> None:
    handles, timeline, own = _remedy_scene(case, remedy)
    assert _scene(handles, timeline).to_wire()
    eq = handles[0]
    assert not eq.glyphs_declared and not composed.asked
    for name, want in own.items():  # the parent keeps what the remedy set
        assert _same(OWN_READ[name](eq), want), name


def test_the_package_of_a_paint_of_the_typeset_alone_builds(tmp_path, built) -> None:
    """The package is valid as the daemon builds it (typesetting the equation and binding
    its glyphs) with the typeset's own record settled on its node as base when another
    item declares the glyphs."""
    from palladion import runner
    from palladion.glyphs.structure import TypesetToolProvider

    _, tool = built
    with using_measure_provider(TypesetToolProvider(tool)):
        eq = MathTex("x", "y")
        s = TL.Scene(fps=30)
        s.add(eq)
        s.timeline = TL.Sequential(eq.animate.fade(0.5, family=False).set_stroke(width=2, family=False),
                                   eq.animate.set_fill(opacity=eq.get_fill_opacity()), FadeIn(eq[0]))
        assert runner.run(s, ["--build", "--out", str(tmp_path / "out")],
                          script=tmp_path / "own_paint.py") == runner.EXIT_OK
    # settled: the width set alone (the opacity set alone, the whole's paint after it cleared)
    assert eq.glyphs_declared and _same(eq.get_stroke_width(), 2.0)


def test_the_own_paint_refusal_remedies_build_through_the_daemon(tmp_path, built) -> None:
    """Each remedy as written, built by the daemon (typesetting each equation)."""
    from palladion import runner
    from palladion.glyphs.structure import TypesetToolProvider

    _, tool = built
    for i, (case, remedy) in enumerate((c, r) for c, (_, _, rs) in REFUSED.items() for r in rs):
        with using_measure_provider(TypesetToolProvider(tool)):
            handles, timeline, _ = _remedy_scene(case, remedy)
            got = runner.run(_scene(handles, timeline), ["--build", "--out", str(tmp_path / f"out{i}")],
                             script=tmp_path / f"remedy{i}.py")
        assert got == runner.EXIT_OK, (case, remedy)


def test_a_real_number_of_any_kind_is_an_own_paint() -> None:
    """The record holds real numbers, a `Fraction` among them, as the direct call does."""
    from fractions import Fraction

    eq = _typeset("MathTex")
    s = TL.Scene(fps=30)
    s.add(eq)
    s.timeline = TL.Sequential(eq.animate.set_stroke(width=Fraction(3, 2), family=False))
    s.to_wire()
    assert eq._glyphs is None

"""A part introduced without its whole lands at its place (C3 V6 on AD9).

A part of an equation, a letter or selection of a text, a selection of several glyphs
or a number's digit, put on the timeline while its whole is not otherwise on the scene,
is drawn under the whole's node, which the scene emits as the glyphs' parent. The
whole's placement (its centring on its ink box, or its uncentring in a layout container)
and its checks are its hand-over's, which the scene's downward reach from the part does
not call: the scene's hand-over hands over every emitted owner up the chain of what it
reaches, outermost first, once each (V3's rule).

The layer: the SDK's hand-over (the scene's compile to the wire), with the composed
providers of the tex and text tests; each case is compared with a still scene of the
whole. `test_place_built.py` checks the draws palladiond builds."""

from __future__ import annotations

import numpy as np
import pytest

from palladion import DecimalNumber, FadeIn, Flex, Indicate, MathTex, Rectangle, Text, ValueTracker, Write
from palladion.core.properties import P
from palladion.expr import Expr
from palladion.mobject.embed import InWorld
from palladion.mobject.typeset import using_measure_provider
from palladion.tex.tests.conftest import FakeStructures
from palladion.text.tests.conftest import letters
from palladion.text.tests.test_wrapped import Laid
from palladion.timeline import Scene, Sequential, Wait


class Provider(FakeStructures):
    """The fake equation structures, `letters` for a text; counts the ink boxes asked."""

    def __init__(self):
        super().__init__()
        self.inks: list[str] = []

    def _get(self, request):
        if request.kind == "text":
            key = ("text", request.source)
            if key not in self.structures:
                self.structures[key] = letters(request.source)
            return self.structures[key]
        return super()._get(request)

    def ink_box(self, request):
        self.inks.append(request.source)
        return super().ink_box(request)


@pytest.fixture
def provider():
    with using_measure_provider(Provider()) as p:
        yield p


def eq():
    return MathTex("a^2", "+", "b^2")


# (whole, what of it goes on screen): each kind of part
KINDS = {
    "part": (eq, lambda w: w[0]),
    "glyph": (eq, lambda w: w[2][0]),
    "select_tex": (eq, lambda w: w.select_tex("b^2")),
    "slice of parts": (eq, lambda w: w[0:2]),
    "letter": (lambda: Text("Hello"), lambda w: w[0]),
    "slice of letters": (lambda: Text("Hello"), lambda w: w[1:3]),
    "chars": (lambda: Text("Hello"), lambda w: w.chars),
    "digit": (lambda: DecimalNumber(3.14), lambda w: w[0]),
    "digit glyph": (lambda: DecimalNumber(3.14), lambda w: w[2][0]),
}
ANIMATIONS = {"FadeIn": FadeIn, "Write": Write}


def _t(whole) -> np.ndarray:
    return np.array([float(v) for v in whole.node.translation])


def _placed(make, *, contained: bool):
    """A whole made and, when `contained`, read (so centred) and then laid out by a Flex:
    the layout's uncentring is then pending until the hand-over. Returns (whole, flex)."""
    whole = make()
    if not contained:
        return whole, None
    whole.get_center()
    return whole, Flex(whole)


def _still(make, *, contained: bool) -> np.ndarray:
    whole, flex = _placed(make, contained=contained)
    s = Scene(fps=30)
    s.add(flex if contained else whole)
    s.timeline = Sequential(Wait(0.5))
    s.to_wire()
    return _t(whole)


def _state(whole, provider, scene) -> dict:
    """What the hand-over may not change of the whole but its placement."""
    node = whole.node
    return {"props": {k: repr(v) for k, v in node.stated_properties().items() if k != "translation"},
            "visible": repr(node.visible), "clips": len(node.clips()),
            "glyphs": None if whole._glyphs is None else [id(g) for g in whole._glyphs],
            "glyph nodes": [id(c) for c in node.children],
            "asked": list(provider.asked)}


@pytest.mark.parametrize("contained", [False, True], ids=["free", "in a Flex"])
@pytest.mark.parametrize("anim", ANIMATIONS, ids=list(ANIMATIONS))
@pytest.mark.parametrize("kind", KINDS, ids=list(KINDS))
def test_a_part_alone_is_handed_over_with_its_whole_settled_and_nothing_else_of_it_changed(
        provider, kind, anim, contained) -> None:
    make, pick = KINDS[kind]
    want = _still(make, contained=contained)
    whole, _ = _placed(make, contained=contained)
    part = pick(whole)
    part.family_members_with_points()  # what the part declares, declared before the scene
    s = Scene(fps=30)
    s.timeline = Sequential(ANIMATIONS[anim](part), Wait(0.5))
    provider.asked.clear()
    before = _state(whole, provider, s)
    s.to_wire()
    assert np.allclose(_t(whole), want, atol=1e-12), (_t(whole), want)
    # nothing else of the whole: not shown, nothing declared, no structure asked; nor is
    # it one of the scene's handles or the root's children
    assert _state(whole, provider, s) == before
    assert not any(h is whole for h in s._handles)
    assert not any(c is whole.node for c in s.root.children)


def test_a_whole_inside_another_owner_is_settled_through_its_part(provider) -> None:
    """The owner chain: the equation between the part and an in-world owner is settled
    as in a still scene of the owner."""
    held = eq()
    s = Scene(fps=30)
    s.add(InWorld(held))
    s.timeline = Sequential(Wait(0.5))
    s.to_wire()
    whole = eq()
    InWorld(whole)
    s = Scene(fps=30)
    s.timeline = Sequential(FadeIn(whole[0]), Wait(0.5))
    s.to_wire()
    assert np.allclose(_t(whole), _t(held), atol=1e-12), (_t(whole), _t(held))


def _source_changed():
    w = eq()
    w[0].submobjects  # its glyphs declared
    w.node.source = "x+y"
    return w, w, lambda: w[0]


def _foreign_glyph():
    from palladion.core import Glyph

    w = eq()
    w[0].submobjects
    w.node.add(Glyph((0, 1), 0))
    return w, w, lambda: w[0]


def _read_in_panel(letter: int):
    def make():
        t = Text("hello world", key="t")
        t[0].get_center()  # no width reaches it yet
        return t, Flex(t, Rectangle(), width=3.0, key="panel"), lambda: t[letter]
    return make


# (provider, a whole in a bad state: (whole, what holds it, its part)); what the
# scene with the holder on it gives: its refusal, or None when it builds
BAD = {
    "source changed behind the handle": (Provider, _source_changed, "source was changed behind its handle"),
    "a letter read where a width reaches (t[0])": (Laid, _read_in_panel(0), "reaches the text by the hand-over"),
    "a letter read where a width reaches (t[1])": (Laid, _read_in_panel(1), "reaches the text by the hand-over"),
}


def _outcome(scene, whole):
    try:
        scene.to_wire()
    except ValueError as e:
        return "refused", str(e)
    return "built", [type(c).__name__ for c in whole.node.children]


@pytest.mark.parametrize("case", BAD, ids=list(BAD))
def test_a_part_alone_meets_what_its_whole_meets_on_the_scene(case) -> None:
    """A whole in a state its hand-over checks (`_check_source`, its glyphs' membership,
    a text's width-reach refusal) gives the same when only a part of it is on the scene,
    its node emitted all the same: the same refusal, or the same emitted children. The
    holder (the whole, or a Flex panel giving a text a width) is never added in the
    second scene."""
    provider, make, says = BAD[case]
    with using_measure_provider(provider()):
        whole, holder, part = make()
        s = Scene(fps=30)
        s.add(holder)
        s.timeline = Sequential(FadeIn(part()), Wait(0.5))
        on_scene = _outcome(s, whole)
        whole, _, part = make()
        s = Scene(fps=30)
        s.timeline = Sequential(FadeIn(part()), Wait(0.5))
        alone = _outcome(s, whole)
    if says is None:
        assert on_scene[0] == "built", on_scene
    else:
        assert on_scene[0] == "refused" and says in on_scene[1], on_scene
    assert alone == on_scene


def test_a_foreign_glyph_node_builds_with_its_whole_on_the_scene_and_is_refused_through_a_part() -> None:
    """A recorded difference (C3's ruling): a Glyph node put on the whole's node behind its
    handle, which the authoring surface does not produce. With the whole on the scene the
    scene's settlement of its members drops the node and the build goes through; a whole
    reached only through a part is handed over unsettled, so its membership check refuses,
    loudly, naming the node, rather than drawing anything wrong."""
    with using_measure_provider(Provider()):
        whole, _, part = _foreign_glyph()
        s = Scene(fps=30)
        s.add(whole)
        s.timeline = Sequential(FadeIn(part()), Wait(0.5))
        on_scene = _outcome(s, whole)
        whole, _, part = _foreign_glyph()
        s = Scene(fps=30)
        s.timeline = Sequential(FadeIn(part()), Wait(0.5))
        alone = _outcome(s, whole)
    assert on_scene == ("built", ["Glyph"] * len(whole._glyphs)), on_scene  # its own glyphs, the node dropped
    assert alone[0] == "refused" and "its node holds a Glyph that is not one of its own items" in alone[1], alone


@pytest.mark.parametrize("contained", [False, True], ids=["free", "in a Flex"])
@pytest.mark.parametrize("part_first", [False, True], ids=["whole first", "part first"])
def test_a_whole_on_the_timeline_with_its_part_is_settled_once(provider, part_first, contained) -> None:
    """The whole's hand-over runs for it and again for its part: the second does nothing
    (no second centring, no drift), in either order of the two on the timeline."""
    want = _still(eq, contained=contained)
    whole, _ = _placed(eq, contained=contained)
    plays = [FadeIn(whole), Indicate(whole[0])]
    s = Scene(fps=30)
    s.timeline = Sequential(*(plays[::-1] if part_first else plays), Wait(0.5))
    s.to_wire()
    assert np.allclose(_t(whole), want, atol=1e-12), (_t(whole), want)
    s.to_wire()  # a second compile hands over again
    assert np.allclose(_t(whole), want, atol=1e-12), (_t(whole), want)


@pytest.mark.parametrize("anim", ANIMATIONS, ids=list(ANIMATIONS))
def test_a_part_of_a_whole_in_a_layout_container_draws_at_its_slot_not_the_ink_centre(provider, anim) -> None:
    """The whole was read (so centred) before a Flex took it: its hand-over through the
    part takes the centring off, as the still scene of the Flex does, so the part draws
    at its slot."""
    centred = _still(eq, contained=False)
    slot = _still(eq, contained=True)
    assert not np.allclose(centred, slot)
    whole, _ = _placed(eq, contained=True)
    s = Scene(fps=30)
    s.timeline = Sequential(ANIMATIONS[anim](whole[0]), Wait(0.5))
    s.to_wire()
    assert np.allclose(_t(whole), slot, atol=1e-12), (_t(whole), slot, centred)
    assert "_correction" not in whole.__dict__  # uncentred, not centred again


def _number_state(d, provider) -> dict:
    return {"translation": tuple(_t(d)), "centring": repr(d.__dict__.get("_correction", "pending")),
            "glyphs": [g.index for g in d._glyphs or ()], "asked": list(provider.asked),
            "inks": list(provider.inks), "children": len(d.node.children)}


@pytest.mark.parametrize("contained", [False, True], ids=["free", "in a Flex"])
def test_a_glyph_replaced_by_set_value_is_refused_and_its_number_left_as_a_still_scene_leaves_it(
        provider, contained) -> None:
    """A glyph the number's `set_value` replaced is refused at the hand-over. Its number,
    handed over first as its owner, keeps no trace of it but its placement, as when the
    number is on the scene: nothing measured or declared beyond that. (A part it replaced
    is refused sooner, when the animation takes it.)"""
    def made():
        d, flex = _placed(lambda: DecimalNumber(3.14), contained=contained)
        old = d[0][0]
        d.set_value(2.5)
        return d, flex, old

    d, flex, _ = made()
    s = Scene(fps=30)
    s.add(flex if contained else d)
    s.timeline = Sequential(Wait(0.5))
    provider.asked.clear(), provider.inks.clear()
    s.to_wire()
    want = _number_state(d, provider)

    d, _, old = made()
    s = Scene(fps=30)
    s.timeline = Sequential(FadeIn(old), Wait(0.5))
    provider.asked.clear(), provider.inks.clear()
    with pytest.raises(ValueError, match="replaced when its .*value was set"):
        s.to_wire()
    assert _number_state(d, provider) == want


def _build(scene):
    try:
        return "built", scene.to_wire()
    except ValueError as e:
        return "refused", str(e)


SECOND = {
    "a part faded in alone": (Provider, lambda: (lambda w: (w, w[0]))(eq())),
    "a part faded in alone, its whole in a Flex not added": (
        Provider, lambda: (lambda wf: (wf[0], wf[0][0]))(_placed(eq, contained=True))),
    "a letter read where a width reaches (t[1])": (Laid, lambda: (lambda m: (m[0], m[2]()))(_read_in_panel(1)())),
}


@pytest.mark.parametrize("case", SECOND, ids=list(SECOND))
def test_the_same_scene_built_twice_gives_the_same_build(case) -> None:
    """A scene object built a second time gives what its first build gave: the same bytes
    where it builds, the same refusal where it refuses. The hand-over of a whole reached
    through a part (and of a panel above it) is settled once, and what a build leaves for
    the next one (a layout's declared poses) does not change the second."""
    provider, make = SECOND[case]
    with using_measure_provider(provider()):
        _, part = make()
        s = Scene(fps=30)
        s.timeline = Sequential(FadeIn(part), Wait(0.5))
        first, second = _build(s), _build(s)
    assert second == first, (case, first[0], second[0])


@pytest.mark.parametrize("make", [eq, lambda: Text("one two"), lambda: DecimalNumber(3.14), lambda: MathTex("a^2").add(Rectangle())],
                         ids=["equation", "text", "number", "with a shape"])
@pytest.mark.parametrize("put", [
    lambda e: None, lambda e: e.scale(2).shift((1.0, -0.0, 0.5)), lambda e: e.shift((ValueTracker(1.0).get_value(), 2.0, 0.0)),
    lambda e: e.submobjects[0].shift((ValueTracker(1.0).get_value(), 2.0, 0.0)), lambda e: e.rotate(np.pi / 2), Flex, InWorld,
], ids=["made", "scaled", "follows", "a part follows", "turned", "laid out", "in an owner"])
def test_a_wholes_glyphs_are_read_as_each_alone(provider, make, put) -> None:
    """A read of the whole maps them by one transform, what `_member_groups` maps any one by."""
    whole = make()
    whole.declare_glyphs()
    held = put(whole)  # an owner lives while it is held  # noqa: F841
    glyphs = whole._in_order()
    got = whole._point_groups(True)[:sum(bool(g._ink_groups(True)) for g in glyphs)]
    want = [m for g in glyphs for m in whole._member_groups(g, g._ink_groups(True))]
    assert len(got) == len(want) > 1
    for (a, at), (b, there) in zip(got, want, strict=True):
        assert [v if isinstance(v, Expr) else float(v).hex() for v in a.reshape(-1).tolist()] == \
            [v if isinstance(v, Expr) else float(v).hex() for v in b.reshape(-1).tolist()]
        assert all(x is y for x, y in zip(at, there, strict=True))


def test_a_class_that_draws_its_glyphs_elsewhere_is_asked(provider) -> None:
    class Moved(MathTex):
        def _members_frame(self):
            frame = super()._members_frame()
            frame.t = [t + 1.0 for t in frame.t]
            return frame

    assert np.allclose(Moved("a^2").get_center(), MathTex("a^2").get_center())  # undeclared: one box
    moved, plain = Moved("a^2"), MathTex("a^2")
    moved.declare_glyphs(), plain.declare_glyphs()
    assert np.allclose(moved.get_center(), plain.get_center() + 1.0)
    assert np.allclose(moved.submobjects[0].get_center(), plain.submobjects[0].get_center() + 1.0)

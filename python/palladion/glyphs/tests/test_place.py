"""A part introduced without its whole lands at its place (C3 V6 on AD9).

A part of an equation, a letter or selection of a text, a selection of several glyphs
or a number's digit, put on the timeline while its whole is not otherwise on the scene,
is drawn under the whole's node, which the scene emits as the glyphs' parent. The
whole's placement (its centring on its ink box, or its uncentring in a layout container)
is settled by the whole's hand-over, which the scene's downward reach from the part
never calls: the part's own hand-over settles it (`glyphs.parts.settle_whole`).

The layer: the SDK's hand-over (the scene's compile to the wire), with the composed
providers of the tex and text tests; each case is compared with a still scene of the
whole. `test_place_built.py` checks the draws palladiond builds."""

from __future__ import annotations

import numpy as np
import pytest

from palladion import DecimalNumber, FadeIn, Flex, Indicate, MathTex, Text, Write
from palladion.core.properties import P
from palladion.glyphs import parts
from palladion.mobject.typeset import Typeset, using_measure_provider
from palladion.tex.tests.conftest import FakeStructures
from palladion.text.tests.conftest import letters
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
    return {"props": {k: repr(v) for k, v in node._props.items() if k != P.Translation},
            "visible": repr(node.visible), "clips": len(node._clips),
            "glyphs": None if whole._glyphs is None else [g.index for g in whole._glyphs],
            "glyph nodes": [id(c) for c in node.children],
            "asked": list(provider.asked),
            "on the scene": any(h is whole for h in scene._handles),
            "a root child": any(c is node for c in scene.root.children)}


def _part_alone(make, pick, anim, provider, *, contained: bool):
    """The scene with only `pick(whole)` on the timeline, compiled; what the provider was
    asked is counted from the start of the scene alone."""
    whole, _ = _placed(make, contained=contained)
    provider.asked.clear()
    s = Scene(fps=30)
    s.timeline = Sequential(anim(pick(whole)), Wait(0.5))
    s.to_wire()
    return whole, s


@pytest.mark.parametrize("contained", [False, True], ids=["free", "in a Flex"])
@pytest.mark.parametrize("anim", ANIMATIONS, ids=list(ANIMATIONS))
@pytest.mark.parametrize("kind", KINDS, ids=list(KINDS))
def test_a_part_alone_is_handed_over_with_its_whole_settled_and_nothing_else_of_it_changed(
        provider, monkeypatch, kind, anim, contained) -> None:
    make, pick = KINDS[kind]
    want = _still(make, contained=contained)
    whole, s = _part_alone(make, pick, ANIMATIONS[anim], provider, contained=contained)
    assert np.allclose(_t(whole), want, atol=1e-12), (_t(whole), want)
    got = _state(whole, provider, s)
    assert not got["on the scene"] and not got["a root child"]
    # The same scene with the whole left unsettled (as at the base): everything of the
    # whole but its placement is as there, its declaration and the structures asked too.
    with monkeypatch.context() as m:
        m.setattr(parts, "settle_whole", lambda part: None)
        whole0, s0 = _part_alone(make, pick, ANIMATIONS[anim], provider, contained=contained)
        ref = _state(whole0, provider, s0)
    got["glyph nodes"], ref["glyph nodes"] = len(got["glyph nodes"]), len(ref["glyph nodes"])
    assert got == ref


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
    whole, _ = _part_alone(eq, lambda w: w[0], ANIMATIONS[anim], provider, contained=True)
    assert np.allclose(_t(whole), slot, atol=1e-12), (_t(whole), slot, centred)
    assert "_correction" not in whole.__dict__  # uncentred, not centred again


def _number_state(d, provider) -> dict:
    return {"translation": tuple(_t(d)), "centring": repr(d.__dict__.get("_correction", "pending")),
            "glyphs": [id(g) for g in d._glyphs or ()], "asked": list(provider.asked), "inks": list(provider.inks),
            "children": [id(c) for c in d.node.children]}


@pytest.mark.parametrize("contained", [False, True], ids=["free", "in a Flex"])
def test_a_glyph_replaced_by_set_value_is_refused_before_its_number_is_handed_over(provider, monkeypatch,
                                                                                    contained) -> None:
    """The replacement check runs first: a glyph the number's `set_value` replaced is
    refused at the hand-over before the number's placement is settled, and the number
    is left as it was (its placement, nothing measured, nothing declared). A number waives
    its centring (`DecimalNumber` places its glyphs as Manim's constructor does), so its
    hand-over would change none of that: the order is asserted on the call itself. (A part
    it replaced is refused sooner, when the animation takes it.)"""
    d, _ = _placed(lambda: DecimalNumber(3.14), contained=contained)
    old = d[0][0]
    d.set_value(2.5)
    s = Scene(fps=30)
    s.timeline = Sequential(FadeIn(old), Wait(0.5))
    handed: list = []  # the typeset's placement, which every hand-over of it reaches
    real = Typeset._hand_over
    monkeypatch.setattr(Typeset, "_hand_over", lambda self: (handed.append(self), real(self))[1])
    before = _number_state(d, provider)
    with pytest.raises(ValueError, match="replaced when its .*value was set"):
        s.to_wire()
    assert not any(h is d for h in handed)
    assert _number_state(d, provider) == before

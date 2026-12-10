"""A part introduced alone hands its owners over (`scene._emitted`): the compile emits an
owner's node above any member it emits, so the hand-over settles each owner up the chain,
outermost first, as if the whole had been added. A typeset whole centres on its ink box
there; a part whose whole was never added, edited or read was drawn as if that centre
sat at the owner's origin."""

from __future__ import annotations

import numpy as np
import pytest

import palladion.timeline as TL
from palladion.animation import Create, FadeIn, GrowFromCenter, Write
from palladion.mobject import InWorld
from palladion.mobject.typeset import using_measure_provider
from palladion.tex import MathTex, Tex
from palladion.tex.tests.conftest import FakeStructures
from palladion.text import Text
from palladion.text.tests.conftest import Letters
from palladion.theme import RIGHT, UP


def _translation(n) -> np.ndarray:
    return np.asarray(n.translation, dtype=float)


def _built(whole, timeline, *, add_whole: bool):
    s = TL.Scene(fps=30)
    if add_whole:
        s.add(whole)
    s.timeline = timeline
    s.first = s.to_wire()
    return s


CASES = {
    "a MathTex part": (FakeStructures, lambda: MathTex("a^2", "+", "b^2"), lambda w: FadeIn(w[0])),
    "a MathTex glyph": (FakeStructures, lambda: MathTex("a^2", "+", "b^2"), lambda w: FadeIn(w[0][0])),
    "a part shifted in": (FakeStructures, lambda: MathTex("a^2", "+", "b^2"), lambda w: FadeIn(w[1], shift=UP)),
    "a part grown": (FakeStructures, lambda: MathTex("a^2", "+", "b^2"), lambda w: GrowFromCenter(w[2])),
    "a part written": (FakeStructures, lambda: MathTex("a^2", "+", "b^2"), lambda w: Write(w[0])),
    "a part created": (FakeStructures, lambda: MathTex("a^2", "+", "b^2"), lambda w: Create(w[2])),
    "a Tex part": (FakeStructures, lambda: Tex("hello", " world"), lambda w: FadeIn(w[1])),
    "a Text slice": (Letters, lambda: Text("hello world"), lambda w: FadeIn(w[0:5])),
    "a Text's chars": (Letters, lambda: Text("hello world"), lambda w: FadeIn(w.chars)),
}


@pytest.mark.parametrize("case", list(CASES))
def test_a_part_introduced_alone_is_placed_as_with_its_whole_added(case) -> None:
    provider, make, intro = CASES[case]
    with using_measure_provider(provider()):
        alone, added = make(), make()
        _built(alone, TL.Sequential(intro(alone)), add_whole=False)
        _built(added, TL.Sequential(intro(added)), add_whole=True)
        np.testing.assert_allclose(_translation(alone.node), _translation(added.node), rtol=0, atol=1e-12)
        assert np.abs(_translation(added.node)).max() > 1e-3, "the whole centres on its ink box"


def test_the_chain_through_an_in_world_card_is_handed_over() -> None:
    with using_measure_provider(FakeStructures()):
        eqs = []
        for add in (False, True):
            w = InWorld(MathTex("a", "+", "b")).shift(RIGHT)
            eqs.append(w[0])
            _built(w, TL.Sequential(FadeIn(w[0][0])), add_whole=add)
        np.testing.assert_allclose(_translation(eqs[0].node), _translation(eqs[1].node), rtol=0, atol=1e-12)


@pytest.mark.parametrize("order", ["whole first", "part first"])
def test_whole_and_part_on_the_timeline_centre_once(order) -> None:
    with using_measure_provider(FakeStructures()):
        ref = MathTex("a^2", "+", "b^2")
        _built(ref, TL.Sequential(FadeIn(ref)), add_whole=False)
        eq = MathTex("a^2", "+", "b^2")
        items = [FadeIn(eq), FadeIn(eq[0])] if order == "whole first" else [FadeIn(eq[0]), FadeIn(eq)]
        s = _built(eq, TL.Sequential(*items), add_whole=False)
        np.testing.assert_allclose(_translation(eq.node), _translation(ref.node), rtol=0, atol=1e-12)
        assert s.to_wire() == s.first  # a second export changes nothing: no second centring, no drift
        np.testing.assert_allclose(_translation(eq.node), _translation(ref.node), rtol=0, atol=1e-12)


def test_owners_are_handed_over_before_their_members(monkeypatch) -> None:
    order = []
    with using_measure_provider(FakeStructures()):
        w = InWorld(MathTex("a", "+", "b"))
        eq = w[0]
        glyph = eq[0][0]
        for cls in {type(w), type(eq), type(glyph)}:
            real = cls._hand_over
            monkeypatch.setattr(cls, "_hand_over", lambda self, real=real: (order.append(self), real(self))[1])
        _built(w, TL.Sequential(FadeIn(glyph)), add_whole=False)
    first = {}
    for i, h in enumerate(order):
        first.setdefault(id(h), i)
    assert first[id(w)] < first[id(eq)] < first[id(glyph)]


def test_a_text_in_a_panel_not_added_meets_the_hand_overs_guard() -> None:
    """A letter read, then the text laid out in a Flex panel: the panel's width reaching
    the text is refused at the hand-over whether the panel or only a letter is introduced."""
    from palladion.geometry import Rectangle
    from palladion.layout import Flex
    from palladion.text.tests.test_wrapped import Laid

    with using_measure_provider(Laid()):
        for intro in ("panel", "letter"):
            t = Text("hello world", key="t")
            t[0].get_center()
            panel = Flex(t, Rectangle(), width=3.0, key="panel")
            s = TL.Scene(fps=30)
            if intro == "panel":
                s.add(panel)
            else:
                s.timeline = TL.Sequential(FadeIn(t[1]))
            with pytest.raises(ValueError, match=r"a letter of it was read at .*by the hand-over"):
                s.to_wire()


def test_a_replaced_part_raises_and_leaves_only_the_wholes_centring() -> None:
    """A glyph replaced by `set_value` (detached from its number, so no owner chain leads
    back) raises at its own hand-over, and the number is left as it is when it is on the
    scene and the glyph raises: not added to the scene, its glyphs as declared, placed
    alike."""
    from palladion.tex.numbers import DecimalNumber

    with using_measure_provider(FakeStructures()):
        states = []
        for add_whole in (False, True):
            n = DecimalNumber(3.14)
            intro = FadeIn(n[0][0])
            n.set_value(2.71)
            declared = n._glyphs
            s = TL.Scene(fps=30)
            if add_whole:
                s.add(n)
            s.timeline = TL.Sequential(intro)
            with pytest.raises(ValueError, match=r"was replaced when its DecimalNumber's value was set"):
                s.to_wire()
            assert n._glyphs is declared
            if not add_whole:
                assert list(s._handles) == []
            states.append(_translation(n.node))
        np.testing.assert_allclose(states[0], states[1], rtol=0, atol=1e-12)


def test_a_sibling_is_handed_over_where_the_compile_emits_it() -> None:
    """An owner with a node is emitted whole, so a part introduced alone hands its siblings
    over too: a sibling's guard refuses as it does when the owner is added. A node-less
    group is not an owner and emits only what is introduced: its siblings are not reached."""
    from palladion.geometry import Rectangle
    from palladion.layout import Flex
    from palladion.mobject import Group
    from palladion.text.tests.test_wrapped import Laid

    def guarded():
        t = Text("hello world", key="t")
        t[0].get_center()
        return Flex(t, Rectangle(), width=3.0, key="panel")

    refused = r"a letter of it was read at .*by the hand-over"
    with using_measure_provider(Laid()):
        for intro in ("owner", "sibling"):
            other = Text("abc", key="other")
            row = Flex(guarded(), other, key="row")
            s = TL.Scene(fps=30)
            if intro == "owner":
                s.add(row)
            else:
                s.timeline = TL.Sequential(FadeIn(other[0]))
            with pytest.raises(ValueError, match=refused):
                s.to_wire()

        other = Text("abc", key="other")
        group = Group(guarded(), other)
        assert group.node is None
        s = TL.Scene(fps=30)
        s.timeline = TL.Sequential(FadeIn(other[0]))
        s.to_wire()
        s = TL.Scene(fps=30)
        s.add(group)
        with pytest.raises(ValueError, match=refused):
            s.to_wire()


@pytest.mark.parametrize("scene", ["refused", "the width taken off", "the letter read outside the panel"])
def test_an_owner_above_a_handle_only_read_is_handed_over_whole_and_its_refusals_remedy_builds(monkeypatch,
                                                                                                 scene) -> None:
    """A path a move only reads attaches nothing: its card, never added, emits no node.
    The card is still handed over with everything it reaches (the rule does not copy
    what the compile emits), so a Text in it whose letter was read under a panel's width
    refuses the build, naming the Text and the panel. Each remedy the refusal names,
    applied as written, builds the scene, whose package holds only the root and the dot:
    the panel without its `width`, or the letter read from a text no width reaches."""
    from palladion.animation import MoveAlongPath
    from palladion.core import scene as core_scene
    from palladion.geometry import Circle, Dot, Rectangle
    from palladion.layout import Flex
    from palladion.text.tests.test_wrapped import Laid

    counts = []
    emit = core_scene._Emitter.emit
    monkeypatch.setattr(core_scene._Emitter, "emit", lambda self: (out := emit(self), counts.append(len(self.node_index)))[0])
    with using_measure_provider(Laid()):
        t = Text("hello world", key="t")
        if scene == "the letter read outside the panel":
            Text("hello world", key="elsewhere")[0].get_center()
        else:
            t[0].get_center()
        width = {} if scene == "the width taken off" else {"width": 3.0}
        path = Circle(key="path")
        InWorld(path, Flex(t, Rectangle(), key="panel", **width))
        dot = Dot()
        s = TL.Scene(fps=30)
        s.add(dot)
        s.timeline = TL.Sequential(MoveAlongPath(dot, path))
        if scene == "refused":
            with pytest.raises(ValueError, match=r"Text 'hello world': a letter of it was read at .*, and the `width` "
                                                 r"of Flex 'panel' reaches the text by the hand-over.*remove or change "
                                                 r"what gives the width \(named above\), or read the letter of a text "
                                                 r"no layout width reaches"):
                s.to_wire()
        else:
            s.to_wire()
            assert counts == [2]  # the root and the dot


def test_an_animated_tracker_hands_its_owners_other_members_over() -> None:
    """The compile puts an animated tracker's tree on the scene: a label beside it in a
    card never added is drawn, so it is centred as when the card is added."""
    from palladion.mobject.tracker import ValueTracker

    with using_measure_provider(FakeStructures()):
        labels = []
        for add in (False, True):
            tracker, label = ValueTracker(0.0), MathTex("a^2", "+", "b^2")
            card = InWorld(tracker, label)
            _built(card, TL.Sequential(tracker.animate.set_value(1.0)), add_whole=add)
            labels.append(_translation(label.node))
        np.testing.assert_allclose(labels[0], labels[1], rtol=0, atol=1e-12)
        assert np.abs(labels[1]).max() > 1e-3


def test_an_introduction_a_prepare_makes_hands_its_owners_other_members_over() -> None:
    """`Blink(introducer=True)` gets its introduction at its set-up: its part's card, never
    added, is emitted, and a sibling's guard refuses on the first export as when the card
    is added."""
    from palladion.animation import Blink
    from palladion.geometry import Circle, Rectangle
    from palladion.layout import Flex
    from palladion.text.tests.test_wrapped import Laid

    with using_measure_provider(Laid()):
        for add in (False, True):
            t = Text("hello world", key="t")
            t[0].get_center()
            part = Circle(key="part")
            card = InWorld(part, Flex(t, Rectangle(), width=3.0, key="panel"))
            s = TL.Scene(fps=30)
            if add:
                s.add(card)
            s.timeline = TL.Sequential(Blink(part, introducer=True))
            with pytest.raises(ValueError, match=r"a letter of it was read at .*by the hand-over"):
                s.to_wire()

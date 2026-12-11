"""One classification of introducers and removers (C3 AD17, part 1): what the scene-list model takes as
Manim's `is_introducer` (`scenelist.animation_of`) and what presence takes as an item that
puts its own subject on screen at its start (`introduces()`) are one answer,
`timeline.animation.manim_flags(item)`; and likewise for removers (`removes()`, Manim's
`is_remover`), whose clean-up takes the subject off the lists.

Manim's play adds the mobject of every animation that is not an introducer at the play's
start, so the two must agree: an item whose `introduces()` brings its subject on, read by
the model as a non-introducer, has its subject added by the play first and lifted there,
which is not what presence draws for it."""

from __future__ import annotations

import pytest

from palladion import mobject as M
from palladion import timeline as TL
from palladion.core import Tracker
from palladion.timeline import scenelist as SL
from palladion.timeline.animation import Animation, manim_flags


def subject(key: str) -> M.Mobject:
    return M.Mobject(Tracker(key=key))


class Show(Animation):
    """An animation of the timeline's own vocabulary (no `introducer` keyword) that puts its
    subject on screen at its start."""

    def introduces(self):
        return list(self.mobjects)


class ShowAtEnd(Animation):
    def introduces_at_end(self):
        return [(m, None) for m in self.mobjects]


class Hide(Animation):
    def removes(self):
        return list(self.mobjects)


class ShowOther(Animation):
    """Puts something other than its subject on screen (a stand-in of its own)."""

    def __init__(self, subject_, other, **kw):
        super().__init__(subject_, **kw)
        self.other = other

    def introduces(self):
        return [self.other]


def _model(item):
    return SL.animation_of(item)


@pytest.mark.parametrize("make, want", [
    (lambda a, b: Show(a), True),
    (lambda a, b: Hide(a), False),
    (lambda a, b: ShowAtEnd(a), False),  # Manim's `_setup_scene` adds at the start, not the end
    (lambda a, b: ShowOther(a, b), False),
    (lambda a, b: Animation(a), False),
], ids=["introduces its subject", "removes it", "introduces it at its end", "introduces another", "plain"])
def test_an_animation_of_the_timelines_own_vocabulary_is_an_introducer_where_it_brings_its_subject_on(make,
                                                                                                    want) -> None:
    a, b = subject("a"), subject("b")
    item = make(a, b)
    assert manim_flags(item)[0] is want
    assert _model(item).is_introducer() is want


def test_manims_vocabulary_keeps_manims_flag() -> None:
    """A class of `palladion.animation` is Manim's class: its `introducer` keyword decides,
    whatever else it introduces (FocusOn introduces its dot, and is no introducer)."""
    from palladion.animation import FadeIn, FadeOut, FocusOn, Indicate, Write
    from palladion.geometry import Square

    sq = Square()
    for item, want in ((FadeIn(sq), True), (FadeOut(sq), False), (Indicate(sq), False), (Write(Square()), True),
                       (Indicate(sq, introducer=True), True),
                       (FocusOn((0.0, 0.0, 0.0)), False)):
        assert manim_flags(item)[0] is want, type(item).__name__
        assert _model(item).is_introducer() is want, type(item).__name__


def test_a_group_is_an_introducer_only_by_its_own_keyword() -> None:
    """Manim's `AnimationGroup` is no introducer unless made one; its members are classified
    each by itself."""
    a, b = subject("a"), subject("b")
    g = TL.AnimationGroup(Show(a), Hide(b))
    assert manim_flags(g) == (False, False)
    model = _model(g)
    assert model.is_introducer() is False
    assert [m.is_introducer() for m in model.animations] == [True, False]


def test_the_play_adds_what_a_non_introducer_animates_and_not_what_an_introducer_brings_on() -> None:
    """Over the model's lists: `Show(a)` beside a plain `Animation(b)` in one group, nothing
    on screen: the play's group holds b alone (Manim's `Group` of the non-introducers'
    mobjects) and a is added by its own set-up, after it."""
    a, b = subject("a"), subject("b")
    s = TL.Scene(fps=30)
    s.timeline = TL.Sequential(TL.AnimationGroup(Show(a), Animation(b)))
    plays = SL.from_timeline(s.timeline, None)
    scene = SL.SceneList()
    SL.run(scene, plays, check_order=False)
    group, last = scene.mobjects
    assert isinstance(group, SL.Made) and list(group.members) == [b] and last is a


@pytest.mark.parametrize("make, want", [
    (lambda a: Hide(a), True),
    (lambda a: Show(a), False),
    (lambda a: Animation(a), False),
], ids=["removes its subject", "introduces it", "plain"])
def test_an_animation_of_the_timelines_own_vocabulary_is_a_remover_where_it_takes_its_subject_off(make, want) -> None:
    item = make(subject("a"))
    assert manim_flags(item)[1] is want
    assert _model(item).is_remover() is want


def test_manims_vocabulary_keeps_manims_remover_flag() -> None:
    from palladion.animation import FadeIn, FadeOut, FocusOn, Indicate
    from palladion.geometry import Square

    sq = Square()
    for item, want in ((FadeOut(sq), True), (FadeIn(sq), False), (Indicate(sq), False), (FocusOn((0.0, 0.0, 0.0)), True)):
        assert manim_flags(item)[1] is want, type(item).__name__
        assert _model(item).is_remover() is want, type(item).__name__

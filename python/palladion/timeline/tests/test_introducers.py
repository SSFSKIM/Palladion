"""One answer to whether an animation brings its subject on, and whether it takes it off (Manim's `is_introducer` and
`is_remover`): `timeline.animation.manim_flags(item)`, by Manim's keywords where its class has them, else by what it
says it introduces and removes."""

from __future__ import annotations

import pytest

from palladion import mobject as M
from palladion import timeline as TL
from palladion.core import Tracker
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


def test_a_group_is_an_introducer_only_by_its_own_keyword() -> None:
    """Manim's `AnimationGroup` is no introducer unless made one; its members are classified
    each by itself."""
    a, b = subject("a"), subject("b")
    g = TL.AnimationGroup(Show(a), Hide(b))
    assert manim_flags(g) == (False, False)
    assert [manim_flags(x) for x in g.animations] == [(True, False), (False, True)]


@pytest.mark.parametrize("make, want", [
    (lambda a: Hide(a), True),
    (lambda a: Show(a), False),
    (lambda a: Animation(a), False),
], ids=["removes its subject", "introduces it", "plain"])
def test_an_animation_of_the_timelines_own_vocabulary_is_a_remover_where_it_takes_its_subject_off(make, want) -> None:
    item = make(subject("a"))
    assert manim_flags(item)[1] is want


def test_manims_vocabulary_keeps_manims_remover_flag() -> None:
    from palladion.animation import FadeIn, FadeOut, FocusOn, Indicate
    from palladion.geometry import Square

    sq = Square()
    for item, want in ((FadeOut(sq), True), (FadeIn(sq), False), (Indicate(sq), False), (FocusOn((0.0, 0.0, 0.0)), True)):
        assert manim_flags(item)[1] is want, type(item).__name__

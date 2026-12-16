"""Corpus cases whose bare errors are named refusals (MANIM_FORM_UNSUPPORTED or
MORPH_DUPLICATE_MEMBER) at the author's line, each with its remedy applied as worded and
built. The scenes are the corpus's own (`gen0200`, `gen0484`, `own0351`, `gen0063`,
`own0113`), written out."""

from __future__ import annotations

import pytest

from palladion import (Add, AnimationGroup, Circle, Dot, FadeIn, FadeOut, FadeTransform, Indicate, LaggedStart,
                       ReplacementTransform, Square, Star, Succession, TransformFromCopy, TransformMatchingShapes,
                       Triangle, VGroup)
from palladion.ir.diagnostics import DiagnosticError
from palladion.timeline import Parallel, Scene, Sequential


def _refused(build, cls, code: str, match: str, item):
    """`build()` raises `cls` (a DiagnosticError of `code`) at `item`'s own line."""
    with pytest.raises(cls, match=match) as info:
        build()
    e = info.value
    assert isinstance(e, DiagnosticError) and e.code == code
    assert (e.file, e.line) == tuple(item.site[:2])
    return e


def test_a_replacement_a_group_cleans_up_names_the_sequential_which_builds() -> None:
    from palladion.timeline.presence import PresenceRefused

    def case(remedy: bool):
        s = Scene(fps=30)
        x0, x1, x2, t1, t2 = Circle(), Square(), Star(), Square(), Circle()
        g0 = VGroup(x1)
        s.add(x1)
        i_a3 = LaggedStart(FadeTransform(x1, t2))
        i_a5 = LaggedStart(ReplacementTransform(x1, x2))
        i_a6, i_a7 = ReplacementTransform(g0, x2), TransformFromCopy(g0, x2)
        i_a8 = Sequential(i_a6, i_a7) if remedy else AnimationGroup(i_a6, i_a7)  # the remedy as worded
        s.timeline = Sequential(FadeTransform(x0, t1), i_a3, i_a5, i_a8)
        return s, i_a7

    s, item = case(False)
    _refused(s.to_wire, PresenceRefused, "MANIM_FORM_UNSUPPORTED",
             r"TransformFromCopy replaces Star, which ReplacementTransform puts on screen only when the "
             r"AnimationGroup.*`Sequential\(ReplacementTransform\(\.\.\.\), TransformFromCopy\(\.\.\.\)\)` in place "
             r"of the AnimationGroup", item)
    case(True)[0].to_wire()


def test_an_animation_of_an_object_never_on_screen_names_add_which_builds() -> None:
    from palladion.timeline.presence import NeverOnScreen

    def case(remedy: bool):
        s = Scene(fps=30)
        x1, x2, x3, t1, t2 = Triangle(), Square(), Square(), Dot(), Triangle()
        g0 = VGroup(x2)
        s.add(g0)
        i_a2 = Indicate(x3)
        played = Sequential(Add(x3), i_a2) if remedy else i_a2  # the remedy as worded
        s.timeline = Sequential(TransformMatchingShapes(x1, t1), played, FadeOut(x2),
                                AnimationGroup(FadeOut(x2, g0)), TransformMatchingShapes(x1, t2))
        return s, i_a2

    s, item = case(False)
    _refused(s.to_wire, NeverOnScreen, "MANIM_FORM_UNSUPPORTED",
             r"Indicate acts on Square, which is never on screen.*`Sequential\(Add\(mob\), Indicate\(mob, \.\.\.\)\)` "
             r"in place of `Indicate\(mob, \.\.\.\)` \(mob being Square\)", item)
    case(True)[0].to_wire()
    s = Scene(fps=30)  # or added before the timeline
    x3 = Square()
    s.add(x3)
    s.timeline = Sequential(Indicate(x3))
    s.to_wire()


def test_a_lagged_member_reading_live_state_names_the_parallel_which_builds() -> None:
    """The corpus case (own0351) is refused by name; its remedy there meets the refusal of a
    morph whose target fades while it plays, so the remedy as worded is built on a member
    that reads a tracker, the other live state a member reads."""
    from palladion import UP, ValueTracker
    from palladion.timeline.composition import LiveMemberRefused

    s = Scene(fps=30)
    x0, x2, t2, t4 = Circle(), Circle(), Star(), Dot()
    g0, g1, t1, t3 = VGroup(x2), VGroup(x0), VGroup(t2), VGroup(t4)
    s.add(g1, x0, x2)
    i_a3 = Succession(Indicate(g0), ReplacementTransform(g1, t1))
    i_a5, i_a6 = TransformFromCopy(g1, t3), TransformFromCopy(g1, x2)
    s.timeline = Sequential(i_a3, Parallel(FadeOut(x2), LaggedStart(i_a5, i_a6)))
    _refused(s.to_wire, LiveMemberRefused, "MANIM_FORM_UNSUPPORTED",
             r"TransformFromCopy, a member of LaggedStart, writes opacity from state it reads live.*"
             r"`Parallel\(LaggedStart\(TransformFromCopy\(\.\.\.\)\), TransformFromCopy\(\.\.\.\)\)` in place of the "
             r"LaggedStart", i_a6)

    def case(remedy: bool):
        t = ValueTracker(0)
        sq, other = Square(), Square().shift((3.0, 0.0, 0.0))
        s = Scene(fps=30)
        s.add(sq, other)
        live, long = sq.animate.set_fill(opacity=t.value), other.animate(run_time=2).shift(UP)
        s.timeline = Parallel(AnimationGroup(long), live) if remedy else AnimationGroup(live, long)
        return s, live

    s, item = case(False)
    _refused(s.to_wire, LiveMemberRefused, "MANIM_FORM_UNSUPPORTED",
             r"`Parallel\(AnimationGroup\(mob\.animate\.\.\.\), mob\.animate\.\.\.\)` in place of "
             r"the AnimationGroup", item)
    case(True)[0].to_wire()  # the remedy as worded


def test_a_succession_whose_clock_maps_a_morph_names_the_sequential_which_builds() -> None:
    from palladion.timeline.compile import SuccessionClockRefused

    def case(remedy: bool):
        s = Scene(fps=30)
        x1, t1, t3 = Dot(), Star(), Star()
        g0, t2 = VGroup(x1), VGroup(t3)
        s.add(g0, x1)
        i_a3 = ReplacementTransform(g0, t2)
        i_a4 = LaggedStart(FadeIn(x1), FadeOut(g0))  # 1.05 s: not whole frames
        i_a7 = Sequential(i_a3, i_a4) if remedy else Succession(i_a3, i_a4)  # the remedy as worded
        s.timeline = Sequential(Succession(ReplacementTransform(x1, t1)), i_a7)
        return s, i_a7

    s, item = case(False)
    _refused(s.to_wire, SuccessionClockRefused, "MANIM_FORM_UNSUPPORTED",
             r"ReplacementTransform in a Succession that maps its members' time.*"
             r"`Sequential\(ReplacementTransform\(\.\.\.\), LaggedStart\(\.\.\.\)\)` in place of "
             r"`Succession\(ReplacementTransform\(\.\.\.\), LaggedStart\(\.\.\.\)\)`", item)
    case(True)[0].to_wire()


def test_a_drawable_held_twice_names_its_copy_which_builds() -> None:
    from palladion.morph.family import DuplicateMember

    def case(copies: int):
        s = Scene(fps=30)
        x0, x1, x3 = Square(), Dot(), Square()
        t1, t2, t3, t6, t7, t8, t9 = Dot(), Dot(), Circle(), Square(), Circle(), Star(), Star()
        g0 = VGroup(x3, x1)
        # the remedy as worded, applied to each drawable named in turn: a copy in the second place
        g1 = VGroup(g0, x1.copy() if copies >= 1 else x1, x3.copy() if copies >= 2 else x3)
        g2 = VGroup(x1, x0)
        t4 = VGroup(VGroup(t6, t7), t8, t9)
        s.add(x3, x1, g2)
        i_a6 = ReplacementTransform(g1, t4)
        # the corpus case (own0113) less its FadeOut of the subject beside the morph, which a morph
        # whose source fades while it plays meets first once the copies are in place
        s.timeline = Sequential(Parallel(ReplacementTransform(x3, t1), LaggedStart(ReplacementTransform(x3, t2))),
                                FadeTransform(x1, t3), i_a6)
        return s, i_a6

    s, item = case(0)
    _refused(s.to_wire, DuplicateMember, "MORPH_DUPLICATE_MEMBER",
             r"ReplacementTransform: <Dot> is in the family of .* twice \(as its member \[0\]\[1\] and as \[1\]\).*"
             r"put a copy of it in the second place \(`\.copy\(\)`\), building the group with `x\.copy\(\)` where it "
             r"holds x as \[1\]", item)
    s, item = case(1)
    _refused(s.to_wire, DuplicateMember, "MORPH_DUPLICATE_MEMBER",
             r"<Square> is in the family of .* twice \(as its member \[0\]\[0\] and as \[2\]\)", item)
    case(2)[0].to_wire()


def test_a_copy_of_a_shape_never_on_screen_morphs_from_it_and_builds() -> None:
    """`TransformFromCopy(x, t)` of an `x` nothing puts on screen (gen0287): Manim's play adds
    only the target and never draws `x`; the morph reads `x` from the package, kept off.
    Before, the build's emitter met a morph whose source was no node of the scene."""
    s = Scene(fps=30)
    x, t = Star(), Star()
    s.timeline = Sequential(TransformFromCopy(x, t))
    s.to_wire()
    # the corpus case whole
    s = Scene(fps=30)
    x0, x1, x2, x3, t1, t2 = Dot(), Dot(), Square(), Star(), Star(), Circle()
    g0 = VGroup(x0)
    s.add(g0, x0)
    s.timeline = Sequential(Parallel(FadeTransform(g0, x1), TransformFromCopy(x3, t1)), FadeTransform(x2, x0),
                            FadeOut(x1), TransformFromCopy(x0, t2), FadeOut(x2))
    s.to_wire()

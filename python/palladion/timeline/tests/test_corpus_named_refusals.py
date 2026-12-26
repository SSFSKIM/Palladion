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
             r"Indicate acts on Square \(made at [^)]*\), which is never on screen.*`Sequential\(Add\(mob\), Indicate\(mob, \.\.\.\)\)` "
             r"in place of `Indicate\(mob, \.\.\.\)` \(mob being Square\)", item)
    case(True)[0].to_wire()
    s = Scene(fps=30)  # or added before the timeline
    x3 = Square()
    s.add(x3)
    s.timeline = Sequential(Indicate(x3))
    s.to_wire()


def test_a_lagged_member_reading_live_state_names_the_form_that_builds() -> None:
    """own0351: a morph in a LaggedStart reads the opacity of its target, which a FadeOut beside
    the group changes while it plays; the refusal names the fade played after the group, and
    the corpus case so corrected builds. A member that reads a tracker is named the Parallel
    beside the group, which builds."""
    from palladion import UP, ValueTracker
    from palladion.timeline.composition import LiveMemberRefused

    def own0351(remedy: bool):
        s = Scene(fps=30)
        x0, x2, t2, t4 = Circle(), Circle(), Star(), Dot()
        g0, g1, t1, t3 = VGroup(x2), VGroup(x0), VGroup(t2), VGroup(t4)
        s.add(g1, x0, x2)
        i_a3 = Succession(Indicate(g0), ReplacementTransform(g1, t1))
        i_a5, i_a6 = TransformFromCopy(g1, t3), TransformFromCopy(g1, x2)
        i_a7 = LaggedStart(i_a5, i_a6)
        # the remedy as worded: the fade after the group, in a Sequential
        s.timeline = Sequential(i_a3, i_a7, FadeOut(x2)) if remedy else Sequential(i_a3, Parallel(FadeOut(x2), i_a7))
        return s, i_a6

    s, item = own0351(False)
    _refused(s.to_wire, LiveMemberRefused, "MANIM_FORM_UNSUPPORTED",
             r"TransformFromCopy, a member of LaggedStart, writes opacity from state it reads live.*It reads the "
             r"opacity of Circle, which the FadeOut beside the group changes.*`Sequential\(LaggedStart\("
             r"TransformFromCopy\(\.\.\.\), TransformFromCopy\(\.\.\.\)\), FadeOut\(x\)\)` in place of "
             r"`Parallel\(FadeOut\(x\), LaggedStart\(.*a play of its own after the group", item)
    own0351(True)[0].to_wire()

    # The writer beside the group is named as it is: another animation of the end's opacity
    # moves after the group in the form named, not a FadeOut that is not there.
    def other(remedy: bool):
        s = Scene(fps=30)
        x0, x2, t4 = Circle(), Circle(), Dot()
        g1, t3 = VGroup(x0), VGroup(t4)
        s.add(g1, x0, x2)
        i_a5, i_a6 = TransformFromCopy(g1, t3), TransformFromCopy(g1, x2)
        fade = FadeIn(x2)
        group = LaggedStart(i_a5, i_a6)
        s.timeline = Sequential(group, fade) if remedy else Parallel(fade, group)
        return s, i_a6

    s, item = other(False)
    e = _refused(s.to_wire, LiveMemberRefused, "MANIM_FORM_UNSUPPORTED",
                 r"It reads the opacity of Circle, which the FadeIn beside the group changes.*"
                 r"`Sequential\(LaggedStart\(TransformFromCopy\(\.\.\.\), TransformFromCopy\(\.\.\.\)\), "
                 r"FadeIn\(\.\.\.\)\)` in place of the two side by side", item)
    assert "FadeOut" not in str(e)
    other(True)[0].to_wire()  # the remedy as worded

    def tracked(remedy: bool):
        t = ValueTracker(0)
        sq, other = Square(), Square().shift((3.0, 0.0, 0.0))
        s = Scene(fps=30)
        s.add(sq, other)
        live, long = sq.animate.set_fill(opacity=t.value), other.animate(run_time=2).shift(UP)
        s.timeline = Parallel(AnimationGroup(long), live) if remedy else AnimationGroup(live, long)
        return s, live

    s, item = tracked(False)
    _refused(s.to_wire, LiveMemberRefused, "MANIM_FORM_UNSUPPORTED",
             r"`Parallel\(AnimationGroup\(mob\.animate\.\.\.\), mob\.animate\.\.\.\)` in place of "
             r"the AnimationGroup", item)
    tracked(True)[0].to_wire()  # the remedy as worded


def test_a_succession_whose_clock_maps_a_morph_names_the_sequential_which_builds() -> None:
    from palladion.timeline.compile import SuccessionClockRefused

    def case(remedy: bool):
        s = Scene(fps=30)
        x1, t1, t3 = Dot(), Star(), Star()
        g0, t2 = VGroup(x1), VGroup(t3)
        s.add(g0, x1)
        i_a3 = ReplacementTransform(g0, t2)
        # Keep the non-integral duration without a second, independent
        # error (fading x1 in and out over overlapping windows).
        other = Dot()
        s.add(other)
        i_a4 = LaggedStart(FadeIn(x1), FadeOut(other))  # 1.05 s: not whole frames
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
    from palladion.timeline.owners import OwnerRefused

    def case(copies: int, *, independent=False):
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
        other = x3
        if independent:
            other = x3.copy()
            s.add(other)
        head = (Parallel(ReplacementTransform(x3, t1), LaggedStart(ReplacementTransform(other, t2))),
                FadeTransform(x1, t3))
        if copies < 2:
            s.timeline = Sequential(*head, Parallel(FadeOut(g0, g1), i_a6))
        else:  # with the copies in, the fade beside the morph meets the morph's own refusal of a
            # source fading while it plays, whose remedy (fade before the morph) completes the case
            s.timeline = Sequential(*head, FadeOut(g0, g1), i_a6)
        return s, i_a6

    s, item = case(0)
    _refused(s.to_wire, DuplicateMember, "MORPH_DUPLICATE_MEMBER",
             r"ReplacementTransform: <Dot> is in the family of .* twice \(as its member \[0\]\[1\] and as \[1\]\).*"
             r"put a copy of it in the second place \(`\.copy\(\)`\), building the group with `x\.copy\(\)` where it "
             r"holds x as \[1\]", item)
    s, item = case(1)
    _refused(s.to_wire, DuplicateMember, "MORPH_DUPLICATE_MEMBER",
             r"<Square> is in the family of .* twice \(as its member \[0\]\[0\] and as \[2\]\)", item)
    # A different ambiguity remains in the prefix: the same square
    # cannot be replaced twice simultaneously and then addressed as a
    # member. Use an independent square for the second transform too.
    with pytest.raises(OwnerRefused, match="slots cannot be resolved") as err:
        case(2)[0].to_wire()
    assert err.value.kind == "unresolved"
    case(2, independent=True)[0].to_wire()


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

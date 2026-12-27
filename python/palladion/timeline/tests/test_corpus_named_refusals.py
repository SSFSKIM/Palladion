"""Corpus cases whose bare errors are named refusals (MANIM_FORM_UNSUPPORTED or
MORPH_DUPLICATE_MEMBER) at the author's line, each with its remedy applied as worded and
built. Most are the corpus's own scenes (`gen0484`, `own0351`, `gen0063`, `own0113`),
written out."""

from __future__ import annotations

import numpy as np
import pytest

from palladion import (Add, AnimationGroup, Circle, Dot, FadeIn, FadeOut, FadeTransform, Indicate, LaggedStart,
                       ReplacementTransform, Square, Star, Succession, TransformFromCopy, TransformMatchingShapes,
                       Triangle, VGroup, Wait)
from palladion.animation.tests.golden import Evaluated
from palladion.animation.tests.ink import ink
from palladion.ir.diagnostics import DiagnosticError
from palladion.rate import smooth
from palladion.timeline import Parallel, Scene, Sequential


def _refused(build, cls, code: str, match: str, item):
    """`build()` raises `cls` (a DiagnosticError of `code`) at `item`'s own line."""
    with pytest.raises(cls, match=match) as info:
        build()
    e = info.value
    assert isinstance(e, DiagnosticError) and e.code == code
    assert (e.file, e.line) == tuple(item.site[:2])
    return e


def test_a_copy_and_another_change_into_one_object_at_once_name_the_two_forms_that_build() -> None:
    from palladion.timeline.shapes import ShapeOrder

    def case(change, how: str):
        s = Scene(fps=30)
        a, b, t = Square(), Dot(), Star()
        s.add(a, b)
        first, second = change(a, t), TransformFromCopy(b, t.copy() if how == "a copy" else t)
        s.timeline = Sequential(Sequential(first, second) if how == "later" else Parallel(first, second))
        return s, second

    for change in (ReplacementTransform, TransformFromCopy):
        s, item = case(change, "at once")
        _refused(s.to_wire, ShapeOrder, "MANIM_FORM_UNSUPPORTED",
                 rf"{change.__name__} at .* and TransformFromCopy at .* begin at once and both change the shape of "
                 r"Star.*Start one of them later, or change a copy", item)
        for how in ("later", "a copy"):
            case(change, how)[0].to_wire()


def test_two_objects_become_one(pld_ir, tmp_path) -> None:
    """`play(ReplacementTransform(a, t), ReplacementTransform(b, t))`: each goes its way to the star as
    if the other had a star of its own, and at the end one star stands there."""
    films = []
    for name in ("one", "two"):
        s = Scene(fps=30)
        a, b, t = Square().shift((-3, 0, 0)), Dot().shift((3, 0, 0)), Star().shift((0, 2, 0))
        s.add(a, b)
        s.timeline = Sequential(Parallel(ReplacementTransform(a, t),
                                         ReplacementTransform(b, t if name == "one" else t.copy())), Wait(0.5))
        films.append(Evaluated(pld_ir.exe, s, tmp_path, name=name))
    for f in range(46):
        one, two = (ink(ev, f) for ev in films)
        assert (len(one), len(two)) == ((2, 2) if f < 30 else (1, 2)), f
        for (_, p, paint), (_, q, other) in zip(one, two):
            np.testing.assert_allclose(p, q, atol=1e-9, err_msg=f"frame {f}")
            np.testing.assert_allclose(paint, other, atol=1e-9, err_msg=f"frame {f}")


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


def test_a_copy_that_lands_on_a_fading_circle_leaves_the_fade_as_written(pld_ir, tmp_path) -> None:
    """own0351 and its FadeIn: a copy of a circle turns, in a LaggedStart, into a second circle that
    a fade beside the group takes off or brings on. The copy is seen in that second circle, which
    fades as the fade alone has it."""
    for fade, seen in ((FadeOut, lambda f: 1 - smooth(f / 30)), (FadeIn, lambda f: smooth(f / 30))):
        s = Scene(fps=30)
        x0, x2, t4 = Circle(key="x0"), Circle(key="x2"), Dot()
        g1 = VGroup(x0)
        s.add(g1, x0, x2)
        s.timeline = Sequential(Parallel(fade(x2), LaggedStart(TransformFromCopy(g1, VGroup(t4)),
                                                               TransformFromCopy(g1, x2))))
        ev = Evaluated(pld_ir.exe, s, tmp_path, name=fade.__name__)
        for f in range(31):
            assert not ev.visible("x2", f) or ev.style("x2", f)[7] == pytest.approx(seen(f), abs=1e-6), (fade, f)
            assert ev.visible("x2", f) or seen(f) == 0, (fade, f)
        assert ev.visible("x2", 31) == (fade is FadeIn) and ev.visible("x0", 31)


def test_a_lagged_member_reading_live_state_names_the_form_that_builds() -> None:
    """A member of a group that reads a tracker while it plays is named the Parallel beside the
    group, which builds."""
    from palladion import UP, ValueTracker
    from palladion.timeline.composition import LiveMemberRefused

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

    s, item = case(0, independent=True)
    _refused(s.to_wire, DuplicateMember, "MORPH_DUPLICATE_MEMBER",
             r"ReplacementTransform: <Dot> is in the family of .* twice \(as its member \[0\]\[1\] and as \[1\]\).*"
             r"put a copy of it in the second place \(`\.copy\(\)`\), building the group with `x\.copy\(\)` where it "
             r"holds x as \[1\]", item)
    s, item = case(1, independent=True)
    _refused(s.to_wire, DuplicateMember, "MORPH_DUPLICATE_MEMBER",
             r"<Square> is in the family of .* twice \(as its member \[0\]\[0\] and as \[2\]\)", item)
    s, x, y = Scene(fps=30), Square(), Dot()  # with another animation of its members beside it, too
    s.add(VGroup(x, y))
    g = VGroup(VGroup(x, y), x)
    item = ReplacementTransform(g, VGroup(Circle(), Circle(), Circle()))
    s.timeline = Sequential(Parallel(FadeOut(g[0]), item))
    _refused(s.to_wire, DuplicateMember, "MORPH_DUPLICATE_MEMBER", r"<Square> is in the family of .* twice", item)
    # The same square replaced twice at once cannot be addressed afterwards as a member of its groups.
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

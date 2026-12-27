"""A morph's end that another scene added is refused at the morph's line
(MANIM_FORM_UNSUPPORTED), naming the author's call with that end copied, a copy made for
this scene; an animation of an object another scene added is refused by NeverOnScreen,
naming a copy put on screen. Each remedy is applied as worded and built."""

from __future__ import annotations

import itertools
import re
import subprocess

import pytest

from palladion import (DOWN, PI, UP, Add, AnimationGroup, Circle, FadeIn, FadeTransform,  # noqa: F401
                       LaggedStart, ReplacementTransform, Square, TransformFromCopy, TransformMatchingShapes, Triangle,
                       VGroup)
from palladion.core.tests.layout_stage import assert_built
from palladion.ir.diagnostics import DiagnosticError
from palladion.timeline import Parallel, Scene, Sequential


@pytest.fixture
def builds(pld_ir, tmp_path):
    """`pld-ir build` of a scene's wire, which must succeed: a remedy builds as worded only where the native
    build takes it."""
    n = itertools.count()

    def build(s) -> None:
        wire = tmp_path / f"s{next(n)}.wire"
        wire.write_bytes(s.to_wire())
        assert_built(subprocess.run([pld_ir, "build", str(wire), "-o", str(wire.with_suffix(".pldn"))],
                                    capture_output=True, text=True))

    return build


def _shapes():
    return Square(), Circle().shift(DOWN * 2), Circle().shift(UP * 2)


def _refused(build, item, match: str, cls=None):
    """`build()` raises MANIM_FORM_UNSUPPORTED (a ValueError) at `item`'s own line."""
    from palladion.morph.morphing import EndElsewhere

    with pytest.raises(cls or EndElsewhere, match=match) as info:
        build()
    e = info.value
    assert isinstance(e, DiagnosticError) and isinstance(e, ValueError) and e.code == "MANIM_FORM_UNSUPPORTED"
    assert (e.file, e.line) == tuple(item.site[:2])
    return str(e)


def _form(message: str) -> str:
    return re.search(r"Write `([^`]*)`", message).group(1)


def _written(form: str, **names):
    """The remedy's form, evaluated as written over the case's names."""
    return eval(form, {**globals(), **names})  # noqa: S307


def test_a_transform_from_copy_of_an_object_another_scene_added_names_its_copy_which_builds(builds) -> None:
    def case(form=None):
        s, other = Scene(fps=30), Scene(fps=30)
        sq, ci, _ = _shapes()
        other.add(sq)
        item = (TransformFromCopy(sq, ci, path_arc=PI / 2, run_time=1.5) if form is None
                else _written(form, sq=sq, ci=ci))
        s.timeline = Sequential(Add(ci), item)
        return s, item

    s, item = case()
    message = _refused(s.to_wire, item, r"TransformFromCopy morphs from <Square>, which another scene added: .* or "
                                        r"morph from an object of this scene")
    form = _form(message)
    assert form == "TransformFromCopy(sq.copy(), ci, path_arc=PI / 2, run_time=1.5)"
    builds(case(form)[0])


def test_a_replacement_of_a_part_another_scene_added_names_its_copy_which_builds(builds) -> None:
    def case(form=None):
        s, other = Scene(fps=30), Scene(fps=30)
        sq, ci, _ = _shapes()
        g = VGroup(sq, Triangle())
        other.add(g)
        item = ReplacementTransform(g[0], ci) if form is None else _written(form, g=g, ci=ci)
        s.timeline = Sequential(item)
        return s, item

    s, item = case()
    form = _form(_refused(s.to_wire, item, r"ReplacementTransform morphs from <Square>, which another scene added"))
    assert form == "ReplacementTransform(g[0].copy(), ci)"
    builds(case(form)[0])


def test_a_member_of_a_group_names_its_own_call_which_builds(builds) -> None:
    def case(form=None):
        s, other = Scene(fps=30), Scene(fps=30)
        sq, ci, _ = _shapes()
        other.add(sq)
        item = TransformFromCopy(sq, ci) if form is None else _written(form, sq=sq, ci=ci)
        s.timeline = Sequential(Add(ci), AnimationGroup(item, run_time=1))
        return s, item

    s, item = case()
    form = _form(_refused(s.to_wire, item, r"TransformFromCopy morphs from <Square>"))
    assert form == "TransformFromCopy(sq.copy(), ci)"
    builds(case(form)[0])


def test_members_of_a_lagged_group_on_their_own_lines_name_their_own_calls_which_build(builds) -> None:
    def case(first=None, second=None):
        s, other = Scene(fps=30), Scene(fps=30)
        sq, ci, c2 = _shapes()
        other.add(sq)
        a = TransformFromCopy(sq, ci, path_arc=-PI / 3) if first is None else _written(first, sq=sq, ci=ci)
        b = TransformFromCopy(sq, c2) if second is None else _written(second, sq=sq, c2=c2)
        s.timeline = Sequential(Add(ci, c2), LaggedStart(a, b, lag_ratio=0.5, run_time=1))
        return s, a, b

    s, a, _ = case()
    first = _form(_refused(s.to_wire, a, r"TransformFromCopy morphs from <Square>"))
    assert first == "TransformFromCopy(sq.copy(), ci, path_arc=-PI / 3)"
    s, _, b = case(first)
    second = _form(_refused(s.to_wire, b, r"TransformFromCopy morphs from <Square>"))
    assert second == "TransformFromCopy(sq.copy(), c2)"
    builds(case(first, second)[0])


def test_two_calls_on_one_line_name_the_source_they_share_copied_which_builds(builds) -> None:
    def case(remedy: bool):
        s, other = Scene(fps=30), Scene(fps=30)
        sq, ci, c2 = _shapes()
        other.add(sq)
        if remedy:  # `sq.copy()` in place of `sq`, as worded
            group = LaggedStart(TransformFromCopy(sq.copy(), ci), TransformFromCopy(sq.copy(), c2), run_time=1)
        else:
            group = LaggedStart(TransformFromCopy(sq, ci), TransformFromCopy(sq, c2), run_time=1)
        s.timeline = Sequential(Add(ci, c2), group)
        return s, group.animations[0]

    s, item = case(False)
    message = _refused(s.to_wire, item, r"TransformFromCopy morphs from <Square>")
    assert "Write `sq.copy()` in place of `sq` as its source, which morphs from a copy made for this scene" in message
    builds(case(True)[0])


def _on_a_copy(message: str, **names):
    """NeverOnScreen's remedy as worded: the copy made, then the form evaluated over it."""
    made, form = re.search(r"make `([^`]*)` before the timeline and write `([^`]*)` in place of", message).groups()
    scope = {**globals(), **names}
    exec(made, scope)  # noqa: S102
    return eval(form, scope)  # noqa: S307


def test_a_matching_transform_from_an_object_another_scene_added_names_a_copy_on_screen_which_builds(builds) -> None:
    from palladion.timeline.presence import NeverOnScreen

    def case(message=None):
        s, other = Scene(fps=30), Scene(fps=30)
        sq, ci, _ = _shapes()
        a, b = VGroup(sq), VGroup(ci)
        other.add(a)
        item = TransformMatchingShapes(a, b) if message is None else _on_a_copy(message, a=a, b=b)
        s.timeline = Sequential(item)
        return s, item

    s, item = case()
    message = _refused(s.to_wire, item, r"TransformMatchingShapes acts on Square \(made at [^)]*\), which another scene added",
                       NeverOnScreen)
    assert ("make `a_copy = a.copy()` before the timeline and write `Sequential(Add(a_copy), "
            "TransformMatchingShapes(a_copy, b))` in place of `TransformMatchingShapes(a, b)`") in message
    builds(case(message)[0])


def test_a_target_another_scene_added_names_its_copy_which_builds(builds) -> None:
    """The target is what is on the screen afterwards, and it is drawn by the scene that holds it."""
    def case(form=None):
        s, other = Scene(fps=30), Scene(fps=30)
        sq, ci, _ = _shapes()
        other.add(ci)
        item = TransformFromCopy(sq, ci) if form is None else _written(form, sq=sq, ci=ci)
        s.timeline = Sequential(Add(sq), item)
        return s, item

    s, item = case()
    form = _form(_refused(s.to_wire, item, r"TransformFromCopy morphs into <Circle>, which another scene added"))
    assert form == "TransformFromCopy(sq, ci.copy())"
    builds(case(form)[0])


def test_an_animation_of_an_object_another_scene_added_names_a_copy_on_screen_which_builds(builds) -> None:
    from palladion.timeline.presence import NeverOnScreen

    def case(message=None):
        s, other = Scene(fps=30), Scene(fps=30)
        sq, ci, _ = _shapes()
        other.add(sq)
        item = FadeTransform(sq, ci, run_time=0.5) if message is None else _on_a_copy(message, sq=sq, ci=ci)
        s.timeline = Sequential(item)
        return s, item

    s, item = case()
    message = _refused(s.to_wire, item, r"FadeTransform acts on Square \(made at [^)]*\), which another scene added", NeverOnScreen)
    assert ("make `sq_copy = sq.copy()` before the timeline and write `Sequential(Add(sq_copy), FadeTransform(sq_copy, "
            "ci, run_time=0.5))` in place of `FadeTransform(sq, ci, run_time=0.5)`") in message
    builds(case(message)[0])


@pytest.mark.parametrize("wrap", ["group", "lagged"])
def test_an_animation_in_a_group_of_an_object_another_scene_added_names_the_group_rewritten_which_builds(
        wrap, builds) -> None:
    """Manim's play of the group adds the subject at the group's start: the Add goes before the group, and
    only the member's subject is the copy."""
    from palladion.timeline.presence import NeverOnScreen

    def case(message=None):
        s, other = Scene(fps=30), Scene(fps=30)
        sq, ci, c2 = _shapes()
        other.add(sq)
        if message is not None:
            item = _on_a_copy(message, sq=sq, ci=ci, c2=c2)
            member = None
        elif wrap == "group":
            item = AnimationGroup(FadeTransform(sq, ci), run_time=1)
            member = item.animations[0]
        else:
            item = LaggedStart(FadeTransform(sq, ci), FadeIn(c2), lag_ratio=0.5)
            member = item.animations[0]
        s.timeline = Sequential(item)
        return s, member

    s, member = case()
    message = _refused(s.to_wire, member, r"acts on Square \(made at [^)]*\), which another scene added", NeverOnScreen)
    group = {"group": "AnimationGroup(FadeTransform({}, ci), run_time=1)",
             "lagged": "LaggedStart(FadeTransform({}, ci), FadeIn(c2), lag_ratio=0.5)"}[wrap]
    assert (f"make `sq_copy = sq.copy()` before the timeline and write `Sequential(Add(sq_copy), "
            f"{group.format('sq_copy')})` in place of `{group.format('sq')}`") in message
    builds(case(message)[0])


def test_an_animation_in_a_group_inside_a_parallel_names_the_top_level_play_rewritten_which_builds(builds) -> None:
    """Manim's one play of the Parallel adds the subject at its start: the Add goes before the Parallel, whose
    members stay together."""
    from palladion.timeline.presence import NeverOnScreen

    def case(message=None):
        s, other = Scene(fps=30), Scene(fps=30)
        sq, ci, c2 = _shapes()
        other.add(sq)
        if message is not None:
            item, member = _on_a_copy(message, sq=sq, ci=ci, c2=c2), None
        else:
            item = Parallel(AnimationGroup(FadeTransform(sq, ci)), FadeIn(c2))
            member = item.items[0]
        s.timeline = Sequential(item)
        return s, member

    s, member = case()
    message = _refused(s.to_wire, member, r"acts on Square \(made at [^)]*\), which another scene added", NeverOnScreen)
    assert ("make `sq_copy = sq.copy()` before the timeline and write `Sequential(Add(sq_copy), "
            "Parallel(AnimationGroup(FadeTransform(sq_copy, ci)), FadeIn(c2)))` in place of "
            "`Parallel(AnimationGroup(FadeTransform(sq, ci)), FadeIn(c2))`") in message
    builds(case(message)[0])

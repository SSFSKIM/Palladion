"""The `Transform` cut's acceptance cases from the parked gate (C3 AD15; V5's plan, "The
`Transform` cut (`AD15`): acceptance cases from the parked gate").

Three reads of the gate found holes in a local stand-in for V3's per-item table while the
morph held. Each case is a test of the cut: it equals Manim's frames, or it is refused by
name with a remedy that builds. The cases whose answer is the morph's own are
`test_transform_results.py`'s and pass now: a typeset target's glyph moved during the play,
a typeset source's glyph that follows something, a clip written on the target or a result
directly, a padding copy of a target member with authored geometry. Those below need the
lens (`palladion.morph.lens`): each is a strict expected failure naming its seam
(`transform_lens.pending`), and asserts what the build alone can show; the frame-by-frame
comparison with Manim across plays is V10's shared runner's.
"""

from __future__ import annotations

import numpy as np
import pytest

from palladion.timeline import Scene, Sequential

from . import golden
from .transform_lens import pending


def _scene(*items, adds=()) -> Scene:
    scene = Scene(fps=30)
    scene.add(*adds)
    scene.timeline = Sequential(*items)
    return scene


@pytest.fixture
def built(pld_ir, tmp_path):
    count = [0]

    def build(*items, adds=()):
        count[0] += 1
        return golden.Evaluated(pld_ir, _scene(*items, adds=adds), tmp_path, name=f"scene{count[0]}")

    return build


@pending("stands_for", "the later link reads the earlier one's terminal progress from the wrapper's stand-in")
def test_a_chain_through_a_wrapper_whose_rate_turns_back_builds(built) -> None:
    """Manim's second play starts from `a`'s shape and paint: the rate ends at 0."""
    from palladion import ChangeSpeed, Circle, Square, Triangle
    from palladion.morph import Transform
    from palladion.rate import there_and_back

    a, b, c = Square(fill_opacity=1.0), Triangle(fill_opacity=0.5), Circle(fill_opacity=1.0)
    c.node.opacity = 0.5
    built(ChangeSpeed(Transform(a, b), {0.0: 1.0}, rate_func=there_and_back), Transform(a, c), adds=[a])


@pending("stands_for", "the faded value holds until the group's clean-up removes it")
def test_a_finished_fade_inside_a_longer_group_holds_the_result_faded(built) -> None:
    from palladion import AnimationGroup, Circle, FadeOut, Indicate, Square, Succession, Triangle
    from palladion.morph import Transform
    from palladion.timeline import Wait

    a, d = Square(), Circle(0.3)
    ev = built(Transform(a, Triangle(), key="t"),
               AnimationGroup(Succession(FadeOut(a), Wait(1)), Indicate(d, run_time=3), key="g"), adds=[a, d])
    start, end = ev.spans["g"]
    for f in range(start + 30, end):
        node = ev.node("t.morph", f)
        assert not node["visible"] or float.fromhex(node["opacity"]) == 0.0, f


@pending("stands_for", "the target operand resolves through the table as the source does")
def test_the_source_as_the_later_plays_target_changes_nothing(built) -> None:
    """`Transform(a, circle)`, then `Transform(a, a)`: both operands are the transformed
    object, so the second play holds the first one's end."""
    from palladion import Circle, Square
    from palladion.morph import Transform

    a = Square()
    ev = built(Transform(a, Circle(), key="t0"), Transform(a, a, key="t1"), adds=[a])
    held = ev.points("t0.morph", ev.spans["t0"][1] - 1)
    start, end = ev.spans["t1"]
    for f in range(start, end):
        np.testing.assert_allclose(ev.points("t1.morph", f), held, rtol=0, atol=golden.TOL, err_msg=str(f))


@pytest.mark.parametrize("later", [pytest.param("a fade of a group holding it", marks=pending("stands_for")),
                                   pytest.param("an Indicate of it", marks=pending("stands_for"))])
def test_a_source_whose_authored_family_has_no_drawable_stands_for_its_results(later, built) -> None:
    """`a = VGroup()` into a square: the cut resolves by handle identity and collection
    membership, so Manim's fade and indication reach the square."""
    from palladion import Circle, FadeOut, Indicate, Square, VGroup
    from palladion.morph import Transform

    a, d = VGroup(), Circle(0.3)
    item = FadeOut(VGroup(a, d)) if later.startswith("a fade") else Indicate(a)
    built(Transform(a, Square()), item, adds=[a, d])


@pending("stands_for", "the supported fade writes node opacity on the results it reads; Manim tints them as it fades")
def test_a_fade_that_also_paints_its_subjects_builds_on_the_results(built) -> None:
    from palladion import WHITE, Circle, FadeOut, Square
    from palladion.morph import Transform
    from palladion.timeline.animation import Change

    class TintingFadeOut(FadeOut):
        def changes(self):
            red = (1.0, 0.0, 0.0)
            tint = [Change(n, "fill_color", lambda p, cur: tuple((1 - p) * c + p * r for c, r in zip(cur, red)))
                    for n, _, _ in self._ready()]
            return [*super().changes(), *tint]

    a = Square()
    built(Transform(a, Circle(color=WHITE)), TintingFadeOut(a), adds=[a])


@pending("stands_for", "a clip proved to start after the morph changes nothing the padding copy carried")
def test_a_geometry_edit_of_a_padded_target_after_the_morph_builds(built) -> None:
    from palladion import ApplyPointwiseFunction, Circle, Square, Triangle, VGroup
    from palladion.morph import Transform

    a, d, b = Square(), Triangle(), Circle()
    g = VGroup(a, d)
    built(Transform(g, b), ApplyPointwiseFunction(lambda p: 1.5 * p, b), adds=[g])


@pending("stands_for", "a later link reads only the held paint its opacity factor consumes")
def test_held_paint_from_a_live_tracker_no_factor_needs_builds(built) -> None:
    from palladion import Circle, Square, Triangle, ValueTracker
    from palladion.morph import Transform

    tracker = ValueTracker(1.0)
    a, b, c = Circle(), Triangle(fill_opacity=0.0), Square()
    built(b.animate.set_fill(opacity=tracker.live.get_value()), Transform(a, b), Transform(a, c), adds=[a])


@pending("stands_for", "the refusal names both and a Sequential that builds")
def test_a_source_that_is_another_plays_target_beside_it_is_refused_by_name() -> None:
    from palladion import Circle, Square, Triangle
    from palladion.morph import Transform
    from palladion.morph.lens import WaitsForLens
    from palladion.timeline import Parallel

    a, c = Square(), Triangle()
    try:
        _scene(Parallel(Transform(a, Circle()), Transform(c, a)), adds=[a, c]).to_wire()
    except WaitsForLens:
        raise
    except NotImplementedError as e:
        assert "Sequential" in str(e), str(e)
    else:
        raise AssertionError("built")


@pending("stands_for", "a's own play after the play into it: a stands for itself there, which the table answers")
def test_a_play_into_the_source_then_of_it_builds(built) -> None:
    from palladion import Circle, Square, Triangle
    from palladion.morph import Transform

    a, c = Square(), Triangle()
    built(Transform(c, a), Transform(a, Circle()), adds=[a, c])


def test_a_replacement_then_a_transform_into_its_target_builds(built) -> None:
    from palladion import Circle, ReplacementTransform, Square, Triangle
    from palladion.morph import Transform

    a, b, c = Square(), Circle(), Triangle()
    built(ReplacementTransform(a, b), Transform(c, b), adds=[a, c])

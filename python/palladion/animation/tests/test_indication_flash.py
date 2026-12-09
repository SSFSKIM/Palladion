"""Manim's passing flashes and frames (`Flash`, `ShowPassingFlash`,
`ShowPassingFlashWithThinningStrokeWidth`, `Circumscribe`) against evaluation of the
built package (`golden.py`)."""

from __future__ import annotations

import numpy as np
import pytest

from palladion import (Circle, Circumscribe, Dot, Flash, Rectangle, ShowPassingFlash,
                       ShowPassingFlashWithThinningStrokeWidth, Square, SurroundingRectangle)
from palladion.animation import creation
from palladion.theme import constants as C
from palladion.timeline import Scene, Sequential, Wait

from . import golden

CASES = golden.load("v5_indication_flash")


@pytest.mark.parametrize("case", CASES, ids=[c["name"] for c in CASES])
def test_the_evaluated_package_equals_manim_at_every_frame(case, pld_ir, tmp_path) -> None:
    if "undrawn" in case["name"] and not hasattr(creation, "Uncreate"):
        pytest.skip("Circumscribe(fade_in=True) undraws its frame with Uncreate, a sibling task's (creation.py)")
    ev, keys = golden.compare(case, pld_ir, tmp_path)
    # A flash leaves each path whole (Manim's clean_up_from_scene: pointwise_become_partial(start, 0, 1)),
    # off screen: a range of exactly [0, 1], so a later introduction draws it whole.
    if case["steps"][-1][2] == "ShowPassingFlash":
        for key in keys:
            for frame in (1 + case["frames"], 2 + case["frames"]):
                assert ev.prop(key, "trim_start", frame) == [0.0] and ev.prop(key, "trim_end", frame) == [1.0]


# -- beyond the goldens ----------------------------------------------------------------------
# V3's pending kernel asks `_prepare` at the hand-over, before any clip is written. On this
# base the reads run while the clips are written, where a Python read of a handle an earlier
# animation moved raises (`mobject/vmobject.py:134` reads `node.translation`, Tracked once a
# clip is on it). Strict: these pass once the hook is under this branch, and the mark goes.
AFTER_HAND_OVER_PREPARE = pytest.mark.xfail(strict=True, raises=TypeError,
                                            reason="reads at the hand-over: V3's pending `_prepare` hook")


@AFTER_HAND_OVER_PREPARE
def test_circumscribe_frames_the_subject_where_it_stands_when_it_starts(pld_ir, tmp_path) -> None:
    """Manim builds the frame when the line runs, from the subject as it then is: here the
    box is read when the animation starts, so a subject moved and scaled before is framed
    where it is."""
    def square():
        return Square(side_length=1.5).shift([1.0, 0.5, 0.0])

    moved = square().shift([-2.0, 1.0, 0.0]).scale(0.5)
    expected = {Rectangle: SurroundingRectangle(moved).points,
                Circle: Circle().surround(moved, buffer_factor=1)}
    r = expected[Circle].width / 2
    expected[Circle] = expected[Circle].scale((r + C.SMALL_BUFF) / r).points
    for shape, points in expected.items():
        sq = square()
        frame = Circumscribe(sq, shape, fade_in=True, fade_out=True, key="c")
        s = Scene(fps=30)
        s.add(sq)
        s.timeline = Sequential(sq.animate(run_time=0.5).shift([-2.0, 1.0, 0.0]).scale(0.5), frame, Wait(1 / 30))
        ev = golden.Evaluated(pld_ir, s, tmp_path, name=shape.__name__)
        start, end = ev.spans["c"]
        for k in range(start, end):
            np.testing.assert_allclose(ev.points("c.frame", k), points, rtol=0, atol=1e-12, err_msg=f"frame {k}")


@AFTER_HAND_OVER_PREPARE
def test_flash_about_a_mobject_is_drawn_where_it_stands_when_it_starts(pld_ir, tmp_path) -> None:
    d = Dot([1.0, 0.5, 0.0])
    s = Scene(fps=30)
    s.add(d)
    s.timeline = Sequential(d.animate(run_time=0.5).shift([-2.0, 1.0, 0.0]), Flash(d, key="fl"))
    ev = golden.Evaluated(pld_ir, s, tmp_path)
    start, end = ev.spans["fl"]
    for i in range(12):
        for k in (start, end - 1):
            np.testing.assert_allclose(ev.prop(f"fl.line{i}", "translation", k), [-1.0, 1.5, 0.0], rtol=0, atol=1e-12)


def test_own_mobjects_are_keyed_under_the_animation_key() -> None:
    assert [m.key for m in Flash([0.0, 0.0, 0.0], num_lines=3, key="fl").lines] == ["fl.line0", "fl.line1", "fl.line2"]
    assert Circumscribe(Square(), key="c").frame.key == "c.frame"
    thin = ShowPassingFlashWithThinningStrokeWidth(Square(), n_segments=2, key="t")
    assert [a.mobject.key for a in thin.animations] == ["t.segment0", "t.segment1"]
    assert Flash([0.0, 0.0, 0.0]).lines[0].key is None


def test_circumscribe_takes_a_rectangle_or_a_circle() -> None:
    with pytest.raises(ValueError, match="either Rectangle or Circle"):
        Circumscribe(Square(), shape=Square)


def test_circumscribe_with_a_circle_takes_one_buff() -> None:
    """Manim's circle branch scales by `(radius + buff) / radius` and fails on a pair."""
    with pytest.raises(ValueError, match="takes one buff"):
        Circumscribe(Square(), Circle, buff=(0.4, 0.1))


# Kernel finding for V3: Manim's `_setup_scene` adds an introducer's mobject only when it is
# not in the scene, so a flash (or a Create, a FadeIn) of an object on screen keeps its place
# in the paint order; the presence compile places it on top of its z_index band. Strict: the
# mark goes when the compile keeps the place.
@pytest.mark.xfail(strict=True, raises=AssertionError,
                   reason="presence places an introduced node that is already on screen on top (V3)")
def test_a_flash_of_an_object_on_screen_keeps_its_place_in_the_paint_order(pld_ir, tmp_path) -> None:
    low, high = Square(side_length=2.0, key="low"), Square(side_length=2.0, key="high").shift([0.5, 0.5, 0.0])
    s = Scene(fps=30)
    s.add(low, high)
    s.timeline = Sequential(Wait(1 / 30), ShowPassingFlash(low, key="f"), Wait(1 / 30))
    ev = golden.Evaluated(pld_ir, s, tmp_path)
    start, end = ev.spans["f"]
    assert ev.prop("low", "z_index", 0) < ev.prop("high", "z_index", 0)
    assert not ev.visible("low", end) and ev.prop("high", "z_index", end) == ev.prop("high", "z_index", 0)
    for k in range(start, end):  # siblings paint by z_index, ranks folded in (AD5)
        assert ev.prop("low", "z_index", k) < ev.prop("high", "z_index", k), f"frame {k}: the flashed path is on top"

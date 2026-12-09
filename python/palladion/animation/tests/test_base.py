"""Manim's base keywords on every class of the vocabulary (`_base.py`), against evaluation
of the built package (`golden.py`): `remover=True` takes the subject off screen at the
end, and `reverse_rate_function=True` is Manim's `get_sub_alpha` reversed,
`rate_func(1 - (value - lower))`, so it draws what the same animation draws under the
rate function `t -> rate_func(1 - t)` (`ShowIncreasingSubsets` and its kin reverse the
count instead: `1 - rate_func(t)`). Classes for which a keyword means nothing in Manim
(`Rotating`, `SpiralIn` and the groups for the reversal; `Add` for both) are not here."""

from __future__ import annotations

import numpy as np
import pytest

from palladion import (Arrow, Blink, CyclicReplace, Create, DrawBorderThenFill, FadeIn, FadeOut, FadeToColor, Flash,
                       FocusOn, GrowArrow, GrowFromCenter, GrowFromEdge, GrowFromPoint, Indicate, Rotate, Rotating,
                       ScaleInPlace, ShowIncreasingSubsets, ShowPassingFlash, ShowPassingFlashWithThinningStrokeWidth,
                       ShowSubmobjectsOneByOne, ShrinkToCenter, SpinInFromNothing, SpiralIn, Square, Swap, Triangle,
                       Uncreate, VGroup, Wiggle, Write)
from palladion.rate import rush_into
from palladion.theme import constants as C
from palladion.timeline import Scene, Sequential, Wait

from . import golden

FPS, RUN = 30, 0.5


def _subjects():
    a, b = Square(1.0).shift((-2.0, 0.5, 0.0)), Triangle().shift((1.5, -1.0, 0.0))
    arrow = Arrow((-1.0, -2.0, 0.0), (1.0, -1.5, 0.0))
    a.node.key, b.node.key, arrow.node.key = "a", "b", "arrow"
    return {"a": a, "b": b, "g": VGroup(a, b), "arrow": arrow}


# name -> (the animation of the subjects `s` with keywords `kw`, the names on screen before it)
MAKE = {
    "Create": (lambda s, **kw: Create(s["g"], **kw), ()),
    "Uncreate": (lambda s, **kw: Uncreate(s["g"], **kw), ("g",)),
    "DrawBorderThenFill": (lambda s, **kw: DrawBorderThenFill(s["g"], **kw), ()),
    "Write": (lambda s, **kw: Write(s["g"], **kw), ()),
    "ShowIncreasingSubsets": (lambda s, **kw: ShowIncreasingSubsets(s["g"], **kw), ("g",)),
    "ShowSubmobjectsOneByOne": (lambda s, **kw: ShowSubmobjectsOneByOne(s["g"], **kw), ("g",)),
    "SpiralIn": (lambda s, **kw: SpiralIn(s["g"], **kw), ()),
    "FadeIn": (lambda s, **kw: FadeIn(s["g"], shift=C.UP, scale=0.5, **kw), ()),
    "FadeOut": (lambda s, **kw: FadeOut(s["g"], shift=C.UP, scale=0.5, **kw), ("g",)),
    "GrowFromPoint": (lambda s, **kw: GrowFromPoint(s["g"], (1.0, 1.0, 0.0), **kw), ()),
    "GrowFromCenter": (lambda s, **kw: GrowFromCenter(s["g"], **kw), ()),
    "GrowFromEdge": (lambda s, **kw: GrowFromEdge(s["g"], C.LEFT, **kw), ()),
    "GrowArrow": (lambda s, **kw: GrowArrow(s["arrow"], **kw), ()),
    "SpinInFromNothing": (lambda s, **kw: SpinInFromNothing(s["g"], **kw), ()),
    "Rotate": (lambda s, **kw: Rotate(s["g"], 1.0, **kw), ("g",)),
    "Rotate out of the plane": (lambda s, **kw: Rotate(s["g"], 1.0, axis=C.UP, **kw), ("g",)),
    "Rotating": (lambda s, **kw: Rotating(s["g"], 1.0, **kw), ("g",)),
    "FadeToColor": (lambda s, **kw: FadeToColor(s["g"], "#FFFF00", **kw), ("g",)),
    "ScaleInPlace": (lambda s, **kw: ScaleInPlace(s["g"], 1.5, **kw), ("g",)),
    "ShrinkToCenter": (lambda s, **kw: ShrinkToCenter(s["g"], **kw), ("g",)),
    "CyclicReplace": (lambda s, **kw: CyclicReplace(s["a"], s["b"], **kw), ("a", "b")),
    "Swap": (lambda s, **kw: Swap(s["a"], s["b"], **kw), ("a", "b")),
    "FocusOn": (lambda s, **kw: FocusOn((1.0, 0.5, 0.0), key="play", **kw), ()),
    "Indicate": (lambda s, **kw: Indicate(s["g"], **kw), ("g",)),
    "ShowPassingFlash": (lambda s, **kw: ShowPassingFlash(s["g"], time_width=0.3, **kw), ()),
    "ShowPassingFlashWithThinningStrokeWidth": (
        lambda s, **kw: ShowPassingFlashWithThinningStrokeWidth(s["a"], n_segments=3, key="play", **kw), ()),
    "Wiggle": (lambda s, **kw: Wiggle(s["g"], **kw), ("g",)),
    "Flash": (lambda s, **kw: Flash((1.0, 0.5, 0.0), key="play", **kw), ()),
    "Blink": (lambda s, **kw: Blink(s["g"], time_on=0.2, time_off=0.2, **kw), ("g",)),
}

TIMED = {"Blink"}  # its run time is its members'
LAGGED = {"Create", "Uncreate", "DrawBorderThenFill", "Write", "FadeIn", "FadeOut", "GrowFromCenter", "Rotate",
          "FadeToColor", "ScaleInPlace", "Indicate", "ShowPassingFlash", "Wiggle", "Swap"}
REVERSED_COUNT = {"ShowIncreasingSubsets", "ShowSubmobjectsOneByOne"}
REVERSIBLE = [n for n in MAKE if n not in ("Rotating", "SpiralIn", "Blink")]
REMOVABLE = [n for n in MAKE if n not in ("Uncreate", "FadeOut", "FocusOn", "ShowPassingFlash",
                                          "ShowPassingFlashWithThinningStrokeWidth", "Flash")]


def _evaluated(name: str, pld_ir, tmp_path, tag: str, **kw):
    make, before = MAKE[name]
    s = _subjects()
    if name not in TIMED:
        kw.setdefault("run_time", RUN)
    if name in LAGGED:
        kw.setdefault("lag_ratio", 0.3)
    anim = make(s, **kw)
    anim.key = "play"
    scene = Scene(fps=FPS)
    scene.add(*[s[n] for n in before])
    scene.timeline = Sequential(Wait(1 / FPS), anim, Wait(1 / FPS))
    return golden.Evaluated(pld_ir, scene, tmp_path, tag)


@pytest.mark.parametrize("name", REVERSIBLE)
def test_a_reversed_rate_function_is_the_rate_function_run_backwards(name, pld_ir, tmp_path) -> None:
    f = rush_into
    backwards = (lambda t: 1 - f(t)) if name in REVERSED_COUNT else (lambda t: f(1 - t))
    got = _evaluated(name, pld_ir, tmp_path, "reversed", reverse_rate_function=True, rate_func=f)
    want = _evaluated(name, pld_ir, tmp_path, "backwards", reverse_rate_function=False, rate_func=backwards)
    assert got.ids.keys() == want.ids.keys() and got.spans["play"] == want.spans["play"]
    moved = False
    for key in got.ids:
        if key == "play" or "geometry" not in got.node(key, 0):
            continue
        for k in range(len(got.frames)):
            assert got.visible(key, k) == want.visible(key, k), f"{key}, frame {k}: on screen"
            if got.visible(key, k):
                np.testing.assert_allclose(got.points(key, k), want.points(key, k), rtol=0, atol=golden.TOL,
                                           err_msg=f"{key}, frame {k}")
                np.testing.assert_allclose(got.style(key, k), want.style(key, k), rtol=0, atol=golden.TOL,
                                           err_msg=f"{key}, frame {k}: paint")
            if got.visible(key, k) and got.visible(key, 1):
                p, q = got.points(key, k), got.points(key, 1)
                moved = moved or p.shape != q.shape or not np.allclose(p, q) \
                    or not np.allclose(got.style(key, k), got.style(key, 1))
    assert moved, "nothing changes: the comparison is vacuous"


@pytest.mark.parametrize("name", REMOVABLE)
def test_a_remover_takes_its_subject_off_at_the_end(name, pld_ir, tmp_path) -> None:
    key = "arrow" if name == "GrowArrow" else "a"
    kept = _evaluated(name, pld_ir, tmp_path, "kept")
    removed = _evaluated(name, pld_ir, tmp_path, "removed", remover=True)
    start, end = removed.spans["play"]
    assert kept.spans["play"] == (start, end)
    assert removed.visible(key, end - 1) and kept.visible(key, end - 1)
    assert not removed.visible(key, end) and kept.visible(key, end)


def test_an_animation_groups_introducer_changes_nothing(pld_ir, tmp_path) -> None:
    """Manim's `AnimationGroup._setup_scene` sets up its members only: its `introducer`
    decides whether a play adds the group's mobjects, and no play adds anything here.
    (A `Succession`'s puts its members' subjects on screen at its start: the golden
    "Blink of a shape not on screen, as an introducer".)"""
    from palladion import Broadcast

    def evaluated(tag, **kw):
        s = _subjects()
        scene = Scene(fps=FPS)
        scene.add(s["a"])
        anim = Broadcast(s["a"], n_mobs=2, run_time=RUN, key="play", **kw)
        scene.timeline = Sequential(Wait(1 / FPS), anim, Wait(1 / FPS))
        return golden.Evaluated(pld_ir, scene, tmp_path, tag)

    got, want = evaluated("introducer", introducer=True), evaluated("default")
    assert got.ids.keys() == want.ids.keys()
    for key in got.ids:
        if key == "play" or "geometry" not in got.node(key, 0):
            continue
        for k in range(len(got.frames)):
            assert got.visible(key, k) == want.visible(key, k), f"{key}, frame {k}"
            if got.visible(key, k):
                np.testing.assert_array_equal(got.points(key, k), want.points(key, k))


def _introducing(first):
    from palladion.timeline.composition import Succession

    from .._base import ManimGroup

    class Introducing(ManimGroup, Succession):
        pass

    s = _subjects()
    scene = Scene(fps=FPS)
    scene.timeline = Sequential(Wait(1 / FPS), Introducing(first(s), FadeToColor(s["b"], "#FFFF00", run_time=RUN),
                                                           introducer=True, key="play"), Wait(1 / FPS))
    return scene


def test_a_successions_introducer_reaches_the_first_leaf_of_a_first_member_that_is_a_group(pld_ir, tmp_path) -> None:
    """Manim's `Succession._setup_scene` puts its non-introducer members' subjects on
    screen at its start: the leaf that starts then introduces them, found through a
    first member that is a group."""
    from palladion.timeline.composition import AnimationGroup

    scene = _introducing(lambda s: AnimationGroup(FadeToColor(s["a"], "#FF0000", run_time=RUN)))
    ev = golden.Evaluated(pld_ir, scene, tmp_path)
    start, _ = ev.spans["play"]
    assert not ev.visible("a", start - 1) and not ev.visible("b", start - 1)
    assert ev.visible("a", start) and ev.visible("b", start)


def test_a_successions_introducer_whose_first_leaf_cannot_introduce_is_refused() -> None:
    scene = _introducing(lambda s: Wait(RUN))
    with pytest.raises(NotImplementedError, match=r"Introducing\(introducer=True\) puts its members' subjects on "
                                                  r"screen at its start.*that is Wait, which cannot introduce them"):
        scene.to_wire()

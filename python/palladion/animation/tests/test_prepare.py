"""What the animations set up at the hand-over (`_prepare`: a direct form's family,
pivot and stagger; a recorded form's chain), against evaluation of the built package
(`golden.py`): the family as it stands when the timeline is handed over, never as it
stood when the animation was written."""

from __future__ import annotations

import numpy as np
import pytest

from palladion import (DOWN, LEFT, UP, Blink, Broadcast, Circle, CyclicReplace, FadeIn, FadeOut, FadeToColor,
                       GrowFromCenter, GrowFromEdge, GrowFromPoint, Indicate, Rotate, Rotating, ScaleInPlace,
                       ShrinkToCenter, SpinInFromNothing, Square, Triangle, VGroup, Wiggle)
from palladion.timeline import Scene, Sequential, Wait

from . import golden

FPS = 30


def _spin(g, c):
    return SpinInFromNothing(g, angle=2.0, lag_ratio=0.5, run_time=0.5), [c]


def _tilt(g, c):
    return Rotate(g, 1.0, axis=UP, lag_ratio=0.5, run_time=0.5), [g, c]


def _cycle(g, c):
    return CyclicReplace(g, c, lag_ratio=0.5, run_time=0.5), [g, c]


# The recorded forms (`recorded.py`), each where a member changes what the chain does: the
# about-point of a scale or turn (the group's centre), the stagger of a lag, the paint.
RECORDED = {
    "FadeToColor": lambda g, c: (FadeToColor(g, "#FFFF00", lag_ratio=0.5, run_time=0.5), [g, c]),
    "ScaleInPlace": lambda g, c: (ScaleInPlace(g, 1.5, lag_ratio=0.5, run_time=0.5), [g, c]),
    "ShrinkToCenter": lambda g, c: (ShrinkToCenter(g, run_time=0.5), [g, c]),
    "FadeIn": lambda g, c: (FadeIn(g, shift=UP, scale=0.5, lag_ratio=0.5, run_time=0.5), [c]),
    "FadeOut": lambda g, c: (FadeOut(g, target_position=c, scale=2.0, run_time=0.5), [g, c]),
    "Rotate": lambda g, c: (Rotate(g, 1.0, lag_ratio=0.5, run_time=0.5), [g, c]),
    "Rotating": lambda g, c: (Rotating(g, 1.0, about_edge=DOWN, run_time=0.5), [g, c]),
    "Indicate": lambda g, c: (Indicate(g, lag_ratio=0.5, run_time=0.5), [g, c]),
    "GrowFromPoint": lambda g, c: (GrowFromPoint(g, c, point_color="#FF0000", run_time=0.5), [c]),
    "GrowFromCenter": lambda g, c: (GrowFromCenter(g, lag_ratio=0.5, run_time=0.5), [c]),
    "GrowFromEdge": lambda g, c: (GrowFromEdge(g, LEFT, run_time=0.5), [c]),
    "Blink": lambda g, c: (Blink(g, time_on=0.2, time_off=0.2), [g, c]),
}


@pytest.mark.parametrize("make", [_spin, _tilt, _cycle, *RECORDED.values()],
                         ids=["SpinInFromNothing", "Rotate off OUT", "CyclicReplace", *RECORDED])
def test_a_member_added_after_the_animation_is_written_is_in_its_pivot_and_its_stagger(make, pld_ir, tmp_path) -> None:
    def evaluated(late: bool):
        a, b = Square(1.0).shift((-2.0, 0.5, 0.0)), Triangle().shift((1.5, -1.0, 0.0))
        c = Circle(radius=0.4).shift((0.5, 2.0, 0.0))
        a.node.key, b.node.key, c.node.key = "a", "b", "c"
        g = VGroup(a) if late else VGroup(a, b)
        anim, on_scene = make(g, c)
        if late:
            g.add(b)
        scene = Scene(fps=FPS)
        scene.add(*on_scene)
        scene.timeline = Sequential(Wait(1 / FPS), anim, Wait(1 / FPS))
        return golden.Evaluated(pld_ir, scene, tmp_path, "late" if late else "early")

    late, early = evaluated(True), evaluated(False)
    assert len(late.frames) == len(early.frames)
    for frame in range(len(early.frames)):
        for key in ("a", "b", "c"):
            np.testing.assert_allclose(late.points(key, frame), early.points(key, frame), rtol=0, atol=golden.TOL,
                                       err_msg=f"{key}, frame {frame}")
            np.testing.assert_allclose(late.style(key, frame), early.style(key, frame), rtol=0, atol=golden.TOL,
                                       err_msg=f"{key}, frame {frame}: paint")
            assert late.visible(key, frame) == early.visible(key, frame), f"{key}, frame {frame}: on screen"


# The classes whose Manim counterpart edits its subject with the subject's own `scale` and
# that draw an arrow's by its parts' maps (`_arrow.py`; their frames: `test_arrow_scale.py`).
BY_PARTS = {
    "GrowFromPoint": lambda m: GrowFromPoint(m, (1.0, 1.0, 0.0)),
    "GrowFromCenter": lambda m: GrowFromCenter(m),
    "GrowFromEdge": lambda m: GrowFromEdge(m, LEFT),
    "Indicate": lambda m: Indicate(m),
}
# Each other class whose Manim counterpart edits its subject with the subject's own `scale`,
# and whether it grows it from nothing.
OWN_SCALE = {
    "SpinInFromNothing": (lambda m: SpinInFromNothing(m), True),
    "ScaleInPlace": (lambda m: ScaleInPlace(m, 2.0), False),
    "ShrinkToCenter": (lambda m: ShrinkToCenter(m), False),
    "FadeIn": (lambda m: FadeIn(m, scale=0.5), False),
    "FadeOut": (lambda m: FadeOut(m, scale=0.5), False),
    "Wiggle": (lambda m: Wiggle(m), False),
    "Broadcast": (lambda m: Broadcast(m), False),
}


@pytest.mark.parametrize("name", list(BY_PARTS))
def test_an_arrows_own_scale_is_drawn_by_its_parts_maps_where_a_class_draws_it(name) -> None:
    """The arrow's `scale` carries the mark of one that maps each part by its own
    similarity (`scales_by_parts`), which these classes draw; a group holding an arrow
    scales its family's points (Manim's group `scale`), and builds as before."""
    from palladion import Arrow

    for subject in (Arrow((-1.0, 0.0, 0.0), (1.0, 0.0, 0.0)),
                    VGroup(Arrow((-1.0, 0.0, 0.0), (1.0, 0.0, 0.0)), Square(0.5))):
        scene = Scene(fps=FPS)
        scene.add(subject)
        scene.timeline = Sequential(BY_PARTS[name](subject))
        scene.to_wire()


@pytest.mark.parametrize("name", list(OWN_SCALE))
def test_a_subject_whose_own_scale_is_not_the_plain_map_is_refused_saying_what_carries_it(name) -> None:
    """Manim edits the subject with its own `scale`; an Arrow's keeps its tip's size and
    resets its stroke, which a transform of its nodes cannot draw. One diagnostic names
    the animation, the subject and what Manim does, says that no form carries it yet and
    which will, and for a grower names the one that builds (`GrowArrow`, from the start);
    a group that holds an arrow scales its family's points (Manim's group `scale`), and
    builds."""
    from palladion import Arrow

    make, grows = OWN_SCALE[name]
    arrow = Arrow((-1.0, 0.0, 0.0), (1.0, 0.0, 0.0))
    scene = Scene(fps=FPS)
    scene.add(arrow)
    scene.timeline = Sequential(make(arrow))
    remedy = r"No form here carries that yet: the morph to a copy edited by that `scale` will \(V5's morph forms, M3\)\."
    remedy += r" To grow an arrow from its start instead, `GrowArrow` builds" if grows else "$"
    with pytest.raises(NotImplementedError, match=rf"^{name} of <Arrow.*Manim's {name} .* with the subject's own "
                                                  rf"`scale`, and <Arrow.* is not known to be plain.*{remedy}"):
        scene.to_wire()
    held = VGroup(Arrow((-1.0, 0.0, 0.0), (1.0, 0.0, 0.0)), Square(0.5))
    scene = Scene(fps=FPS)
    scene.add(held)
    scene.timeline = Sequential(make(held))
    if name == "Wiggle":  # Manim's Wiggle scales each drawn member with its own `scale`: the arrow's too
        with pytest.raises(NotImplementedError, match=r"^Wiggle of <Arrow"):
            scene.to_wire()
    else:
        scene.to_wire()


def test_an_arrow_grows_with_grow_arrow() -> None:
    from palladion import Arrow, GrowArrow

    scene = Scene(fps=FPS)
    scene.timeline = Sequential(GrowArrow(Arrow((-1.0, 0.0, 0.0), (1.0, 0.0, 0.0))))
    scene.to_wire()


def test_an_add_with_a_run_time_leaves_what_follows_an_expression_following_it(pld_ir, tmp_path) -> None:
    """Manim's `Add` suspends no updater: a placement that follows another object keeps
    following it while the `Add` plays."""
    from palladion import Add, Parallel

    b = Square(1.0)
    a = Circle(radius=0.3)
    a.always.next_to(b, UP)
    a.node.key, b.node.key = "a", "b"
    scene = Scene(fps=FPS)
    scene.add(b)
    scene.timeline = Sequential(Wait(1 / FPS), Parallel(b.animate(run_time=0.5).shift((2.0, 0.0, 0.0)),
                                                        Add(a, run_time=0.5)), Wait(1 / FPS))
    ev = golden.Evaluated(pld_ir, scene, tmp_path)
    offset = ev.points("a", 1).mean(axis=0) - ev.points("b", 1).mean(axis=0)
    assert ev.points("b", 8).mean(axis=0)[0] > ev.points("b", 1).mean(axis=0)[0] + 0.5  # b moves during the Add
    for frame in range(1, 17):
        np.testing.assert_allclose(ev.points("a", frame).mean(axis=0) - ev.points("b", frame).mean(axis=0), offset,
                                   rtol=0, atol=golden.TOL, err_msg=f"frame {frame}")


def test_clips_written_before_the_hand_over_are_an_internal_error() -> None:
    """What a class writes is set up at the hand-over (`_base.HandOver`); written without
    it, it says so rather than walk the family while clips are written."""
    from palladion import Create

    with pytest.raises(RuntimeError, match="before the hand-over asked its _prepare"):
        Create(Square()).changes()


@pytest.mark.parametrize("cls", [FadeIn, FadeOut])
def test_a_fade_without_a_lag_fades_the_nodes_the_hand_over_found(cls) -> None:
    """The faded nodes are found at the hand-over, as the lagged members are: a member
    added to the collection afterwards is not walked while clips are written."""
    a, b = Square(), Circle()
    g = VGroup(a)
    fade = cls(g)
    fade._prepare()
    g.add(b)
    assert [c.node for c in fade.changes() if c.prop == "opacity"] == [a.node]


def test_an_override_of_scale_is_not_plain_whatever_factor_it_is_asked_with() -> None:
    """The question is the class's `scale` (one of the kernel's own plain definitions),
    not a sample call: an override that does more for some factors only (here at 0, the
    factor a grower starts from) is refused, by every class that asks."""
    from palladion import GrowFromCenter, Indicate

    class Odd(Square):
        def scale(self, scale_factor, **kwargs):
            super().scale(scale_factor, **kwargs)
            if scale_factor == 0:
                self.set_stroke(width=8)
            return self

    for make in (GrowFromCenter, Indicate):
        odd = Odd()
        scene = Scene(fps=FPS)
        scene.add(odd)
        scene.timeline = Sequential(make(odd))
        with pytest.raises(NotImplementedError, match="is not known to be plain"):
            scene.to_wire()

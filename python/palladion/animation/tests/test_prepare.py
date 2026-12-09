"""What this task's direct forms set up at the hand-over (`_prepare`), against
evaluation of the built package (`golden.py`): the family as it stands when the
timeline is handed over, never as it stood when the animation was written."""

from __future__ import annotations

import numpy as np
import pytest

from palladion import UP, Circle, CyclicReplace, Rotate, SpinInFromNothing, Square, Triangle, VGroup
from palladion.timeline import Scene, Sequential, Wait

from . import golden

FPS = 30


def _spin(g, c):
    return SpinInFromNothing(g, angle=2.0, lag_ratio=0.5, run_time=0.5), [c]


def _tilt(g, c):
    return Rotate(g, 1.0, axis=UP, lag_ratio=0.5, run_time=0.5), [g, c]


def _cycle(g, c):
    return CyclicReplace(g, c, lag_ratio=0.5, run_time=0.5), [g, c]


@pytest.mark.parametrize("make", [_spin, _tilt, _cycle], ids=["SpinInFromNothing", "Rotate off OUT", "CyclicReplace"])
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
    for frame in range(1, 17):
        for key in ("a", "b", "c"):
            np.testing.assert_allclose(late.points(key, frame), early.points(key, frame), rtol=0, atol=golden.TOL,
                                       err_msg=f"{key}, frame {frame}")


def test_a_spin_of_an_arrow_refuses_where_its_own_scale_is_not_a_scale_of_its_points() -> None:
    """Manim's start is the subject's own `scale(0)`; an Arrow's keeps its tip, which a
    scale of the node cannot draw: refused, with the kernel's message, not drawn otherwise."""
    from palladion import Arrow

    arrow = Arrow((-1.0, 0.0, 0.0), (1.0, 0.0, 0.0))
    scene = Scene(fps=FPS)
    scene.timeline = Sequential(SpinInFromNothing(arrow))
    with pytest.raises(NotImplementedError, match="reads the points of <Arrow"):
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

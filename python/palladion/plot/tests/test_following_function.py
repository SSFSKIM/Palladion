"""A plot or a surface drawn from a function that reads a value follows it in every frame;
Manim's redrawn object (`always_redraw`) stands still while an animation of it plays, its
updater suspended until the play ends (C3 AD7). The freeze holds a path's points but not a
function, so where what the function reads changes during such a play the build refuses
it by name (`Compiler._refuse_following_functions`), naming the forms that build; where
nothing it reads changes, following is holding and the scene builds."""

from __future__ import annotations

import re

import numpy as np
import pytest

from palladion import ValueTracker
from palladion import expr as X
from palladion import rate as R
from palladion.animation import ApplyMatrix, Create, FadeIn, Indicate, Uncreate
from palladion.mobject import RecordedBoxes, using_measure_provider
from palladion.plot import Axes
from palladion.timeline import Parallel, Scene, Sequential
from palladion.timeline.compile import Compiler, FollowingFunctionRefused

BOXES = RecordedBoxes(default=(-0.3, -0.35, 0.3, 0.35))
PLAYS = {"Create": Create, "Uncreate": Uncreate, "FadeIn": FadeIn, "Indicate": Indicate}

FIX = ("Manim keeps an object it animates as it stands when the play starts until the play ends (its redraw is "
       "suspended), and here a {kind} follows what it reads in every frame. Play {what} on a {kind} of numbers in its "
       "place: the same {kind} with each value its function reads written as the number it holds as the play "
       "starts{example}; or change what it reads in a play of its own, before or after {what}, in a Sequential "
       "Fix: Write the form the message names instead, which builds today.")
PLOT_EXAMPLE = (", `ax.plot(lambda x: 1.0 * x**2)` for `ax.plot(lambda x: a.get_value() * x**2)` where `a` holds 1.0 "
                "then")


def _scene(make):
    """A scene of axes, a tracker `a` at 1.0 and what `make(ax, a)` gives: (scene, the
    timeline's items it returns)."""
    with using_measure_provider(BOXES):
        ax = Axes(x_range=(-2, 2, 1), y_range=(-1, 5, 1), key="axes")
        a = ValueTracker(1.0, key="a")
        s = Scene(fps=30)
        s.add(ax, a)
        s.timeline = make(s, ax, a)
    return s


def _wire(s) -> bytes:
    with using_measure_provider(BOXES):
        return s.to_wire()


def _refusal(s) -> FollowingFunctionRefused:
    with pytest.raises(FollowingFunctionRefused) as got:
        _wire(s)
    assert got.value.code == "MANIM_FORM_UNSUPPORTED"
    return got.value


def _worded(what: str, name: str, kind: str, reads: str, example: str) -> str:
    return (rf"^.+:\d+: MANIM_FORM_UNSUPPORTED: {what} at .+:\d+ animates {re.escape(name)}, a {kind} whose function "
            rf"reads {re.escape(reads)}, which changes while {what} plays\. "
            + re.escape(FIX.format(kind=kind, what=what, example=example)) + "$")


@pytest.mark.parametrize("play", sorted(PLAYS))
def test_a_play_of_a_plot_while_what_it_reads_changes_is_refused_as_worded(play) -> None:
    def make(s, ax, a):
        g = ax.plot(lambda x: a.get_value() * x ** 2, key="g")
        s.add(g)
        return Sequential(Parallel(PLAYS[play](g, run_time=1.0), a.animate(run_time=1.0).set_value(2.0)))

    got = _refusal(_scene(make))
    assert re.match(_worded(play, "ParametricFunction 'g'", "plot", "the value of Tracker 'a'", PLOT_EXAMPLE), str(got)), \
        str(got)
    assert got.line is not None and got.file is not None and got.file.endswith("test_following_function.py")


def test_the_scenes_time_is_named_as_what_the_plot_reads() -> None:
    def make(s, ax, a):
        g = ax.plot(lambda x: x ** 2 + X.time(), key="g")
        s.add(g)
        return Sequential(Create(g, run_time=1.0))

    got = _refusal(_scene(make))
    assert re.match(_worded("Create", "ParametricFunction 'g'", "plot", "the scene's time", PLOT_EXAMPLE), str(got)), \
        str(got)


def test_a_surface_moved_while_what_it_reads_changes_is_refused_as_worded() -> None:
    from palladion import ParametricSurface
    from palladion.core import Camera
    from palladion.mobject import Mobject

    def make(s, ax, a):
        surface = ParametricSurface(lambda u, v: (u, v, a.get_value() * u * v), key="z")
        camera = Camera()
        camera.translation = (0.0, 0.0, 5.0)
        s.add(surface, Mobject(camera))
        return Sequential(Parallel(surface.animate(run_time=1.0).shift((1.0, 0.0, 0.0)),
                                   a.animate(run_time=1.0).set_value(2.0)))

    got = _refusal(_scene(make))
    played = re.match(r"^.+:\d+: MANIM_FORM_UNSUPPORTED: (\w+) at ", str(got)).group(1)
    assert re.match(_worded(played, "ParametricSurface 'z'", "surface", "the value of Tracker 'a'", ""), str(got)), \
        str(got)


@pytest.mark.parametrize("form", ["a plot of numbers in its place", "the change in a play of its own, after",
                                  "the change in a play of its own, before"])
def test_each_form_the_refusal_names_builds(form) -> None:
    def make(s, ax, a):
        if form == "a plot of numbers in its place":
            g = ax.plot(lambda x: 1.0 * x ** 2, key="g")  # the refusal's example, as worded
            s.add(g)
            return Sequential(Parallel(Create(g, run_time=1.0), a.animate(run_time=1.0).set_value(2.0)))
        g = ax.plot(lambda x: a.get_value() * x ** 2, key="g")
        s.add(g)
        change = a.animate(run_time=1.0).set_value(2.0)
        reveal = Create(g, run_time=1.0)
        return Sequential(reveal, change) if form.endswith("after") else Sequential(change, reveal)

    assert _wire(_scene(make))


@pytest.mark.parametrize("case", ["nothing it reads changes", "a runtime input", "another object is animated",
                                  "the play warps it", "the change is the play's own, of the tracker"])
def test_a_plot_whose_reads_stand_still_while_it_plays_is_not_refused(case) -> None:
    """Following is holding where nothing the function reads changes while the play runs:
    a runtime input is fixed for the render; a warp of the plot holds what it captured."""

    def make(s, ax, a):
        if case == "a runtime input":
            k = s.core.runtime_input("k", 1.0, min=0.0, max=2.0)
            g = ax.plot(lambda x: k * x ** 2, key="g")
        else:
            g = ax.plot(lambda x: a.get_value() * x ** 2, key="g")
        s.add(g)
        change = a.animate(run_time=1.0).set_value(2.0)
        if case in ("nothing it reads changes", "a runtime input"):
            return Sequential(Create(g, run_time=1.0))
        if case == "another object is animated":
            return Sequential(Parallel(Indicate(ax, run_time=1.0), change))
        if case == "the play warps it":
            return Sequential(Create(g, run_time=0.5),
                              Parallel(ApplyMatrix(np.array([[1.0, 0.5], [0.0, 1.0]]), g, run_time=1.0), change))
        return Sequential(change)

    assert _wire(_scene(make))


def _draw_points(pld_ir_build, s, frame: int) -> np.ndarray:
    from .test_reveal import _draw_points as points

    with using_measure_provider(BOXES):
        p = pld_ir_build(s)
    assert p.returncode == 0, p.stderr
    return points(pld_ir_build.snapshot_json(frame))


def test_end_to_end_the_refused_form_would_draw_another_frame_and_the_named_one_draws_manims(
        pld_ir_build, monkeypatch) -> None:
    """Through the engine, at the middle of a linear Create of the plot beside the tracker's
    move from 1 to 2: with the refusal switched off, the plot drawn follows the tracker (its
    end at x = 2 is at 1.5 * 4 = 6 units up the axes, not at 4); the plot of numbers the
    refusal names draws the part of the plot at 1.0, which is Manim's frame."""

    def scene(fn):
        def make(s, ax, a):
            g = ax.plot(fn(a), x_range=(0, 2), key="g")
            s.add(g)
            return Sequential(Parallel(Create(g, rate_func=R.linear, run_time=1.0),
                                       a.animate(run_time=1.0, rate_func=R.linear).set_value(2.0)))

        return _scene(make)

    named = _draw_points(pld_ir_build, scene(lambda a: (lambda x: 1.0 * x ** 2)), 15)
    monkeypatch.setattr(Compiler, "_refuse_following_functions", lambda self: None)
    refused = _draw_points(pld_ir_build, scene(lambda a: (lambda x: a.get_value() * x ** 2)), 15)
    assert len(named) and len(refused)
    # The same half of the range is drawn; at its end (x = 1) the plot of numbers is at y = 1,
    # the following one at y = 1.5 (the tracker halfway): a third of a unit apart or more on screen.
    assert abs(named[-1][0] - refused[-1][0]) < 1e-3
    assert abs(refused[-1][1] - named[-1][1]) > 0.3

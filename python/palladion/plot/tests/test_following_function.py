"""A plot or surface follows what its function reads during other animations.
An explicit hold that would require capturing a changing function is refused:
the freeze can hold path points but not a function."""

from __future__ import annotations

import re

import numpy as np
import pytest

from palladion import ValueTracker
from palladion import expr as X
from palladion import rate as R
from palladion.animation import ApplyMatrix, Create, FadeIn, Indicate, Uncreate
from palladion.mobject import RecordedBoxes, VMobject, using_measure_provider
from palladion.plot import Axes
from palladion.timeline import Parallel, Scene, Sequential, Wait
from palladion.timeline.animation import Animation
from palladion.timeline.compile import FollowingFunctionRefused

BOXES = RecordedBoxes(default=(-0.3, -0.35, 0.3, 0.35))
PLAYS = {"Create": Create, "Uncreate": Uncreate, "FadeIn": FadeIn, "Indicate": Indicate}

FIX = ("An explicit hold cannot capture a changing {kind} function. Omit suspend_mobject_updating=True to keep "
       "the {kind} live. Play {what} on a {kind} of numbers in its "
       "place: the same {kind} with each value its function reads written as the number it holds as the play "
       "starts{example}{other} Fix: Write the form the message names instead, which builds today.")
OTHER = "; or change what it reads in a play of its own, before or after {what}, in a Sequential"
PLOT_EXAMPLE = (", `ax.plot(lambda x: 1.0 * x**2)` for `ax.plot(lambda x: a.get_value() * x**2)` where `a` holds 1.0 "
                "then")


class _Direct(Animation):
    """Tweens a tracker's value by a clip on its node itself, beside the compiler."""

    def emit(self, compiler, interval) -> None:
        self.mobject.node.tween("value", to=(2.0, 0.0), during=interval)


def _scene(make, *, axes: bool = True):
    """A scene of a tracker `a` at 1.0, the axes (unless `axes` is False: a plot is placed
    where the axes are when it is made, and need not be drawn with them) and what
    `make(s, ax, a)` adds, its timeline what that returns."""
    with using_measure_provider(BOXES):
        ax = Axes(x_range=(-2, 2, 1), y_range=(-1, 5, 1), key="axes")
        a = ValueTracker(1.0, key="a")
        s = Scene(fps=30)
        s.add(*((ax,) if axes else ()), a)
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


def _worded(what: str, name: str, kind: str, reads: str, example: str, *, movable: bool = True) -> str:
    other = OTHER.format(what=what) if movable else ""
    return (rf"^.+:\d+: MANIM_FORM_UNSUPPORTED: {what} at .+:\d+ animates {re.escape(name)}, a {kind} whose function "
            rf"reads {re.escape(reads)}, which changes while {what} plays\. "
            + re.escape(FIX.format(kind=kind, what=what, example=example, other=other)) + "$")


@pytest.mark.parametrize("play", sorted(PLAYS))
def test_an_explicit_hold_of_a_plot_while_what_it_reads_changes_is_refused_as_worded(play) -> None:
    def make(s, ax, a):
        g = ax.plot(lambda x: a.get_value() * x ** 2, key="g")
        s.add(g)
        return Sequential(Parallel(PLAYS[play](g, suspend_mobject_updating=True), a.animate(run_time=1.0).set_value(2.0)))

    got = _refusal(_scene(make))
    assert re.match(_worded(play, "ParametricFunction 'g'", "plot", "the value of Tracker 'a'", PLOT_EXAMPLE), str(got)), \
        str(got)
    assert got.line is not None and got.file is not None and got.file.endswith("test_following_function.py")


def test_the_scenes_time_is_named_as_what_the_plot_reads() -> None:
    def make(s, ax, a):
        g = ax.plot(lambda x: x ** 2 + X.time(), key="g")
        s.add(g)
        return Sequential(Create(g, suspend_mobject_updating=True))

    got = _refusal(_scene(make))
    assert re.match(_worded("Create", "ParametricFunction 'g'", "plot", "the scene's time", PLOT_EXAMPLE,
                            movable=False), str(got)), str(got)


@pytest.mark.parametrize("case", ["a warp of it starts after the play ends", "a raw clip on what it reads"])
def test_a_change_the_tree_does_not_order_or_record_is_refused(case) -> None:
    """A warp holds the plot only from its own start on; a clip on the tracker the timeline
    did not write (an animation's own core tween) changes what the plot reads as well."""

    def make(s, ax, a):
        g = ax.plot(lambda x: a.get_value() * x ** 2, key="g")
        s.add(g)
        if case == "a raw clip on what it reads":
            return Sequential(Parallel(Indicate(g, suspend_mobject_updating=True), _Direct(a, run_time=1.0)))
        return Sequential(Parallel(Indicate(g, suspend_mobject_updating=True), a.animate(run_time=1.0).set_value(2.0),
                                   Sequential(Wait(2.0), ApplyMatrix(np.array([[1.0, 0.5], [0.0, 1.0]]), g,
                                                                     run_time=1.0))))

    got = _refusal(_scene(make))
    assert re.match(_worded("Indicate", "ParametricFunction 'g'", "plot", "the value of Tracker 'a'", PLOT_EXAMPLE),
                    str(got)), str(got)


def test_a_plot_driven_by_the_scenes_time_is_told_the_plot_of_numbers_alone() -> None:
    """With the time among what moves it, a change moved into a play of its own would not
    stop it moving: the message names the plot of numbers alone."""

    def make(s, ax, a):
        g = ax.plot(lambda x: a.get_value() * x ** 2 + X.time(), key="g")
        s.add(g)
        return Sequential(Parallel(Create(g, suspend_mobject_updating=True), a.animate(run_time=1.0).set_value(2.0)))

    got = _refusal(_scene(make))
    assert re.match(_worded("Create", "ParametricFunction 'g'", "plot", "the value of Tracker 'a', the scene's time",
                            PLOT_EXAMPLE, movable=False), str(got)), str(got)


@pytest.mark.parametrize("case", ["a raw clip in a later play", "a warp on its lagged group's clock"])
def test_a_change_placed_apart_from_the_suspension_is_not_refused(case) -> None:
    """A raw clip on the tracker in a play the tree orders after the suspension does not move
    the plot during it; a warp written on a lagged group's clock captures the plot at the
    group's start, where the group's suspension starts."""
    from palladion.timeline import LaggedStart

    def make(s, ax, a):
        if case == "a raw clip in a later play":
            g = ax.plot(lambda x: a.get_value() * x ** 2, key="g")
            s.add(g)
            return Sequential(Indicate(g, suspend_mobject_updating=True), _Direct(a, run_time=1.0))
        g = ax.plot(lambda x: x ** 2 + X.time(), key="g")
        s.add(g)
        return Sequential(LaggedStart(Wait(1.0), ApplyMatrix(np.array([[1.0, 0.5], [0.0, 1.0]]), g, run_time=1.0),
                                      lag_ratio=1.0))

    assert _wire(_scene(make))


@pytest.mark.parametrize("shape", ["a tween to the value it holds", "a move of a coordinate it does not read"])
def test_the_logged_false_refusals_name_forms_that_build_as_worded(shape) -> None:
    """Two shapes are refused although they would draw Manim's frames (tech debt, issue #2: the
    refusal asks whether a property is written during the play, not whether the component the
    function reads changes); no owner scene reaches either. Each form the message names builds."""
    from palladion import Dot

    def make(form):
        def scene(s, ax, a):
            d = Dot(key="d")
            s.add(d)
            if shape == "a tween to the value it holds":
                read, change = (lambda: a.get_value()), a.animate(run_time=1.0).set_value(1.0)
            else:
                read, change = (lambda: d.node.read("translation", 0)), d.animate(run_time=1.0).shift((0.0, 1.0, 0.0))
            if form == "a plot of numbers in its place":
                g = ax.plot(lambda x: 1.0 * x ** 2 if shape.startswith("a tween") else 0.0 * x ** 2, key="g")
            else:
                g = ax.plot(lambda x: read() * x ** 2, key="g")
            s.add(g)
            reveal = Create(g, suspend_mobject_updating=True)
            if form == "the change in a play of its own":
                return Sequential(reveal, change)
            return Sequential(Parallel(reveal, change))

        return _scene(scene)

    got = str(_refusal(make("as written")))
    assert "Play Create on a plot of numbers in its place" in got
    assert "or change what it reads in a play of its own, before or after Create, in a Sequential" in got
    assert _wire(make("a plot of numbers in its place"))
    assert _wire(make("the change in a play of its own"))


class _RawHold(Animation):
    """Holds a node's geometry by a released identity warp of its own, beside the compiler."""

    def emit(self, compiler, interval) -> None:
        self.mobject.node.warp(lambda p, x, y: (x, y), during=interval, release=True)


@pytest.mark.parametrize("warp", ["ApplyMatrix", "ApplyWave", "ApplyPointwiseFunction"])
def test_a_warp_of_a_following_plot_is_released_as_manims_redraw_drops_it(warp) -> None:
    """Manim redraws the plot from its function when the play ends: the warp shows while it
    plays and is gone after, so its clip is released (from its end the plot follows again)."""
    from palladion import ApplyPointwiseFunction, ApplyWave
    from palladion.ir import schema_fb as fb
    from palladion.timeline.tests.wiremodel import Model

    def make(s, ax, a):
        g = ax.plot(lambda x: a.get_value() * x ** 2, key="g")
        s.add(g)
        play = {"ApplyMatrix": lambda: ApplyMatrix(np.array([[1.0, 0.5], [0.0, 1.0]]), g),
                "ApplyWave": lambda: ApplyWave(g),
                "ApplyPointwiseFunction": lambda: ApplyPointwiseFunction(lambda p: p + np.array([1.0, 0.0, 0.0]), g)}
        return Sequential(play[warp](), a.animate(run_time=1.0).set_value(2.0))

    m = Model(_wire(_scene(make, axes=False)))
    clips = m.clips(m.node("g"), fb.PropertyId.Geometry)
    assert clips and all(c.release for c in clips)


def test_a_released_warp_that_ends_before_the_play_does_not_hold_it() -> None:
    """A warp that holds nothing from its end, ordered before the play, leaves the plot
    following what it reads during the play: refused."""

    def make(s, ax, a):
        g = ax.plot(lambda x: a.get_value() * x ** 2, key="g")
        s.add(g)
        return Sequential(_RawHold(g, run_time=0.5), Parallel(Indicate(g, suspend_mobject_updating=True),
                                                              a.animate(run_time=1.0).set_value(2.0)))

    _refusal(_scene(make))


def test_a_change_the_solve_puts_after_the_play_is_not_refused(pld_ir_build) -> None:
    """An explicit hold suspends the plot over its own run: a change of what it
    reads on another branch, which the solved frames put after that run, is not refused."""

    def make(s, ax, a):
        g = ax.plot(lambda x: a.get_value() * x ** 2, key="g")
        s.add(g)
        return Sequential(Parallel(Create(g, suspend_mobject_updating=True), Sequential(Wait(2.0),
                                                                        a.animate(run_time=1.0).set_value(2.0))))

    with using_measure_provider(BOXES):
        p = pld_ir_build(_scene(make))
    assert p.returncode == 0, p.stderr


def test_an_explicit_hold_of_a_changing_surface_is_refused_as_worded() -> None:
    from palladion import ParametricSurface
    from palladion.core import Camera
    from palladion.mobject import Mobject

    def make(s, ax, a):
        surface = ParametricSurface(lambda u, v: (u, v, a.get_value() * u * v), key="z")
        camera = Camera()
        camera.translation = (0.0, 0.0, 5.0)
        s.add(surface, Mobject(camera))
        return Sequential(Parallel(surface.animate(suspend_mobject_updating=True).shift((1.0, 0.0, 0.0)),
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
            return Sequential(Parallel(Create(g, suspend_mobject_updating=True), a.animate(run_time=1.0).set_value(2.0)))
        g = ax.plot(lambda x: a.get_value() * x ** 2, key="g")
        s.add(g)
        change = a.animate(run_time=1.0).set_value(2.0)
        reveal = Create(g, suspend_mobject_updating=True)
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
            return Sequential(Create(g, suspend_mobject_updating=True))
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


def test_create_draws_the_live_parabola_at_the_current_reveal_endpoint(pld_ir_build) -> None:
    """Halfway, x = 1 at the reveal tip, and the live coefficient is 1.5, not its initial 1."""
    def scene(fn):
        def make(s, ax, a):
            g = ax.plot(fn(a), x_range=(0, 2), key="g")
            s.add(g)
            return Sequential(Parallel(Create(g, rate_func=R.linear, run_time=1.0),
                                       a.animate(run_time=1.0, rate_func=R.linear).set_value(2.0)))

        return _scene(make, axes=False)  # the plot is the snapshot's one stroked path

    still = _draw_points(pld_ir_build, scene(lambda a: (lambda x: 1.5 * x ** 2)), 15)
    live = _draw_points(pld_ir_build, scene(lambda a: (lambda x: a.get_value() * x ** 2)), 15)
    assert len(still) and len(live)
    np.testing.assert_allclose(live[-1], still[-1], atol=1e-3)


@pytest.mark.parametrize("duration,parallel", [(0., False), (.5, False), (.5, True)])
def test_a_settled_capture_breaks_the_plots_dependency_on_the_old_driver(pld_ir_build, duration, parallel):
    def make(s, ax, a):
        saved = ValueTracker(a.value)
        g = ax.plot(lambda x: saved.value * x, x_range=(0, 2))
        s.add(saved, g)
        reveal = Parallel(Create(g, rate_func=R.linear, suspend_mobject_updating=True),
                          a.animate(run_time=1.).set_value(3.))
        if parallel:
            return Parallel(saved.animate(run_time=duration).set_value(2.), Sequential(Wait(1.), reveal))
        return Sequential(a.animate(run_time=1.).set_value(2.),
                          saved.animate(run_time=duration).set_value(a.value), reveal)

    def still(s, ax, a):
        g = ax.plot(lambda x: 2*x, x_range=(0, 2))
        s.add(g)
        return Create(g, rate_func=R.linear)

    expected = _draw_points(pld_ir_build, _scene(still, axes=False), 15)
    midpoint = 45 if parallel else 45 + round(30 * duration)
    actual = _draw_points(pld_ir_build, _scene(make, axes=False), midpoint)
    assert len(expected)
    np.testing.assert_allclose(actual, expected, atol=1e-6)


def test_a_held_path_still_sees_a_direct_tween_after_a_tracker_assignment(pld_ir_build):
    saved = ValueTracker(X.time())
    line = VMobject(expression_points=True).set_points_as_corners([[0, 0, 0], [saved.value, 0, 0]])
    s = Scene(fps=30, frame_clock="exact")
    s.add(saved, line)
    s.timeline = Sequential(saved.animate(run_time=1.).set_value(1.),
                            Parallel(Create(line, rate_func=R.linear, suspend_mobject_updating=True),
                                     _Direct(saved, run_time=1.)), Wait(0.1))
    # Half of the captured unit line, not half of the line now 1.5 units long.
    assert _draw_points(pld_ir_build, s, 45)[-1, 0] == pytest.approx(0.5)
    assert _draw_points(pld_ir_build, s, 60)[-1, 0] == pytest.approx(2.)


@pytest.mark.parametrize("when", ["during", "later"])
def test_a_tracker_write_does_not_excuse_moving_geometry_before_it_settles(when):
    def make(s, ax, a):
        saved = ValueTracker(a.value)
        g = ax.plot(lambda x: saved.value * x, x_range=(0, 2))
        s.add(saved, g)
        draw = Create(g, suspend_mobject_updating=True)
        write = saved.animate(run_time=1.).set_value(4.)
        if when == "during":
            return Sequential(saved.animate(run_time=0).set_value(2.), Parallel(write, draw))
        return Sequential(Parallel(a.animate(run_time=1.).set_value(3.), draw), write)

    with pytest.raises(FollowingFunctionRefused):
        _wire(_scene(make, axes=False))

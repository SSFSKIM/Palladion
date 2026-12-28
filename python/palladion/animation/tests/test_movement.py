"""Manim's movement animations against evaluation of the built package (`golden.py`)."""

from __future__ import annotations

import pytest

import palladion
from palladion.timeline import Parallel, Scene, Sequential

from . import golden
from ..movement import WALKS_BUILT_SHAPE, WALKS_WHOLE_PATH

# The compile plans each move (`_plan`: whether its path may change during it).
CASES = golden.load("v5_movement")


@pytest.mark.parametrize("case", CASES, ids=[c["name"] for c in CASES])
def test_the_evaluated_package_equals_manim_at_every_frame(case, pld_ir, tmp_path) -> None:
    golden.compare(case, pld_ir, tmp_path)


def _dot_and_path():
    path = palladion.VMobject().set_points_as_corners([(-2, 0, 0), (0, 1, 0), (2, 0, 0)])
    return palladion.Dot(), path


def test_a_move_beside_a_create_of_its_path_is_refused() -> None:
    dot, path = _dot_and_path()
    scene = Scene(fps=30)
    scene.add(dot)
    scene.timeline = Sequential(Parallel(palladion.Create(path), palladion.MoveAlongPath(dot, path)))
    with pytest.raises(Exception, match=WALKS_WHOLE_PATH[:60]):
        scene.to_wire()


def test_a_move_after_an_uncreate_of_its_path_is_refused() -> None:
    uncreate = palladion.Uncreate
    dot, path = _dot_and_path()
    scene = Scene(fps=30)
    scene.add(dot, path)
    scene.timeline = Sequential(uncreate(path), palladion.MoveAlongPath(dot, path))
    with pytest.raises(Exception, match=WALKS_WHOLE_PATH[:60]):
        scene.to_wire()


def test_a_move_after_a_create_of_its_path_builds() -> None:
    """The check refuses only what leaves the walked path partial: a Create that ends
    before the move leaves its trim at [0, 1]."""
    dot, path = _dot_and_path()
    scene = Scene(fps=30)
    scene.add(dot)
    scene.timeline = Sequential(palladion.Create(path), palladion.MoveAlongPath(dot, path))
    scene.to_wire()


def test_a_move_after_a_reveal_that_overshoots_its_path_builds() -> None:
    """The control of the trim refusal by coverage: a lagged Create whose rate function
    overshoots leaves the path's trim_end at 2, which draws (and walks) the whole path."""
    dot, path = _dot_and_path()
    scene = Scene(fps=30)
    scene.add(dot)
    scene.timeline = Sequential(palladion.Create(palladion.VGroup(path, palladion.Square()), rate_func=lambda t: t),
                                palladion.MoveAlongPath(dot, path))
    scene.to_wire()


def test_a_create_of_a_member_of_the_path_beside_the_move_builds() -> None:
    """Only the path's own curves are walked: an arrow's tip, a member with a node of its
    own, may be revealed beside the move."""
    dot, arrow = palladion.Dot(), palladion.Arrow([-2.0, 0.0, 0.0], [2.0, 1.0, 0.0])
    scene = Scene(fps=30)
    scene.add(dot, arrow)
    scene.timeline = Sequential(Parallel(palladion.Create(arrow.tip), palladion.MoveAlongPath(dot, arrow)))
    scene.to_wire()


def _bend(x, y, z, t):
    return (x, y + t * x, z)


@pytest.mark.parametrize("order", ["before", "beside"])
def test_a_move_after_or_beside_a_warp_of_its_path_is_refused(order) -> None:
    """The move walks the points Python holds; Manim walks the shape a warp left on the path. (One along the old name of
    a path that was replaced: `timeline/tests/test_members.py`.)"""
    dot, path = _dot_and_path()
    scene = Scene(fps=30)
    scene.add(dot, path)
    shaper, move = palladion.Homotopy(_bend, path), palladion.MoveAlongPath(dot, path)
    scene.timeline = Sequential(shaper, move) if order == "before" else Sequential(Parallel(shaper, move))
    with pytest.raises(NotImplementedError, match=f"{WALKS_BUILT_SHAPE[:60]}.*Homotopy"):
        scene.to_wire()


@pytest.mark.parametrize("group", [Sequential, palladion.Succession])
@pytest.mark.parametrize("change", ["Homotopy", "ReplacementTransform"])
def test_a_move_before_a_change_of_its_paths_shape_builds(change, group) -> None:
    """The control of the refusal above: the move ends before the change starts, in a
    Sequential or in one Succession (whose own replaces() are its members', not its)."""
    dot, path = _dot_and_path()
    scene = Scene(fps=30)
    scene.add(dot, path)
    shaper = (palladion.Homotopy(_bend, path) if change == "Homotopy"
              else palladion.ReplacementTransform(path, palladion.Circle()))
    scene.timeline = Sequential(group(palladion.MoveAlongPath(dot, path), shaper))
    scene.to_wire()


@pytest.mark.parametrize("answer", [False, True], ids=["the path stays", "the path may move"])
def test_the_path_is_read_at_each_instant_only_where_it_may_move_during_the_move(answer) -> None:
    from palladion.timeline.composition import _live

    dot, path = _dot_and_path()
    scene = Scene(fps=30)
    scene.add(dot, path)
    move = palladion.MoveAlongPath(dot, path)
    move._prepare()  # as the scene's hand-over does, then the compile's plan
    move._plan(golden.Planner(answer))
    assert [_live(c) for c in move.changes()] == [answer]


def test_a_move_along_a_path_whose_points_are_the_builds_is_refused_when_planned() -> None:
    dot, text = palladion.Dot(), palladion.Text("a")
    move = palladion.MoveAlongPath(dot, text)
    with pytest.raises(NotImplementedError, match="its geometry is the build's"):
        move._plan(golden.Planner(False))


def test_a_layout_items_path_is_read_where_the_layout_placed_it_captured_at_the_moves_start(pld_ir, tmp_path) -> None:
    """A layout container's item has no as-built reading (its slot is placed at build):
    the move reads its world transform as the evaluator gives it, captured at the move's
    start, and walks Manim's table of its points under it."""
    import numpy as np

    from palladion.layout import Flex
    from palladion.rate import smooth
    from palladion.timeline import Wait
    from palladion.timeline.composition import _live

    from palladion.mobject.proportion import curve_lengths, point_at

    dot, path = _dot_and_path()
    dot.node.key, path.node.key = "dot", "path"
    row = Flex(palladion.Square(side_length=0.5), path, gap=0.3, key="row").shift((0.4, -0.7, 0.0))
    scene = Scene(fps=30)
    scene.add(dot, row)
    move = palladion.MoveAlongPath(dot, path)
    move._prepare()  # as the scene's hand-over does, then the compile's plan
    move._plan(golden.Planner(False))
    assert move._as_built is None and [_live(c) for c in move.changes()] == [False]
    start, centre = np.array([float(c) for c in dot.node.translation]), np.asarray(dot.get_center(), dtype=float)
    scene.timeline = Sequential(Wait(1 / 30), move, Wait(1 / 30))
    ev = golden.Evaluated(pld_ir, scene, tmp_path)
    w = golden._hex(ev.node("path", 1)["world"]).reshape(4, 4).T  # column-major
    assert np.any(w[:3, 3] != 0)  # the layout placed it
    curves = path._local_points(False) @ w[:3, :3].T + w[:3, 3]
    lengths = curve_lengths(curves)
    for k in range(31):
        expected = start + np.asarray(point_at(curves, smooth(k / 30), lengths), dtype=float) - centre
        np.testing.assert_allclose(ev.prop("dot", "translation", 1 + k), expected, rtol=0, atol=golden.TOL,
                                   err_msg=f"frame {k}")


@pytest.mark.parametrize("sampled", [False, True])
@pytest.mark.parametrize("moves", ["still", "moved before", "moves meanwhile"])
def test_a_move_along_a_plot_stays_on_it_at_an_even_pace(sampled, moves, pld_ir, tmp_path) -> None:
    import numpy as np

    from palladion.rate import linear

    ax = palladion.Axes(x_range=(0, 4), y_range=(0, 8), x_length=6, y_length=4)
    curve = ax.plot(lambda x: x * x / 2, x_range=(0, 4), **({"samples": 201} if sampled else {}))
    dot, plot = palladion.Dot(key="dot"), palladion.VGroup(ax, curve)
    s = Scene(fps=30)
    s.add(plot, dot)
    if moves == "moved before":
        s.play(plot.animate(run_time=.1).shift((0, 1, 0)))
    s.play(palladion.MoveAlongPath(dot, curve, rate_func=linear), *(
        [plot.animate(rate_func=linear).shift((0, 1, 0))] if moves == "moves meanwhile" else []))
    ev = golden.Evaluated(pld_ir, s, tmp_path)
    first = 3 if moves == "moved before" else 0
    at = np.array([np.asarray(ev.points("dot", first + k))[:, :2].mean(axis=0) for k in range(31)])
    at[:, 1] -= 1. if moves == "moved before" else np.arange(31) / 30 if moves == "moves meanwhile" else 0.
    x = at[:, 0] / 1.5 + 2  # where the axes were made: x from -3 to 3, y from -2 to 2
    np.testing.assert_allclose(at[:, 1], x * x / 4 - 2, atol=2e-3)
    np.testing.assert_allclose((x[0], x[-1]), (0, 4), atol=1e-6)
    steps = np.hypot(*np.diff(at, axis=0).T)
    assert steps.max() / steps.min() < 1.01


@pytest.mark.parametrize("axes", [True, False])
@pytest.mark.parametrize("drawn", ["before", "after"])
def test_a_move_along_a_plot_that_changes_says_what_to_write(axes, drawn, pld_ir, tmp_path) -> None:
    """The form it names, taken from the message, stays on the curve while the curve changes and
    moves, written before the plays or after one."""
    import re

    import numpy as np

    P = palladion
    k, x, u = P.ValueTracker(1.), P.ValueTracker(0.), P.ValueTracker(0.)
    ax = P.Axes(x_range=(0, 4), y_range=(0, 8), x_length=4, y_length=4)
    curve = ax.plot(lambda t: k.value * t) if axes else P.ParametricFunction(lambda t: (t, k.value * t / 2, 0), t_range=(0, 4))
    plot, dot = P.VGroup(ax, curve), P.Dot()
    s = Scene(fps=10)
    s.add(ax, k, x, u, dot, curve)
    s.play(P.MoveAlongPath(dot, curve))
    with pytest.raises(NotImplementedError, match=r"at .*test_movement.py:\d+ along .*follows a value") as said:
        s.to_wire()
    form = re.search(r"dot = (P\.Dot\(.*?\))`", str(said.value))[1]

    k, x, u = P.ValueTracker(1.), P.ValueTracker(0.), P.ValueTracker(0.)
    ax = P.Axes(x_range=(0, 4), y_range=(0, 8), x_length=4, y_length=4)
    curve = ax.plot(lambda t: k.value * t) if axes else P.ParametricFunction(lambda t: (t, k.value * t / 2, 0), t_range=(0, 4))
    plot, s = P.VGroup(ax, curve), Scene(fps=10)
    s.add(k, x, u, ax)
    here = dict(P=P, ax=ax, curve=curve, x=x, u=u)
    dot = eval(form, here) if drawn == "before" else None
    s.play(P.Create(curve))
    dot = dot or eval(form, here)
    dot.node.key = "dot"
    s.play(P.Add(dot))
    s.play(k.animate.set_value(2.), x.animate.set_value(3.), u.animate.set_value(.75), plot.animate.shift((1, 1, 0)))
    ev = golden.Evaluated(pld_ir, s, tmp_path)
    start = np.array([-2., -2.]) if axes else np.zeros(2)
    at = np.asarray(ev.points("dot", len(ev.frames) - 1))[:, :2].mean(axis=0)
    np.testing.assert_allclose(at, start + [3 + 1, 3 + 1], atol=1e-6)


@pytest.mark.parametrize("given", ["a place", "a turn", "a size", "a place and a turn"])
def test_a_move_takes_its_subject_off_the_value_that_places_it(given, pld_ir, tmp_path) -> None:
    """The middle runs along the path and stays at its end, whatever the value does since."""
    import numpy as np

    P, s, k = palladion, Scene(fps=10), palladion.ValueTracker(.7)
    x = P.Square(1., key="x")
    if "place" in given:
        x.shift((k.value, 0, 0))
    if "turn" in given:
        x.rotate(k.value, about_point=(.4, 0, 0))
    if "size" in given:
        x.scale(k.value, about_point=(.4, 0, 0))
    s.add(k, x)
    s.play(P.MoveAlongPath(x, P.Line(P.ORIGIN, (1, 2, 0)), run_time=.4, rate_func=P.linear), k.animate(run_time=.4).set_value(1.))
    s.play(k.animate(run_time=.2).set_value(1.7))
    s.wait(.1)
    ev = golden.Evaluated(pld_ir, s, tmp_path)
    for frame in range(len(ev.frames)):
        pts, p = ev.points("x", frame), min(frame / 4, 1.)
        np.testing.assert_allclose((pts.min(0) + pts.max(0)) / 2, (p, 2 * p, 0), atol=1e-6)


def test_a_dot_that_goes_round_a_circle_and_then_round_nothing(pld_ir, tmp_path) -> None:
    """Where the dot is on every frame, by numbers: the circle is there before the dot goes round it, and the dot is taken round a
    point after that."""
    import numpy as np

    import palladion as P

    s = P.Scene(fps=30)
    circle, dot = P.Circle(radius=1, key="circle"), P.Dot(key="dot", z_index=1)
    s.add(P.Line((3, 0, 0), (5, 0, 0)), dot)
    s.play(P.GrowFromCenter(circle))
    s.play(dot.animate.move_to(circle.get_right()))
    s.play(P.MoveAlongPath(dot, circle, run_time=2, rate_func=P.linear))
    s.play(P.Rotating(dot, about_point=(2, 0, 0), run_time=1.5))
    s.wait(1)
    ev = golden.Evaluated(pld_ir, s, tmp_path)

    def at(f) -> tuple:
        if f < 60:
            return P.smooth(max(f - 30, 0) / 30), 0.
        turn = 2 * np.pi * (f - 60) / 60 if f < 120 else 2 * np.pi * min((f - 120) / 45, 1.)
        return (np.cos(turn), np.sin(turn)) if f < 120 else (2 - np.cos(turn), -np.sin(turn))

    for f in range(len(ev.frames)):
        points = ev.points("dot", f)[:, :2]
        assert np.allclose((points.min(0) + points.max(0)) / 2, at(f), atol=2e-3), f

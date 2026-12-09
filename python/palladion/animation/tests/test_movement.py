"""Manim's movement animations against evaluation of the built package (`golden.py`)."""

from __future__ import annotations

import pytest

import palladion
from palladion.timeline import Parallel, Scene, Sequential

from . import golden
from ..movement import WALKS_WHOLE_PATH

# The ruling on a position that follows something under a move that suspends nothing
# (it keeps following) is V3's compile's to apply: until its head lands, this case waits.
FOLLOWED = "A dot whose position follows a tracker the timeline changes"
CASES = [pytest.param(c, id=c["name"], marks=pytest.mark.xfail(
    strict=True, reason="V3's compile: an animation that suspends nothing writes no clip on a followed property"))
    if c["name"] == FOLLOWED else pytest.param(c, id=c["name"]) for c in golden.load("v5_movement")]


# Cases where nothing moves the path during the move: the compile's plan says so (here a
# stand-in for it), and the move reads the path once, at its start.
UNMOVED = {"Along subpaths apart under an owner placed on the scene, landing on their boundary",
           "Along a ring an earlier animation moved and turned", "Two dots along one ring, lagged",
           "A short move in a group beside a longer turn of something else"}


@pytest.mark.parametrize("case", CASES)
def test_the_evaluated_package_equals_manim_at_every_frame(case, pld_ir, tmp_path) -> None:
    golden.compare(case, pld_ir, tmp_path, compiler=golden.Planner(False) if case["name"] in UNMOVED else None)


def _dot_and_path():
    path = palladion.VMobject().set_points_as_corners([(-2, 0, 0), (0, 1, 0), (2, 0, 0)])
    return palladion.Dot(), path


@pytest.mark.xfail(strict=True, reason="the compile's check of `_reads_whole` (agreed with V3) is not in the kernel yet")
def test_a_move_beside_a_create_of_its_path_is_refused() -> None:
    dot, path = _dot_and_path()
    scene = Scene(fps=30)
    scene.add(dot)
    scene.timeline = Sequential(Parallel(palladion.Create(path), palladion.MoveAlongPath(dot, path)))
    with pytest.raises(Exception, match=WALKS_WHOLE_PATH[:60]):
        scene.to_wire()


@pytest.mark.xfail(strict=True, reason="the compile's check of `_reads_whole` (agreed with V3) is not in the kernel yet")
def test_a_move_after_an_uncreate_of_its_path_is_refused() -> None:
    uncreate = getattr(palladion, "Uncreate", None)
    if uncreate is None:
        pytest.skip("Uncreate is task 4's (V5's reveals) and is not on this branch")
    dot, path = _dot_and_path()
    scene = Scene(fps=30)
    scene.add(dot, path)
    scene.timeline = Sequential(uncreate(path), palladion.MoveAlongPath(dot, path))
    with pytest.raises(Exception, match=WALKS_WHOLE_PATH[:60]):
        scene.to_wire()


def test_the_move_names_the_path_it_walks_whole() -> None:
    dot, path = _dot_and_path()
    assert palladion.MoveAlongPath(dot, path)._reads_whole() is path


@pytest.mark.parametrize("answer", [None, False, True], ids=["unplanned", "the path stays", "the path may move"])
def test_the_path_is_read_at_each_instant_only_where_it_may_move_during_the_move(answer) -> None:
    from palladion.timeline.composition import _live

    dot, path = _dot_and_path()
    scene = Scene(fps=30)
    scene.add(dot, path)
    move = palladion.MoveAlongPath(dot, path)
    if answer is not None:
        move._plan(golden.Planner(answer))
    move._prepare()  # as the scene's hand-over does
    assert [_live(c) for c in move.changes()] == [answer is not False]


@pytest.mark.parametrize("planned", [False, True], ids=["unplanned", "planned"])
def test_a_move_along_a_path_whose_points_are_the_builds_is_refused_planned_or_not(planned) -> None:
    dot, text = palladion.Dot(), palladion.Text("a")
    scene = Scene(fps=30)
    scene.add(dot, text)
    move = palladion.MoveAlongPath(dot, text)
    with pytest.raises(NotImplementedError, match="its geometry is the build's"):
        if planned:
            move._plan(golden.Planner(False))
        move._prepare()  # as the scene's hand-over does
        move.changes()


def test_a_layout_items_path_is_read_where_the_layout_placed_it_captured_at_the_moves_start(pld_ir, tmp_path) -> None:
    """A layout container's item has no as-built reading (its slot is placed at build):
    the move reads its world transform as the evaluator gives it, captured at the move's
    start, and walks Manim's table of its points under it."""
    import numpy as np

    from palladion.layout import Flex
    from palladion.rate import smooth
    from palladion.timeline import Wait
    from palladion.timeline.composition import _live

    from .._proportion import curve_lengths, point_at

    dot, path = _dot_and_path()
    dot.node.key, path.node.key = "dot", "path"
    row = Flex(palladion.Square(side_length=0.5), path, gap=0.3, key="row").shift((0.4, -0.7, 0.0))
    scene = Scene(fps=30)
    scene.add(dot, row)
    move = palladion.MoveAlongPath(dot, path)
    move._plan(golden.Planner(False))
    move._prepare()  # as the scene's hand-over does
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

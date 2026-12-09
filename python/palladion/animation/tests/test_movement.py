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


@pytest.mark.parametrize("case", CASES)
def test_the_evaluated_package_equals_manim_at_every_frame(case, pld_ir, tmp_path) -> None:
    golden.compare(case, pld_ir, tmp_path)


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

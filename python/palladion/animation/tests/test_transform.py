"""Manim's tween-shaped transforms against evaluation of the built package (`golden.py`)."""

from __future__ import annotations

import pytest

from . import golden
from .hand_over import hand_over

CASES = golden.load("v5_transform")


@pytest.mark.parametrize("case", CASES, ids=[c["name"] for c in CASES])
def test_the_evaluated_package_equals_manim_at_every_frame(case, pld_ir, tmp_path) -> None:
    golden.compare(case, pld_ir, tmp_path)



def test_a_second_swap_starts_where_the_first_left_and_brings_both_back(pld_ir, tmp_path) -> None:
    """What `CyclicReplace` reads (the centres) is read when it starts: a second swap of
    the objects the first moved puts each back where it began."""
    import numpy as np

    from palladion import Square, Swap
    from palladion.timeline import Scene, Sequential, Wait

    # Squares: the mean of a square's points is its centre.
    a, c = Square(1.0).shift((-2.0, 0.5, 0.0)), Square(0.5).shift((0.5, 2.0, 0.0))
    a.node.key, c.node.key = "a", "c"
    scene = Scene(fps=30)
    scene.add(a, c)
    scene.timeline = Sequential(Wait(1 / 30), Swap(a, c, run_time=0.5), Swap(a, c, path_arc=-1.0, run_time=0.5),
                                Wait(1 / 30))
    hand_over(scene)
    ev = golden.Evaluated(pld_ir, scene, tmp_path)
    for key, other in (("a", "c"), ("c", "a")):
        np.testing.assert_allclose(ev.points(key, 16).mean(axis=0), ev.points(other, 0).mean(axis=0), rtol=0,
                                   atol=golden.TOL)
        np.testing.assert_allclose(ev.points(key, 31), ev.points(key, 0), rtol=0, atol=golden.TOL)

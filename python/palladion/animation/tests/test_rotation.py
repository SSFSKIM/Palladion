"""Manim's rotation animations against evaluation of the built package (`golden.py`)."""

from __future__ import annotations

import pytest

from . import golden
from .hand_over import hand_over

CASES = golden.load("v5_rotation")


@pytest.mark.parametrize("case", CASES, ids=[c["name"] for c in CASES])
def test_the_evaluated_package_equals_manim_at_every_frame(case, pld_ir, tmp_path) -> None:
    golden.compare(case, pld_ir, tmp_path)


def test_a_turn_out_of_the_plane_after_one_in_it_turns_what_the_first_left(pld_ir, tmp_path) -> None:
    """What `Rotate` reads (the centre) is read when it starts: a square turned in the
    plane, then out of it by a half turn about UP through its centre, then back by a half
    turn about UP, ends where the first turn left it."""
    import numpy as np

    from palladion import UP, Rotate, Square
    from palladion.timeline import Scene, Sequential, Wait

    sq = Square(1.5).shift((1.0, 0.5, 0.0))
    sq.node.key = "sq"
    scene = Scene(fps=30)
    scene.add(sq)
    scene.timeline = Sequential(Wait(1 / 30), Rotate(sq, 0.7, run_time=0.5), Rotate(sq, np.pi, axis=UP, run_time=0.5),
                                Rotate(sq, -np.pi, axis=UP, run_time=0.5), Wait(1 / 30))
    hand_over(scene)
    ev = golden.Evaluated(pld_ir, scene, tmp_path)
    turned = ev.points("sq", 16)
    flipped = ev.points("sq", 31)
    centre = turned.mean(axis=0)
    np.testing.assert_allclose(flipped, centre + (turned - centre) * (-1.0, 1.0, -1.0), rtol=0, atol=golden.TOL)
    np.testing.assert_allclose(ev.points("sq", 46), turned, rtol=0, atol=golden.TOL)

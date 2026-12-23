"""Manim's rotation animations against evaluation of the built package (`golden.py`)."""

from __future__ import annotations

import pytest

from . import golden

# Manim's `Rotating` ignores a lag; here it starts the members one after another (`test_lag.py`).
CASES = [c for c in golden.load("v5_rotation") if "Manim's turn takes none" not in c["name"]]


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
    ev = golden.Evaluated(pld_ir, scene, tmp_path)
    turned = ev.points("sq", 16)
    flipped = ev.points("sq", 31)
    centre = turned.mean(axis=0)
    np.testing.assert_allclose(flipped, centre + (turned - centre) * (-1.0, 1.0, -1.0), rtol=0, atol=golden.TOL)
    np.testing.assert_allclose(ev.points("sq", 46), turned, rtol=0, atol=golden.TOL)


def test_a_turn_about_out_after_a_turn_out_of_the_plane_is_refused_and_the_other_order_builds(pld_ir,
                                                                                               tmp_path) -> None:
    """A node's transform is `T · R · Rz(angle) · S`: once `R` is turned out of the plane,
    a turn about OUT written on `angle` would turn the node about its own normal, so the
    compile refuses that order with the kernel's message; the other order composes the
    out-of-plane turn on the left, and builds."""
    import numpy as np

    from palladion import UP, Rotate, Square
    from palladion.timeline import Scene, Sequential, Wait

    def scene(*make):
        sq = Square(1.5).shift((1.0, 0.5, 0.0))
        sq.node.key = "sq"
        s = Scene(fps=30)
        s.add(sq)
        s.timeline = Sequential(Wait(1 / 30), *(m(sq) for m in make), Wait(1 / 30))
        return s

    def tilt(sq):
        return Rotate(sq, 1.0, axis=UP, run_time=0.5)

    def turn(sq):
        return Rotate(sq, 0.7, run_time=0.5)

    with pytest.raises(NotImplementedError, match=r"Rotate turns Square 'sq' about OUT, and Rotate writes its "
                                                  r"rotation, which may turn it out of the plane"):
        scene(tilt, turn).to_wire()
    ev = golden.Evaluated(pld_ir, scene(turn, tilt), tmp_path)
    start = ev.points("sq", 0)
    c = start.mean(axis=0)
    a, b = 0.7, 1.0
    rz = np.array([[np.cos(a), -np.sin(a), 0], [np.sin(a), np.cos(a), 0], [0, 0, 1.0]])
    ry = np.array([[np.cos(b), 0, np.sin(b)], [0, 1.0, 0], [-np.sin(b), 0, np.cos(b)]])
    np.testing.assert_allclose(ev.points("sq", 31), c + (start - c) @ (ry @ rz).T, rtol=0, atol=golden.TOL)

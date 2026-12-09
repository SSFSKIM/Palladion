"""Manim's `TransformFromCopy`, `ClockwiseTransform` and `CounterclockwiseTransform`
against evaluation of the built package (`morph_golden.py`; V5 M3), and morphs as
members of a lagged group (`golden.py`)."""

from __future__ import annotations

import pytest

from . import golden, morph_golden

KIN = golden.load("v5_transform_kin")
WITNESS = "a source moved by an earlier member of the group before its morph begins"
LAGGED = [c for c in golden.load("v5_transform_lagged") if c["name"] != WITNESS]


@pytest.mark.parametrize("case", KIN, ids=[c["name"] for c in KIN])
def test_the_evaluated_package_equals_manim_at_every_frame(case, pld_ir, tmp_path) -> None:
    if case["name"].startswith("TransformFromCopy"):
        # the source stays where it is; the target, never on screen, comes on at the end
        morph_golden.compare(case, pld_ir, tmp_path, stays=["a"])
    else:  # Manim's `Transform` leaves the source in the target's shape; here the target takes its place
        morph_golden.compare(case, pld_ir, tmp_path, gone=["a"], after=["b"])


@pytest.mark.parametrize("case", LAGGED, ids=[c["name"] for c in LAGGED])
def test_morphs_in_a_lagged_group_equal_manim(case, pld_ir, tmp_path) -> None:
    golden.compare(case, pld_ir, tmp_path, keys={"r1": "r1", "r2": "r2"},
                   drawn_during={"a": ["r1.morph"], "c": ["r2.morph"]})


def mover(a):
    from palladion import RIGHT

    return a.animate(run_time=0.5).shift(RIGHT)


def test_a_lagged_morph_starts_from_its_source_at_the_groups_start(pld_ir, tmp_path) -> None:
    """Manim's group begins every member at its start, so the morph copies its source
    there, before the group's first member moves it: from the morph's own start its frames
    are Manim's (the source back where it stood). Before it Manim draws the move, and here
    the drawn node holds the source as it stood (AD5's named difference: two members of a
    lagged group on one object)."""
    import numpy as np

    from palladion.timeline import Scene, Sequential, Wait

    case = next(c for c in golden.load("v5_transform_lagged") if c["name"] == WITNESS)
    objs = golden.PROGRAMS.run(case["steps"], golden.Namespace(mover=mover), golden.Color, lambda step, v: None)
    objs["r1"].key = "r1"
    objs["a"].node.key, objs["b"].node.key = "a", "b"
    scene = Scene(fps=30)
    scene.add(objs["a"])
    scene.timeline = Sequential(Wait(1 / 30), objs["f"], Wait(1 / 30))
    ev = golden.Evaluated(pld_ir, scene, tmp_path)
    manim_a, manim_b = ([golden.decode(f) for f in p] if isinstance(p, list) else golden.decode(p)
                        for p in case["points"][:2])
    assert np.abs(manim_a[14] - manim_a[0]).max() > 0.9  # Manim's square moves first
    for k in range(30):  # before its own start, the source as it stood at the group's (Manim's frame 15)
        want = manim_a[max(k, 15)]
        np.testing.assert_allclose(ev.points("r1.morph", 1 + k), want, rtol=0, atol=golden.TOL, err_msg=str(k))
        assert ev.visible("r1.morph", 1 + k) and not ev.visible("a", 1 + k)
    np.testing.assert_allclose(ev.points("b", 31), manim_b[30], rtol=0, atol=golden.TOL)
    assert ev.visible("b", 31) and not ev.visible("r1.morph", 31)

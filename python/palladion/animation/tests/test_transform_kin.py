"""Manim's `TransformFromCopy`, `ClockwiseTransform` and `CounterclockwiseTransform`
against evaluation of the built package (`morph_golden.py`; V5 M3), and morphs as
members of a lagged group (`golden.py`)."""

from __future__ import annotations

import pytest

from . import golden, morph_golden

KIN = golden.load("v5_transform_kin")
LAGGED = golden.load("v5_transform_lagged")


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

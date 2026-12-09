"""Manim's creation animations against evaluation of the built package (`golden.py`)."""

from __future__ import annotations

import pytest

from . import golden

CASES = golden.load("v5_creation")


@pytest.mark.parametrize("case", CASES, ids=[c["name"] for c in CASES])
def test_the_evaluated_package_equals_manim_at_every_frame(case, pld_ir, tmp_path) -> None:
    ev, keys = golden.compare(case, pld_ir, tmp_path)
    # A finished reveal leaves the whole path: its range is exactly [0, 1] from the play's
    # end on, where the engine draws a node by its resource again (no cost left behind).
    for key in keys:
        if case["present"]["after"][keys.index(key)]:
            for frame in (1 + case["frames"], 2 + case["frames"]):
                assert ev.prop(key, "trim_start", frame) == [0.0] and ev.prop(key, "trim_end", frame) == [1.0]

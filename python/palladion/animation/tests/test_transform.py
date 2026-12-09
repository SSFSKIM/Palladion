"""Manim's tween-shaped transforms against evaluation of the built package (`golden.py`)."""

from __future__ import annotations

import pytest

from . import golden

CASES = golden.load("v5_transform")


@pytest.mark.parametrize("case", CASES, ids=[c["name"] for c in CASES])
def test_the_evaluated_package_equals_manim_at_every_frame(case, pld_ir, tmp_path) -> None:
    golden.compare(case, pld_ir, tmp_path)

"""Manim's `ReplacementTransform` of families against evaluation of the built package
(`morph_golden.py`; V5 M3): Manim's family alignment decides which member morphs into
which, null and repeated members included, and the build aligns each pair's points."""

from __future__ import annotations

import pytest

from . import golden, morph_golden

CASES = golden.load("v5_transform_family")


@pytest.mark.parametrize("case", CASES, ids=[c["name"] for c in CASES])
def test_the_evaluated_package_equals_manim_at_every_frame(case, pld_ir, tmp_path) -> None:
    morph_golden.compare(case, pld_ir, tmp_path, gone=["a"])

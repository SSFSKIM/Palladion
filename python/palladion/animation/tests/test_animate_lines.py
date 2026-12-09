"""`.animate` of a line's ends (`put_start_and_end_on`, `set_angle`) against evaluation of
the built package (`golden.py`): the rows the coverage table leaves to V5.

The builder is V3's (`mobject/animate.py`, `mobject/lowering.py`), which carries what
these rows need (the line-ends patch V5 wrote, on V3's hooks)."""

from __future__ import annotations

import pytest

from . import golden

CASES = golden.load("v5_animate")


@pytest.mark.parametrize("case", CASES, ids=[c["name"] for c in CASES])
def test_the_evaluated_package_equals_manim_at_every_frame(case, pld_ir, tmp_path) -> None:
    golden.compare(case, pld_ir, tmp_path)

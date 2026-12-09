"""`.animate` of a line's ends (`put_start_and_end_on`, `set_angle`) against evaluation of
the built package (`golden.py`): the rows the coverage table leaves to V5.

The builder is V3's (`mobject/animate.py`, `mobject/lowering.py`): what these rows need
there is V5's patch to V3's package. Until it is merged the chain refuses, and these
cases are expected failures; the merge that brings it removes the mark."""

from __future__ import annotations

import pytest

from . import golden

CASES = golden.load("v5_animate")


@pytest.mark.xfail(strict=True, raises=NotImplementedError, reason="needs V5's patch to V3's `.animate` builder")
@pytest.mark.parametrize("case", CASES, ids=[c["name"] for c in CASES])
def test_the_evaluated_package_equals_manim_at_every_frame(case, pld_ir, tmp_path) -> None:
    golden.compare(case, pld_ir, tmp_path)

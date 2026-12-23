"""Matrices, `get_det_text`, `Vector.coordinate_label`, `BraceLabel` and `BraceText` against
Manim CE 0.20.1 given their entries' boxes (C3 V6 M3; golden
`tests/parity/goldens/v6_matrices.json`, made by `tests/parity/generators/v6_matrices.py`;
the runner is `golden_boxes.py`)."""

from __future__ import annotations

import importlib.util
from pathlib import Path

import pytest

_spec = importlib.util.spec_from_file_location("v6_golden_boxes", Path(__file__).with_name("golden_boxes.py"))
GB = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(GB)

CASES = GB.golden("v6_matrices")
# Named differences: the label of a sloped brace stands straight out from its tip (`Brace.put_at_tip`), where
# Manim puts the label's corner; `geometry/tests/test_brace.py` says where it is.
DIFFERS = {"BraceLabel turned": r"b\[2\].center"}


@pytest.mark.parametrize("case", CASES, ids=[c["name"] for c in CASES])
def test_case_equals_manims(case) -> None:
    if (differs := DIFFERS.get(case["name"])) is not None:
        with pytest.raises(AssertionError, match=differs):
            GB.run_case(case)
        return
    GB.run_case(case)

"""Tables against Manim CE 0.20.1 given their entries' boxes (C3 V6 M3; golden
`tests/parity/goldens/v6_tables.json`, made by `tests/parity/generators/v6_tables.py`;
the runner is `palladion/tex/tests/golden_boxes.py`)."""

from __future__ import annotations

import importlib.util
from pathlib import Path

import pytest

_spec = importlib.util.spec_from_file_location(
    "v6_golden_boxes", Path(__file__).resolve().parents[2] / "tex" / "tests" / "golden_boxes.py")
GB = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(GB)

CASES = GB.golden("v6_tables")


def _param(case):
    return pytest.param(case, id=case["name"])


@pytest.mark.parametrize("case", [_param(c) for c in CASES])
def test_case_equals_manims(case) -> None:
    GB.run_case(case)

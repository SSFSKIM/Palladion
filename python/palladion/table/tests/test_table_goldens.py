"""Tables against Manim CE 0.20.1 given their entries' boxes (C3 V6 M3; golden
`tests/parity/goldens/v6_tables.json`, made by `tests/parity/generators/v6_tables.py`;
the runner is `palladion/tex/tests/golden_boxes.py`)."""

from __future__ import annotations

import copy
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
    GB.run_case(_readable(case) if case["name"] == "DecimalTable number backgrounds" else case)


def _readable(case) -> dict:
    """The case with its numbers' background rectangles in the paint Manim gives every other
    one: a `DecimalNumber`'s alone takes the number's, which hides it, and keeps the
    background's here (`tex/numbers.py`, the named differences)."""
    def rectangles(v):
        if isinstance(v, dict):
            if v.get("class") == "BackgroundRectangle":
                yield v
            v = v.values()
        elif not isinstance(v, list):
            return
        for x in v:
            yield from rectangles(x)

    case = copy.deepcopy(case)
    paint = next(rectangles(next(c for c in CASES if c["name"] == "Table entry backgrounds")))
    for rect in rectangles(case):
        rect.update({k: paint[k] for k in ("fill", "fill_opacity", "stroke", "stroke_opacity", "stroke_width")})
    return case

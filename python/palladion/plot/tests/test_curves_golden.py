"""Function graphs and what axes do with them against the pinned Manim's goldens (C3 V7,
M2): Manim's control points for reads, areas and Riemann rectangles, lines and labels
placed from a graph, within 1e-9 (a tangent within 1e-6), over the sweep registered in
`tests/parity/generators/v7_curves.py`."""

from __future__ import annotations

import pytest

from .golden import golden, run_case

CASES = golden("v7_curves")


@pytest.mark.parametrize("case", CASES, ids=[c["name"] for c in CASES])
def test_matches_manim(case) -> None:
    run_case(case)

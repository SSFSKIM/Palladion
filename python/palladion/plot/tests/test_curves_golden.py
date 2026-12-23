"""Function graphs and what axes do with them against the pinned Manim's goldens (C3 V7,
M2): Manim's control points for reads, areas and Riemann rectangles, lines and labels
placed from a graph, within 1e-9 (a tangent within 1e-6; the sampled integral's
point read within its chord error, see golden.run_case), over the sweep registered in
`tests/parity/generators/v7_curves.py` and `v7_regions.py`."""

from __future__ import annotations

import pytest

from .golden import golden, run_case

# Under a pole Manim's polygon runs through the handles of its spline, and holds two fifths of the area in
# the frame: ours is the curve drawn (test_curves, `test_an_area_under_a_pole_...`).
OURS = {"area under 1/x"}
CASES = [c for c in golden("v7_curves") + golden("v7_regions") if c["name"] not in OURS]


@pytest.mark.parametrize("case", CASES, ids=[c["name"] for c in CASES])
def test_matches_manim(case) -> None:
    run_case(case)

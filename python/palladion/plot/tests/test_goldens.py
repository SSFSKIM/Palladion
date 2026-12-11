"""V7's number lines, axes and planes against the pinned Manim's goldens (C3 V7, M1 and
M3): tick positions, tips, line ends, every path of the furniture and the boxes of
numbers and labels placed from their boxes, within 1e-9, over the sweeps registered in
`tests/parity/generators/v7_coords.py` and `v7_planes.py`."""

from __future__ import annotations

import pytest

from .golden import golden, run_case

CASES = [case for name in ("v7_number_line", "v7_axes", "v7_polar_plane", "v7_number_plane") for case in golden(name)]


@pytest.mark.parametrize("case", CASES, ids=[c["name"] for c in CASES])
def test_matches_manim(case) -> None:
    run_case(case)

"""Every V4 golden's case runs here as it ran on Manim CE 0.20.1, and gives the same
control points, curve counts, subpaths, style and reads within 1e-9 (C3 V4, done-means 1;
goldens `tests/parity/goldens/v4_*.json`, made by `tests/parity/generators/v4_*.py`)."""

from __future__ import annotations

import pytest

from .golden import PARITY, golden, run_case

# Goldens whose cases need more than the default namespace run in a test of their own.
OWN_TEST = {"v4_labeled"}
MODULES = sorted(p.stem for p in (PARITY / "goldens").glob("v4_*.json") if p.stem not in OWN_TEST)
CASES = [(m, c) for m in MODULES for c in golden(m)]


@pytest.mark.parametrize("case", [c for _, c in CASES], ids=[f"{m}: {c['name']}" for m, c in CASES])
def test_case_equals_manims(case) -> None:
    run_case(case)

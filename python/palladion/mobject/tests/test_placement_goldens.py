"""Placement, reads, path building, style, grouping and copying equal Manim CE 0.20.1's
within 1e-9 (C3 V3's acceptance; golden `tests/parity/goldens/placement.json`, made by
`tests/parity/generators/placement.py`; both run its programs with the interpreter
`tests/parity/programs.py`, here on Palladion's handles)."""

from __future__ import annotations

import base64
import importlib.util
import json
from pathlib import Path

import numpy as np
import pytest

from palladion import mobject as M
from palladion.theme.colors import Color

PARITY = Path(__file__).resolve().parents[4] / "tests" / "parity"
GOLDEN = json.loads((PARITY / "goldens" / "placement.json").read_text())
_spec = importlib.util.spec_from_file_location("parity_programs", PARITY / "programs.py")
PROGRAMS = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(PROGRAMS)
CASES = GOLDEN["cases"]
TOL = 1e-9


def decode(v) -> np.ndarray:
    return np.frombuffer(base64.b64decode(v["f64le"]), "<f8").reshape(v["shape"])


def run(steps):
    results = []
    objs = PROGRAMS.run(steps, M, Color, lambda step, v: results.append((step, v)))
    return objs, results


def check(expected, got, where: str) -> None:
    if expected == {"none": True}:
        assert got is None, where
    elif isinstance(expected, bool):
        assert bool(got) == expected, where
    elif isinstance(expected, str):
        assert got == expected, where
    elif "rgb" in expected:
        assert got is not None and (not isinstance(got, list) or None not in got), where
        rgb = [list(c) for c in got] if isinstance(got, list) else list(got)
        np.testing.assert_allclose(np.array(rgb, dtype=float), decode(expected["rgb"]), rtol=0, atol=TOL,
                                   err_msg=where)
    elif "list" in expected:
        assert len(got) == len(expected["list"]), where
        for i, (e, g) in enumerate(zip(expected["list"], got, strict=True)):
            check(e, g, f"{where}[{i}]")
    elif "f64le" in expected:
        np.testing.assert_allclose(np.asarray(got, dtype=float), decode(expected), rtol=0, atol=TOL, err_msg=where)
    else:
        assert sorted(expected) == sorted(got), where
        for k in expected:
            check(expected[k], got[k], f"{where}.{k}")


@pytest.mark.parametrize("case", CASES, ids=[c["name"] for c in CASES])
def test_case_equals_manims(case) -> None:
    objs, results = run(case["steps"])
    assert len(results) == len(case["results"])
    for (step, got), expected in zip(results, case["results"], strict=True):
        check(expected, got, f"{case['name']}: {step[1]}.{step[2]}{step[3] if len(step) > 3 else ''}")
    for name, pts in case["points"].items():
        np.testing.assert_allclose(objs[name].points, decode(pts), rtol=0, atol=TOL, err_msg=f"{name}.points")


def test_the_golden_holds_the_bowed_cubic_where_the_two_point_sets_differ() -> None:
    case = next(c for c in CASES if c["name"] == "the bowed cubic alone, in a VGroup and in a Group")
    n = len(case["results"]) // 3
    alone, in_vgroup, in_group = (decode(case["results"][i * n]) for i in range(3))  # each get_center
    assert np.array_equal(alone, in_vgroup) and not np.allclose(in_vgroup, in_group)

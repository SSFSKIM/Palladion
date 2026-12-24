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
    """On Palladion's handles. Manim's `set_opacity` fills what has no fill, ours does not (`style.py`):
    what a program gives an opacity is filled first, and the rest is compared as it is."""
    results = []
    steps = [s for step in steps for s in ([["do", step[1], "set_fill", [], {"opacity": 1.0}], step]
                                           if step[2] == "set_opacity" else [step])]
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


def test_the_program_decoder_reads_keywords_by_value_and_tagged_values_by_tag():
    """A keyword dict is names (one whose only key is `color` is the keyword); a tagged
    point, array or list reads as tagged; an untagged list keeps its older reading."""

    class Classes:
        @staticmethod
        def Probe(*args, **kwargs):
            return (args, kwargs)

    seen = []
    objs = PROGRAMS.run([["new", "m", "Probe", {"color": "#FC6255"}]], Classes, str, lambda s, v: None)
    assert objs["m"] == ((), {"color": "#FC6255"})
    objs = PROGRAMS.run([["new", "n", "Probe", {"list": [0.5, 1.0, 1.5]}, {"point": [1, 2, 0]},
                          {"color": "#FFFFFF"}, {}]], Classes, lambda h: ("colour", h), seen.append)
    radii, p, c = objs["n"][0]
    assert radii == [0.5, 1.0, 1.5] and isinstance(p, np.ndarray) and p.tolist() == [1, 2, 0]
    assert c == ("colour", "#FFFFFF") and objs["n"][1] == {}
    objs = PROGRAMS.run([["new", "k", "Probe", [1, 2, 0], {"array": [[0, 0, 0], [1, 1, 0]]}, {}]], Classes, str,
                        seen.append)
    p, a = objs["k"][0]
    assert p.shape == (3,) and a.shape == (2, 3)

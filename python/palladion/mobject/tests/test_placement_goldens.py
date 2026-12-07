"""Placement, reads, path building, style, grouping and copying equal Manim CE 0.20.1's
within 1e-9 (C3 V3's acceptance; golden `tests/parity/goldens/placement.json`, made by
`tests/parity/generators/placement.py`, whose docstring defines the programs this
test runs on Palladion's handles)."""

from __future__ import annotations

import base64
import json
from pathlib import Path

import numpy as np
import pytest

from palladion import mobject as M
from palladion.theme.colors import Color

GOLDEN = json.loads((Path(__file__).resolve().parents[4] / "tests" / "parity" / "goldens"
                     / "placement.json").read_text())
CASES = GOLDEN["cases"]
TOL = 1e-9


def decode(v) -> np.ndarray:
    return np.frombuffer(base64.b64decode(v["f64le"]), "<f8").reshape(v["shape"])


def arg(v, objs):
    if isinstance(v, str) and v.startswith("$"):
        return objs[v[1:]]
    if isinstance(v, dict) and set(v) == {"color"}:
        return Color(v["color"])
    if isinstance(v, list):
        if v and all(isinstance(x, (int, float)) for x in v) and len(v) == 3:
            return np.array(v, dtype=float)
        if v and all(isinstance(x, list) for x in v):
            return np.array(v, dtype=float)
        return [arg(x, objs) for x in v]
    if isinstance(v, dict):
        return {k: tuple(x) if k == "buff" and isinstance(x, list) else arg(x, objs) for k, x in v.items()}
    return v


def run(steps):
    objs, results = {}, []
    for step in steps:
        op = step[0]
        if op == "new":
            name, cls, *rest = step[1:]
            kwargs = rest.pop() if rest and isinstance(rest[-1], dict) else {}
            objs[name] = getattr(M, cls)(*[arg(r, objs) for r in rest], **arg(kwargs, objs))
            continue
        if op == "let":
            new, name, method, args, *kw = step[1:]
            objs[new] = getattr(objs[name], method)(*arg(args, objs), **arg(kw[0] if kw else {}, objs))
            continue
        name, method, *rest = step[1:]
        args = rest[0] if rest else None
        kwargs = rest[1] if len(rest) > 1 else {}
        target = getattr(objs[name], method)
        value = target(*arg(args or [], objs), **arg(kwargs, objs)) if callable(target) else target
        if op == "get":
            results.append((step, value))
    return objs, results


def check(expected, got, where: str) -> None:
    if isinstance(expected, bool):
        assert bool(got) == expected, where
    elif isinstance(expected, str):
        assert got == expected, where
    elif "rgb" in expected:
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
    case = next(c for c in CASES if c["name"] == "a VGroup reduces anchors, a Group every point")
    vg_center, g_center = decode(case["results"][0]), decode(case["results"][len(case["results"]) // 2])
    assert not np.allclose(vg_center, g_center)

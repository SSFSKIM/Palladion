"""Running V4's goldens on Palladion's handles (C3 V4; contract Z5): each case's program
(`tests/parity/programs.py`) runs here as the generator ran it on the pinned Manim, and
its records (`tests/parity/v4_record.py`) equal the golden's within 1e-9."""

from __future__ import annotations

import base64
import importlib.util
import json
from pathlib import Path

import numpy as np

import palladion.geometry as G
import palladion.mobject as M
from palladion.mobject import Group, Mobject, Typeset
from palladion.theme.colors import Color

PARITY = Path(__file__).resolve().parents[4] / "tests" / "parity"
TOL = 1e-9


def _load(name: str):
    spec = importlib.util.spec_from_file_location(f"parity_{name}", PARITY / f"{name}.py")
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


PROGRAMS = _load("programs")
RECORD = _load("v4_record")


def golden(name: str) -> list:
    return json.loads((PARITY / "goldens" / f"{name}.json").read_text())["cases"]


def is_group(m) -> bool:
    return isinstance(m, Group)


def is_label(m) -> bool:
    return isinstance(m, Typeset)


class Namespace:
    """Palladion's classes under Manim's names, `ClassRef(name)` and what a test adds."""

    def __init__(self, **extra):
        self.extra = extra

    def __getattr__(self, name):
        if name == "ClassRef":
            return lambda n: getattr(self, n)
        if name in self.extra:
            return self.extra[name]
        for module in (G, M):
            if hasattr(module, name):
                return getattr(module, name)
        raise AttributeError(name)


def decode(v) -> np.ndarray:
    return np.frombuffer(base64.b64decode(v["f64le"]), "<f8").reshape(v["shape"])


def check(expected, got, where: str) -> None:
    if isinstance(got, Mobject):
        got = RECORD.record(got, is_group, is_label)
        assert "shape" in expected, where
        expected = expected["shape"]
    if expected == {"none": True}:
        assert got is None, where
    elif isinstance(expected, bool):
        assert bool(got) == expected, where
    elif isinstance(expected, str):
        assert got == expected, where
    elif "rgb" in expected:
        assert isinstance(got, Color), f"{where}: {got!r} is not a colour"
        np.testing.assert_allclose(np.array(got, dtype=float), decode(expected["rgb"]), rtol=0, atol=TOL,
                                   err_msg=where)
    elif "list" in expected:
        got = list(got)
        assert len(got) == len(expected["list"]), where
        for i, (e, g) in enumerate(zip(expected["list"], got, strict=True)):
            check(e, g, f"{where}[{i}]")
    elif "f64le" in expected:
        e = decode(expected)
        g = np.asarray(got, dtype=float)
        assert g.shape == e.shape or g.size == e.size == 1, f"{where}: shape {g.shape}, Manim's {e.shape}"
        np.testing.assert_allclose(g.reshape(e.shape), e, rtol=0, atol=TOL, err_msg=where)
    elif "shape" in expected:
        raise AssertionError(f"{where}: Manim gave a mobject, here {got!r}")
    else:
        assert sorted(expected) == sorted(got), f"{where}: keys {sorted(got)}, Manim's {sorted(expected)}"
        for k in expected:
            check(expected[k], got[k], f"{where}.{k}")


def run_case(case: dict, namespace: Namespace | None = None) -> None:
    ns = namespace or Namespace()
    results: list = []
    if "raises" in case:
        try:
            PROGRAMS.run(case["steps"], ns, Color, lambda step, v: results.append(v))
        except Exception as e:  # noqa: BLE001 -- compared by class name below
            assert type(e).__name__ == case["raises"], f"raised {type(e).__name__}: {e}; Manim raised {case['raises']}"
            return
        raise AssertionError(f"Manim raised {case['raises']}; this ran")
    steps = []
    objs = PROGRAMS.run(case["steps"], ns, Color, lambda step, v: steps.append((step, v)))
    assert len(steps) == len(case["results"])
    for (step, got), expected in zip(steps, case["results"], strict=True):
        check(expected, got, f"{step[1]}.{step[2]}{step[3] if len(step) > 3 else ''}")
    shapes = {k: o for k, o in objs.items() if isinstance(o, Mobject)}
    assert sorted(shapes) == sorted(case["shapes"]), f"shapes {sorted(shapes)}, Manim's {sorted(case['shapes'])}"
    for name, o in shapes.items():
        check(case["shapes"][name], RECORD.record(o, is_group, is_label), name)

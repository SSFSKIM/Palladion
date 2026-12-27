"""Running V7's goldens on Palladion's handles (C3 V7; contract Z5): each case's program
(`tests/parity/programs.py`) runs here as the generator ran it on the pinned Manim, under
a measure provider answering each label's box from the case's `boxes`, and its records
(`tests/parity/v7_record.py`) equal the golden's within 1e-9 (`TOL_FOR` names the cases
held looser, and why). Each read is taken when its step runs, as the generator encodes it
then. A case where Manim raised runs cleanly up to the step that raised, and that step
raises the same exception class."""

from __future__ import annotations

import base64
import hashlib
import importlib.util
import json
from pathlib import Path

import numpy as np

import palladion.geometry as G
import palladion.mobject as M
import palladion.plot as P
from palladion.mobject import (Group, MeasureProvider, Mobject, Owner, Typeset, TypesetRequest,
                               using_measure_provider)
from palladion.tex import MathTex
from palladion.text import Text
from palladion.theme.colors import Color

PARITY = Path(__file__).resolve().parents[4] / "tests" / "parity"
TOL = 1e-9
# Manim takes a tangent as a difference of graph points 1e-8 apart, so an ulp of a point
# (4e-16 near 4) is 4e-8 in a slope, and one libm's last bit against another's (the golden
# was generated on macOS) moves it that far: 8.4e-8 was read on Linux. These cases hold
# within 1e-6, two orders above that and far below anything a frame shows.
TOL_FOR = {"plot default": 1e-6, "plot_derivative_graph": 1e-6}
EM_PER_FONT_SIZE = {"math": 72 / (96 * 72.27), "text": 1 / 72}


def _load(name: str):
    spec = importlib.util.spec_from_file_location(f"parity_{name}", PARITY / f"{name}.py")
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


PROGRAMS = _load("programs")
RECORD = _load("v7_record")


def golden(name: str) -> list:
    return json.loads((PARITY / "goldens" / f"{name}.json").read_text())["cases"]


def is_group(m) -> bool:
    return isinstance(m, Group) or (isinstance(m, Owner) and not m.RIGID)


def is_label(m) -> bool:
    return isinstance(m, Typeset)


def paint(m):
    return m.get_fill_color(), m.get_fill_opacity()


def record(mob) -> list:
    return RECORD.record(mob, is_group, is_label, paint)


class Namespace:
    """Palladion's classes under Manim's names, `ClassRef(name)`, `List`, `Dict` and `Fn`."""

    EXTRA = {"MathTex": MathTex, "Text": Text, "List": lambda *items: list(items),
             "Dict": lambda *pairs: {k: v for k, v in pairs}, "Fn": lambda n: RECORD.FUNCTIONS[n]}

    def __getattr__(self, name):
        if name == "ClassRef":
            return lambda n: getattr(self, n)
        if name in self.EXTRA:
            return self.EXTRA[name]
        for module in (P, G, M):
            if hasattr(module, name):
                return getattr(module, name)
        raise AttributeError(name)


def box_key(kind: str, source: str) -> str:
    """The generator's key of a label's box (`tests/parity/generators/_v7.py`)."""
    return hashlib.sha256(f"{kind}\0{source}".encode()).hexdigest()[:24]


class GoldenBoxes(MeasureProvider):
    """The boxes the generator measured, centred, in em, found by their key."""

    def __init__(self, boxes: dict):
        self.boxes = boxes

    def ink_box(self, request: TypesetRequest):
        source = request.source.replace("{,}", ",")  # Manim's comma, which TeX sets as the end of a clause
        w, h = self.boxes[box_key(request.kind, source)]
        return (-w / 2, -h / 2, w / 2, h / 2)


def provider(case: dict) -> GoldenBoxes:
    return GoldenBoxes(case.get("boxes", {}))


def decode(v) -> np.ndarray:
    return np.frombuffer(base64.b64decode(v["f64le"]), "<f8").reshape(v["shape"])


class Snapshot:
    """A mobject's record, taken when it was read."""

    def __init__(self, mob) -> None:
        self.record = record(mob)


def snapshot(v):
    if isinstance(v, Mobject):
        return Snapshot(v)
    if isinstance(v, np.ndarray):
        return v.copy()
    if isinstance(v, dict):
        return {k: snapshot(x) for k, x in v.items()}
    if isinstance(v, (list, tuple)) and not isinstance(v, Color):
        return [snapshot(x) for x in v]
    return v


def check(expected, got, where: str, tol: float = TOL) -> None:
    if isinstance(got, Snapshot):
        got = got.record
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
        np.testing.assert_allclose(np.array(got, dtype=float), decode(expected["rgb"]), rtol=0, atol=tol,
                                   err_msg=where)
    elif "list" in expected:
        got = list(got)
        assert len(got) == len(expected["list"]), f"{where}: {len(got)} members, Manim's {len(expected['list'])}"
        for i, (e, g) in enumerate(zip(expected["list"], got, strict=True)):
            check(e, g, f"{where}[{i}]", tol)
    elif "f64le" in expected:
        e = decode(expected)
        g = np.asarray(got, dtype=float)
        assert g.shape == e.shape or g.size == e.size == 1, f"{where}: shape {g.shape}, Manim's {e.shape}"
        np.testing.assert_allclose(g.reshape(e.shape), e, rtol=0, atol=tol, err_msg=where)
    elif "shape" in expected:
        raise AssertionError(f"{where}: Manim gave a mobject, here {got!r}")
    else:
        assert sorted(expected) == sorted(got), f"{where}: keys {sorted(got)}, Manim's {sorted(expected)}"
        for k in expected:
            check(expected[k], got[k], f"{where}.{k}", tol)


def run_case(case: dict) -> None:
    tol = TOL_FOR.get(case["name"], TOL)
    ns = Namespace()
    with using_measure_provider(provider(case)):
        if "raises" in case:
            at = case["raises_at"]
            PROGRAMS.run(case["steps"][:at], ns, Color, lambda step, v: None)
            try:
                PROGRAMS.run(case["steps"][:at + 1], ns, Color, lambda step, v: None)
            except Exception as e:  # noqa: BLE001 -- compared by class name below
                assert type(e).__name__ == case["raises"], \
                    f"step {at} raised {type(e).__name__}: {e}; Manim raised {case['raises']}"
                return
            raise AssertionError(f"Manim raised {case['raises']} at step {at}; this ran")
        steps = []
        objs = PROGRAMS.run(case["steps"], ns, Color, lambda step, v: steps.append((step, snapshot(v))))
        assert len(steps) == len(case["results"])
        for (step, got), expected in zip(steps, case["results"], strict=True):
            # Only this read (at 2 and -3) follows the captured chords, not
            # Manim's recomputation of x²/4 + x + 1. The interpolation error
            # is at most (8/1023)² / 16, times 5/6 scene units per y.
            chord = case["name"] == "plot_antiderivative_graph" and step[1:3] == ["m", "get_point_from_function"]
            check(expected, got, f"{step[1]}.{step[2]}{step[3] if len(step) > 3 else ''}", 3.2e-6 if chord else tol)
        shapes = {k: o for k, o in objs.items() if isinstance(o, Mobject)}
        assert sorted(shapes) == sorted(case["shapes"]), f"shapes {sorted(shapes)}, Manim's {sorted(case['shapes'])}"
        for name, o in shapes.items():
            check(case["shapes"][name], record(o), name, tol)

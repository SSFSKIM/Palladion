"""Every rate function equals Manim CE 0.20.1's at 1,001 points of [0, 1] and at points
outside it, within 1e-12, as a plain function and traced (C3 V3's acceptance; golden
`tests/parity/goldens/rate_functions.json`). The engine's evaluation of the traced
form is checked in `test_rate_engine.py`."""

from __future__ import annotations

import base64
import json
from pathlib import Path

import numpy as np
import pytest

import palladion.rate as R
from palladion import expr as X

GOLDEN = json.loads((Path(__file__).resolve().parents[4] / "tests" / "parity" / "goldens"
                     / "rate_functions.json").read_text())
T = [i / 1000 for i in range(1001)] + [-1.0, -1e-9, 1 + 1e-9, 1.5]
CASES = GOLDEN["cases"]


def values(v) -> np.ndarray:
    return np.frombuffer(base64.b64decode(v["f64le"]), "<f8").reshape(v["shape"])


def rate(case):
    name = case["rate"]
    return eval(name, vars(R)) if "(" in name else getattr(R, name)  # noqa: S307 (the golden's own names)


def test_the_golden_covers_every_rate_function() -> None:
    named = {c["rate"].split("(")[0] for c in CASES}
    assert named == set(R.RATE_FUNCTIONS)


@pytest.mark.parametrize("case", CASES, ids=[c["rate"] + str(c["kwargs"] or "") for c in CASES])
def test_plain(case) -> None:
    f, kw = rate(case), case["kwargs"]
    got = np.array([float(f(t, **kw)) for t in T])
    np.testing.assert_allclose(got, values(case["values"]), rtol=0, atol=1e-12)


@pytest.mark.parametrize("case", CASES, ids=[c["rate"] + str(c["kwargs"] or "") for c in CASES])
def test_traced(case) -> None:
    f, kw = rate(case), case["kwargs"]
    got = np.array([float(f(X.const(t), **kw)) for t in T])
    np.testing.assert_allclose(got, values(case["values"]), rtol=0, atol=1e-12)

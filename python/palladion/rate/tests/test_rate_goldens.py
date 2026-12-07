"""Every rate function equals Manim CE 0.20.1's at 1,001 points of [0, 1] and at points
outside it, within 1e-12, as a plain function and traced (C3 V3's acceptance; golden
`tests/parity/goldens/rate_functions.json`).

Traced is as the core traces a clip's rate function: once, over the progress
parameter (`expr.trace`), and the one graph evaluated at every point of the sweep,
by the expression module's own evaluation rules in Python and by the engine's
evaluator (`pld-ir eval`). The core has no public Python evaluation of an expression
with a free parameter; the Python side binds the parameter through `expr._Eval`, the
evaluator behind `float()` of a constant, which a C1 test holds to the C++ one."""

from __future__ import annotations

import base64
import json
import subprocess
from pathlib import Path

import numpy as np
import pytest

import palladion.rate as R
from palladion import expr as X
from palladion.ir.schema_fb import ExprOp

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


def traced(case) -> X.Expr:
    f, kw = rate(case), case["kwargs"]
    (e,) = X.trace(lambda t: f(t, **kw))
    return e


class _AtProgress(X._Eval):
    """The expression module's evaluation with the progress parameter bound to `t`."""

    def __init__(self, t: float):
        super().__init__()
        self.t = np.float64(t)

    def value(self, e, frame):
        return self.t if e.op == ExprOp.Param else super().value(e, frame)


IDS = [c["rate"] + str(c["kwargs"] or "") for c in CASES]


@pytest.mark.parametrize("case", CASES, ids=IDS)
def test_traced(case) -> None:
    e = traced(case)
    with np.errstate(all="ignore"):
        got = np.array([float(_AtProgress(t).value(e, None)) for t in T])
    np.testing.assert_allclose(got, values(case["values"]), rtol=0, atol=1e-12)


def test_traced_in_the_engine(pld_ir_exe, tmp_path) -> None:
    """Every rate's graph, evaluated by the engine at every point of the sweep."""
    assert sum(traced(c).has_param for c in CASES) >= len(CASES) - 1  # all but squish(f, a, a), a constant
    graph = tmp_path / "rates.graph"
    for case, name in zip(CASES, IDS, strict=True):
        g = X.Graph()
        root = g.index(traced(case))
        graph.write_bytes(g.to_bytes())
        out = subprocess.run([pld_ir_exe, "eval", str(graph)], input="".join(f"p={t.hex()}\n" for t in T),
                             capture_output=True, text=True, check=True)
        got = np.array([float.fromhex(line.split()[root]) for line in out.stdout.splitlines()])
        np.testing.assert_allclose(got, values(case["values"]), rtol=0, atol=1e-12, err_msg=name)

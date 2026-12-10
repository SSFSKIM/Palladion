"""`squish_rate_func`'s bounds: constant ones (numbers or constant expressions) take
Manim's branch as before K1.j's traced `==`; bounds that vary take Manim's value on every
frame, `a` where they coincide."""

from __future__ import annotations

import subprocess

import numpy as np
import pytest

import palladion.rate as R
from palladion import expr as X


def test_constant_expression_bounds_that_are_equal_give_a() -> None:
    a = X.const(0.3)
    assert R.squish_rate_func(R.smooth, a, 0.3)(0.1) is a


P = [0.2, 0.5, 0.8]  # the bound `a` crosses `b` = 0.5 at the middle point


@pytest.mark.parametrize("t", [None, 0.3], ids=["t=a", "t=0.3"])
def test_varying_bounds_take_manims_value_where_they_coincide(pld_ir_exe, tmp_path, t) -> None:
    def f(p, a):
        return R.squish_rate_func(R.smooth, a, 0.5)(p if t is None else t)

    (e,) = X.trace(lambda p: f(p, p))
    assert e.has_param
    g = X.Graph()
    root = g.index(e)
    graph = tmp_path / "squish.graph"
    graph.write_bytes(g.to_bytes())
    out = subprocess.run([pld_ir_exe, "eval", str(graph)], input="".join(f"p={v.hex()}\n" for v in P),
                         capture_output=True, text=True, check=True)
    got = np.array([float.fromhex(line.split()[root]) for line in out.stdout.splitlines()])
    want = np.array([float(f(v, v)) for v in P])  # the numbers' path, Manim's
    assert want[1] == 0.5
    np.testing.assert_allclose(got, want, rtol=0, atol=1e-12)

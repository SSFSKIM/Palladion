"""The Python side of the operation table (C1 FD4: the tracer is checked against the
table) and the build's binding-time diagnostics, end to end through `pld-ir`.

- Every ExprOp has a row with its four rules; every op the tracer emits has the
  arity and types its row states.
- Every NumPy function the tracer maps onto ops traces faithfully: the C++ evaluator
  (`pld-ir eval`) gives NumPy's value at special and random points.
- `float()` of a constant agrees with the C++ evaluator for every op.
- A read of another node in a baked sink (SCHEMA_MEMBER_UNIMPLEMENTED) names the author's file and
  line for each.

Run by ctest (`pld_eval_python`), which passes the built `pld-ir` in PALLADION_PLD_IR.
"""

from __future__ import annotations

import inspect
import json
import math
import os
import struct
import subprocess
from pathlib import Path

import numpy as np
import pytest

from palladion import expr as E
from palladion.core import Flex, Grid, Group, ParametricCurve, Scene, Tracker
from palladion.expr import Op
from palladion.ir import schema_fb as fb

PLD_IR = os.environ.get("PALLADION_PLD_IR", "")
if not PLD_IR:
    pytest.fail("PALLADION_PLD_IR is not set: this test runs under ctest (pld_eval_python)", pytrace=False)

OPS = {name: value for name, value in vars(fb.ExprOp).items() if not name.startswith("_")}


def table() -> dict[str, dict]:
    out = subprocess.run([PLD_IR, "ops"], capture_output=True, text=True, check=True).stdout
    return {row["name"]: row for row in map(json.loads, out.splitlines())}


def test_every_op_has_a_row_with_its_four_rules() -> None:
    rows = table()
    assert set(rows) == set(OPS)
    for name, row in rows.items():
        assert row["id"] == OPS[name]
        assert all(row["rules"][r] for r in ("value", "derivative", "interval", "f32_bound")), name
        assert row["rules"]["decide"] == ("decision" in row["flags"]), name


# A sampled function of two components over [-1, 2], uneven, for the Sampled rows.
TABLE = E.SampledTable(-1.0, 2.0, [[0.0, 5.0], [1.0, -2.0], [-0.5, 0.25], [3.0, 3.0], [0.1, -7.0], [2.5, 1e-3],
                                   [1e10, -1e-10]])


def traced_ops() -> dict[int, E.Expr]:
    """One node per op, each built the way an author's code builds it."""
    x, y = E.param(0), E.param(1)
    c = x < y
    loop_result = E.loop(3, 0.0, lambda k, s: s + k * x)
    loop = loop_result.args[0]
    built = [E.const(1.0), E.time(), x, x + y, x - y, x * y, x / y, -x, x ** y,
             np.sin(x), np.cos(x), np.tan(x), np.arcsin(x), np.arccos(x), np.arctan(x), np.arctan2(x, y),
             np.sinh(x), np.cosh(x), np.tanh(x), np.exp(x), np.log(x), np.sqrt(x), abs(x), np.floor(x), np.ceil(x),
             np.minimum(x, y), np.maximum(x, y), c, x <= y, E.eq(x, y), ~c, c & (x > 0), c | (x > 0),
             np.where(c, x, y), loop, loop_result, E.read("a read's target"), x % y, E.sampled(TABLE, x),
             E.Expr(E.Op.Column, E.Type.F64, (), 0.0, 0, "what a value of a table reads"),
             E.Expr(E.Op.Field, E.Type.F64, (x, y), 0.0, 0, "what a value of a grid reads"),
             E.Expr(E.Op.ScaleColor, E.Type.F64, (x, y, y), 0.0, 0, "what a colour of a scale reads"), E.random(4, x)]
    nodes = {e.op: e for e in built}
    g = E.Graph()
    g.index(loop_result)
    for n in g.nodes:
        nodes.setdefault(n.op, n)
    return nodes


def test_the_tracer_emits_what_the_table_states() -> None:
    rows = table()
    nodes = traced_ops()
    assert set(nodes) == set(OPS.values()), "an op the tracer cannot build"
    by_id = {row["id"]: row for row in rows.values()}
    type_name = {E.Type.F64: "f64", E.Type.Bool: "bool", E.Type.Tuple: "tuple"}
    for op, e in nodes.items():
        row = by_id[op]
        if "variadic" in row["flags"]:
            assert len(e.args) % 2 == 0 and e.type == E.Type.Tuple
            continue
        if "of_grid" in row["flags"]:  # a place, of one number or more, and a moment
            assert len(e.args) >= 2 and e.type == E.Type.F64
            continue
        assert len(e.args) == row["arity"], row["name"]
        for arg, want in zip(e.args, row["operands"]):
            assert want == "any" and arg.type in (E.Type.F64, E.Type.Bool) or type_name[arg.type] == want, row["name"]
        assert row["result"] == "any" or type_name[e.type] == row["result"], row["name"]
        assert ("resource" in row["flags"]) == (e.op in (E.Op.Sampled, E.Op.ScaleColor)), row["name"]  # reads what a package holds


# ---------------------------------------------------------------- evaluation through pld-ir

def evaluate(exprs: list[E.Expr], points: list[tuple[float, ...]], tmp_path: Path) -> np.ndarray:
    """Each expression's C++ value at each point (Param i = point[i]); a sampled
    function's table is given to `pld-ir eval` as a resource file."""
    g = E.Graph()
    index = [g.index(e) for e in exprs]
    tables = {t: i for i, t in enumerate(g.tables)}
    args = []
    for t, i in tables.items():
        (tmp_path / f"table{i}.bin").write_bytes(t.resource_bytes())
        args += ["--resource", f"{i}={tmp_path / f'table{i}.bin'}"]
    path = tmp_path / "graph.bin"
    path.write_bytes(g.to_bytes(tables))
    lines = "".join("p=" + ",".join(float(v).hex() for v in p) + "\n" for p in points)
    out = subprocess.run([PLD_IR, "eval", str(path), *args], input=lines, capture_output=True, text=True)
    assert out.returncode == 0, out.stderr
    rows = [line.split() for line in out.stdout.splitlines()]
    return np.array([[float.fromhex(r[i]) for i in index] for r in rows])


SPECIALS = [0.0, -0.0, 0.5, -0.5, 1.0, -1.0, 2.0, -2.5, 3.0, math.pi / 2, 1e300, -1e-310, math.inf, -math.inf, math.nan]
# Correctly rounded or exact: NumPy and C must agree bit for bit. The rest are libm
# calls, which NumPy may route through its own SIMD code: within a few ulps.
EXACT = {np.add, np.subtract, np.multiply, np.true_divide, np.negative, np.positive, np.absolute, np.fabs, np.sqrt,
         np.floor, np.ceil, np.minimum, np.maximum, np.square, np.less, np.less_equal, np.greater,
         np.greater_equal, np.equal, np.not_equal, np.logical_not, np.logical_and, np.logical_or, np.remainder, np.floor_divide}


# NumPy's own result for an equal pair of zeros differs by host (arm64 orders -0 below
# +0, x86 returns the second operand); the table fixes -0 < +0 and the Python
# constant evaluator follows the table, so only these compare zero signs loosely here.
HOST_ZERO_SIGN = {np.minimum, np.maximum}


def ulps(a: np.ndarray, b: np.ndarray) -> np.ndarray:
    ia, ib = a.view(np.int64), b.view(np.int64)
    ia = np.where(ia < 0, np.int64(-0x8000000000000000) - ia, ia)
    ib = np.where(ib < 0, np.int64(-0x8000000000000000) - ib, ib)
    return np.abs(ia - ib)


def agree(got: np.ndarray, want: np.ndarray, exact: bool, what: str, zero_sign: bool = True) -> None:
    want = np.asarray(want, dtype=np.float64)
    nan = np.isnan(want)
    assert (np.isnan(got) == nan).all(), f"{what}: NaN where NumPy has none, or the reverse"
    g, w = got[~nan], want[~nan]
    if not zero_sign:
        g, w = g + 0.0, w + 0.0  # -0 + 0 is +0
    if exact:
        assert (g.view(np.uint64) == w.view(np.uint64)).all(), f"{what}: {g[g != w][:4]} vs {w[g != w][:4]}"
    else:
        same_inf = np.isinf(w) & (g == w)
        bad = ~same_inf & (ulps(g, w) > 4)
        assert not bad.any(), f"{what}: {g[bad][:4]} vs NumPy's {w[bad][:4]}"


def points(arity: int, rng: np.random.Generator) -> np.ndarray:
    grid = np.array(np.meshgrid(*[SPECIALS] * arity)).reshape(arity, -1).T
    random = rng.uniform(-4, 4, size=(400, arity))
    return np.concatenate([grid, random])


def test_numpy_functions_trace_faithfully(tmp_path: Path) -> None:
    rng = np.random.default_rng(20261206)
    x, y = E.param(0), E.param(1)
    for ufunc, fn in E.UFUNCS.items():
        if ufunc.nout > 1:
            continue  # np.divmod: its outputs are np.floor_divide's and np.remainder's
        bool_in = ufunc in (np.logical_not, np.logical_and, np.logical_or)
        args = (x > 0, y > 0)[: ufunc.nin] if bool_in else (x, y)[: ufunc.nin]
        traced = fn(*args)
        e = E.where(traced, 1.0, 0.0) if traced.type == E.Type.Bool else traced
        pts = points(ufunc.nin, rng)
        got = evaluate([e], [tuple(p) for p in pts], tmp_path)[:, 0]
        with np.errstate(all="ignore"):
            inputs = [pts[:, i] > 0 if bool_in else pts[:, i] for i in range(ufunc.nin)]
            want = ufunc(*inputs).astype(np.float64)
        agree(got, want, ufunc in EXACT, ufunc.__name__, zero_sign=ufunc not in HOST_ZERO_SIGN)
    pts = points(2, rng)
    for name, traced, direct in [
        ("where", np.where(x > y, x, y * 2), lambda a, b: np.where(a > b, a, b * 2)),
        ("clip", np.clip(x, -1.5, y), lambda a, b: np.clip(a, -1.5, b)),
    ]:
        got = evaluate([traced], [tuple(p) for p in pts], tmp_path)[:, 0]
        with np.errstate(all="ignore"):
            agree(got, direct(pts[:, 0], pts[:, 1]), True, name, zero_sign=name != "clip")


def test_constant_evaluation_agrees_with_the_cpp_evaluator(tmp_path: Path) -> None:
    exprs = []
    for a in SPECIALS:
        exprs += [E.sin(a), E.tan(a), E.arcsin(a), E.arccos(a), E.arctan(a), E.sinh(a), E.cosh(a), E.tanh(a),
                  E.exp(a), E.log(a), E.sqrt(a), E.floor(a), E.ceil(a), abs(E.const(a)), -E.const(a)]
        for b in SPECIALS[::2]:
            ca = E.const(a)
            exprs += [ca + b, ca - b, ca * b, ca / b, ca ** b, E.arctan2(a, b), E.minimum(a, b), E.maximum(a, b),
                      E.where(ca < b, 1.0, 0.0), E.where(ca <= b, 1.0, 0.0), E.where(E.eq(a, b), 1.0, 0.0),
                      E.where(ca == b, 1.0, 0.0), E.where(ca != b, 1.0, 0.0), E.where(ca == ca, 1.0, 0.0),
                      ca % b, ca // b]
    exprs.append(E.loop(5, (1.0, 0.0), lambda k, p, s: (p * 0.5, s + p * k))[1])
    # On both sides of a turn and of the limit of the polynomial reduction, as
    # individual constants and inside a loop (also evaluated with Python nodes).
    angles = [*SPECIALS, 0.48, *(k * 0.171 for k in range(-64, 64)), 2.0**20, math.nextafter(2.0**20, math.inf)]
    exprs.extend(f(x) for x in angles for f in (E.sin, E.cos))
    exprs.append(E.summation(259, lambda k: E.sin(k * 0.171) * E.cos(2.0 * k)))
    got = evaluate(exprs, [()], tmp_path)[0]
    want = np.array([float(e) for e in exprs])
    for i, e in enumerate(exprs):
        agree(got[i:i + 1], want[i:i + 1], True, repr(e))


def test_equality_is_ieee_in_the_evaluator_as_in_the_constant_fold(tmp_path: Path) -> None:
    """`==` and `!=` (conditions, root I1): where an operand is NaN, `==` is false and
    `!=` true, `x == x` included; -0 equals +0. The engine's evaluator, the constant fold
    behind bool() and Python's floats give one answer at every pair of specials."""
    x, y = E.param(0), E.param(1)
    exprs = [E.where(x == y, 1.0, 0.0), E.where(x != y, 1.0, 0.0), E.where(x == x, 1.0, 0.0),
             E.where(x != x, 1.0, 0.0), E.where(0.5 == y, 1.0, 0.0), E.where(x != 0.5, 1.0, 0.0)]
    pts = [(a, b) for a in SPECIALS for b in SPECIALS]
    got = evaluate(exprs, pts, tmp_path)
    for row, (a, b) in zip(got, pts):
        ca, cb = E.const(a), E.const(b)
        folded = [bool(ca == cb), bool(ca != cb), bool(ca == ca), bool(ca != ca), bool(0.5 == cb), bool(ca != 0.5)]
        python = [a == b, a != b, a == a, a != a, 0.5 == b, a != 0.5]
        assert [bool(v) for v in row] == folded == python, (a, b)
    assert np.isnan(SPECIALS[-1]) and not bool(E.const(math.nan) == E.const(math.nan))


def test_sampled_constants_agree_with_the_cpp_evaluator_bit_for_bit(tmp_path: Path) -> None:
    """Python's constant evaluator and the engine run one rule op for op: at both ends
    of the domain and one ulp inside and outside each, at every knot and one ulp around
    it, outside the domain, at NaN and the infinities, and at random points."""
    lo, hi, n = TABLE.domain_min, TABLE.domain_max, TABLE.values.shape[0]
    xs = [lo, hi, -math.inf, math.inf, math.nan, -5.0, 9.0]
    for k in range(n):
        knot = lo + (hi - lo) * k / (n - 1)
        xs += [knot, math.nextafter(knot, -math.inf), math.nextafter(knot, math.inf)]
    xs += list(np.random.default_rng(20261207).uniform(lo - 0.5, hi + 0.5, 300))
    x = E.param(0)
    exprs = [E.sampled(TABLE, x, c) for c in range(TABLE.dims)]
    got = evaluate(exprs, [(v,) for v in xs], tmp_path)
    for i, v in enumerate(xs):
        want = np.array([float(E.sampled(TABLE, v, c)) for c in range(TABLE.dims)])
        agree(got[i], want, True, f"sampled at {v!r}")
    # A bare graph refuses a Sampled node it is given no table for.
    g = E.Graph()
    g.index(exprs[0])
    path = tmp_path / "bare.bin"
    path.write_bytes(g.to_bytes({TABLE: 0}))
    p = subprocess.run([PLD_IR, "eval", str(path)], input="p=0\n", capture_output=True, text=True)
    assert p.returncode != 0 and "--resource 0=" in p.stderr


# ---------------------------------------------------------------- binding times, end to end

def build(scene: Scene, tmp: Path) -> subprocess.CompletedProcess:
    wire = tmp / "scene.wire"
    scene.write_wire(wire)
    return subprocess.run([PLD_IR, "build", str(wire), "-o", str(tmp / "scene.pldn")], capture_output=True, text=True)


def diagnostics(p: subprocess.CompletedProcess) -> list[dict]:
    return [json.loads(line) for line in p.stderr.splitlines() if line.startswith("{")]


def here() -> int:
    return inspect.currentframe().f_back.f_lineno


@pytest.mark.parametrize("sink", ["flex_gap", "flex_padding", "grid_gap", "spring_target", "time_times_read"])
def test_a_read_of_another_node_in_a_baked_sink_is_refused_at_its_line(sink: str, tmp_path: Path) -> None:
    scene = Scene()
    other = Tracker()
    other.value = (0.5, 0.0)
    scene.add(other)
    value = other.read("value")
    beat = scene.beat(1.0)
    scene.timeline = beat
    if sink == "flex_gap":
        line = here() + 1
        node = Flex(gap=value * 0.1)
    elif sink == "flex_padding":
        line = here() + 1
        node = Flex(padding=value + 0.25)
    elif sink == "grid_gap":
        line = here() + 1
        node = Grid(columns=2, row_gap=value)
    elif sink == "time_times_read":
        line = here() + 1
        node = Flex(gap=E.time() * value)
    else:
        node = Group()
        line = here() + 1
        node.spring("opacity", target=value, during=beat, stiffness=100, damping=20)
    scene.add(node)
    p = build(scene, tmp_path)
    assert p.returncode == 1
    found = [d for d in diagnostics(p) if d["code"] == "SCHEMA_MEMBER_UNIMPLEMENTED"]
    assert len(found) == 1, p.stderr
    assert found[0]["file"].endswith("test_table_python.py") and found[0]["line"] == line, found[0]
    assert "reads another node" in found[0]["message"]


def test_time_and_loops_where_values_are_evaluated_at_each_frame_build(tmp_path: Path) -> None:
    scene = Scene()
    curve = ParametricCurve(lambda t: (t, E.summation(20, lambda k: E.sin((2 * k + 1) * t) / (2 * k + 1)) * E.time()),
                            (0.0, 6.0))
    curve.opacity = E.time()
    scene.add(Flex(curve, gap=E.time() * 0.1))  # time alone is baked at its key poses
    p = build(scene, tmp_path)
    assert p.returncode == 0, p.stderr
    assert diagnostics(p) == []

"""Lower a curve's parameter tangent to ordinary ExprIR, before binding the point."""

from __future__ import annotations

import math
from typing import NoReturn

from palladion import expr as X
from palladion.expr import Expr, Op

_ZERO = X.const(0)
_ONE = X.const(1)


def derivative(roots) -> tuple[Expr, ...]:
    """d(roots)/d(param(0)), using the natural sides of cpp/eval/src/expr_ops.cpp."""
    roots = tuple(map(X.lift, roots))
    graph = X.Graph()
    for root in roots:
        graph.index(root)

    # Only lower slopes on paths from the seed to a requested slope. A sampled
    # coefficient or the predicate of a choice needs its value, not its slope.
    varying = {X.param(0)}
    for e in graph.nodes:
        if any(a in varying for a in e.args):
            varying.add(e)
    needed = set(roots)
    for e in reversed(graph.nodes):
        if e not in needed or e not in varying or e.type == X.Type.Bool or e.op in (Op.Floor, Op.Ceil):
            continue
        if e.op in (Op.LoopResult, Op.Mod, Op.Sampled, Op.Field):
            _unsupported(e)
        needed.update(e.args[1:] if e.op == Op.Select else e.args)

    slopes = {}
    for e in graph.nodes:
        slopes[e] = _slope(e, slopes) if e in needed and e in varying else _ZERO
    return tuple(slopes[r] for r in roots)


def _unsupported(e: Expr) -> NoReturn:
    name = {Op.LoopResult: "Loop (loop or summation)", Op.Mod: "Mod (%)", Op.Sampled: "Sampled", Op.Field: "a read of a field"}.get(e.op)
    if name is None:
        name = next((k for k, v in vars(Op).items() if v == e.op), str(e.op))
    raise NotImplementedError(f"curve derivative: {name} depends on the curve parameter; "
                              "rewrite it with arithmetic, elementary functions or where()")


def _guard(tangent: Expr, result: Expr) -> Expr:
    # Match tmul and division at singularities, but keep the arithmetic
    # branch at ordinary zeros: its derivative need not be zero there.
    # 0 * result is zero for every finite result, NaN otherwise.
    return X.where((tangent == 0) & (0 * result != 0), 0, result)


def _scale(tangent: Expr, factor: Expr) -> Expr:
    if tangent.op == Op.Const:
        if tangent.value == 0:
            return _ZERO
        return factor if tangent.value == 1 else factor * tangent
    if factor.op == Op.Const and math.isfinite(factor.value):
        return factor * tangent
    return _guard(tangent, factor * tangent)


def _sum(a: Expr, b: Expr) -> Expr:
    return b if a is _ZERO else a if b is _ZERO else a + b


def _negative(a: Expr) -> Expr:
    # Natural side includes -0. The reciprocal distinguishes the two zeros.
    return (a < 0) | (1 / a < 0)


# Chain factors in terms of the argument and the existing result.
_FACTORS = {
    Op.Sin: lambda a, y: X.cos(a),
    Op.Cos: lambda a, y: -X.sin(a),
    Op.Tan: lambda a, y: 1 + y * y,
    Op.Asin: lambda a, y: 1 / X.sqrt(1 - a * a),
    Op.Acos: lambda a, y: -1 / X.sqrt(1 - a * a),
    Op.Atan: lambda a, y: 1 / (1 + a * a),
    Op.Sinh: lambda a, y: X.cosh(a),
    Op.Cosh: lambda a, y: X.sinh(a),
    Op.Tanh: lambda a, y: 1 - y * y,
    Op.Exp: lambda a, y: y,
    Op.Log: lambda a, y: 1 / a,
    Op.Sqrt: lambda a, y: 0.5 / y,
}


def _slope(e: Expr, d: dict[Expr, Expr]) -> Expr:
    op = e.op
    if op == Op.Param:
        return _ONE
    if op in (Op.Floor, Op.Ceil) or e.type == X.Type.Bool:
        return _ZERO
    if op in (Op.Select, Op.Min, Op.Max):
        a, b = e.args[-2:]
        if d[a] is d[b]:
            return d[a]
        if op == Op.Select:
            return X.where(e.args[0], d[a], d[b])
        if op == Op.Min:
            return X.where((a < b) | ((a == b) & _negative(a)), d[a], d[b])
        return X.where((b < a) | ((a == b) & ~_negative(a)), d[a], d[b])

    a = e.args[0]
    da = d[a]
    if op in _FACTORS:
        return _scale(da, _FACTORS[op](a, e))
    if op == Op.Neg:
        return -da
    if op == Op.Abs:
        return X.where(_negative(a), -da, da)

    if len(e.args) != 2:
        _unsupported(e)
    b = e.args[1]
    db = d[b]
    if op == Op.Add:
        return _sum(da, db)
    if op == Op.Sub:
        return da if db is _ZERO else da - db
    if op == Op.Mul:
        return _sum(_scale(da, b), _scale(db, a))
    if op == Op.Div:
        num = da - _scale(db, e)
        return _guard(num, num / b)
    if op == Op.Atan2:
        num = _scale(da, b) - _scale(db, a)
        return _guard(num, num / (b * b + a * a))
    if op == Op.Pow:
        if b is X.const(2):
            return _scale(da, 2 * a)
        # The two partials vanish at b == 0 and e == 0 respectively.
        base = _scale(da, _scale(b, a**(b - 1))) if da is not _ZERO else _ZERO
        exponent = _scale(db, _scale(e, X.log(a))) if db is not _ZERO else _ZERO
        return _sum(base, exponent)
    _unsupported(e)

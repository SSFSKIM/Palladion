"""A function of the script's as a field of a shader (package.fbs ShaderFormula): `way=lambda x, y, t: ...`, which Slang asks as
`p.way.at(float3(x, y, at.seconds))`. What of it does not depend on what the shader asks is worked out once a frame, as a value of the
shader's beside its other fields, and the rest is written in Slang by the build (cpp/render/expr's emit_slang)."""

from __future__ import annotations

import inspect
import re
from collections.abc import Callable
from typing import NamedTuple

import numpy as np

from palladion import expr as X
from palladion.expr import Expr, Op, Type
from palladion.theme.colors import Color, LiveColor, color

_MOVES = (Op.Time, Op.Read, Op.Column, Op.Sampled, Op.Field)  # of these a formula that a shader asks can hold nothing
MOST = 1024


class Formula(NamedTuple):
    """What the record takes of one: its outputs over param(0) to param(takes - 1), and after those what it is `given`."""

    takes: int
    outputs: tuple[Expr, ...]
    given: tuple[Expr, ...]


def declared(texts, name: str) -> tuple[int, int] | None:
    """How many numbers the field takes and gives by its declaration in one of `texts`, the Params of the shader's type; None for one that
    isn't found, about which the build speaks."""
    for text in texts:
        if m := re.search(rf"\bFormula([1-4])\s*<\s*float([2-4]?)\s*>\s+(?:\w+\s*,\s*)*{name}\s*[;,=]", text):
            return int(m[1]), int(m[2] or 1)
    return None


def arguments(fn: Callable, what: str, wanted: int | None) -> int:
    """How many numbers `fn` is called with: `wanted`, where it takes that many."""
    try:
        of = list(inspect.signature(fn).parameters.values())
    except (TypeError, ValueError):  # numpy's
        return wanted or getattr(fn, "nin", 1)
    kinds = inspect.Parameter
    places = [p for p in of if p.kind in (kinds.POSITIONAL_ONLY, kinds.POSITIONAL_OR_KEYWORD)]
    least = sum(p.default is kinds.empty for p in places)
    most = 4 if any(p.kind is kinds.VAR_POSITIONAL for p in of) else len(places)
    if any(p.kind is kinds.KEYWORD_ONLY and p.default is kinds.empty for p in of):
        raise TypeError(f"{what}: a function that a shader asks is handed numbers by their places, and this one has an argument that only a name gives")
    takes = least if wanted is None else wanted
    if not least <= takes <= most or not 1 <= takes <= 4:
        counted = f"{least}" if least == most else f"{least} to {most}"
        raise TypeError(f"{what}: a function of {counted} argument{'s' * (counted != '1')}" + (
            f", and the shader asks it at {takes}: Formula{takes} is how it declares the field" if wanted else "; a shader asks one at 1 to 4 numbers"))
    return takes


def _numbers(got, what: str, gives: int | None) -> tuple[Expr, ...]:
    """What the function answered, as as many numbers as the shader is given."""
    if isinstance(got, (str, Color, LiveColor)):
        c = color(got)
        got = (*c, 1.0 if isinstance(c, LiveColor) else float(c.to_rgba()[3])) if gives == 4 else tuple(c)[:3]
    if not isinstance(got, (tuple, list, np.ndarray)):
        got = (got,) * (gives or 1)
    try:
        got = tuple(X.lift(v) for v in got)
    except (TypeError, ValueError):
        raise TypeError(f"{what}: a function that a shader asks gives a number, up to 4 of them, or a colour, not {got!r}") from None
    if len(got) != gives and (gives or not 1 <= len(got) <= 4):
        raise ValueError(f"{what}: the function gives {len(got)} numbers, and " + (f"the shader's field takes {gives}" if gives else "a shader takes 1 to 4"))
    return tuple(X.where(v, 1.0, 0.0) if v.type == Type.Bool else v for v in got)


def traced(fn: Callable, what: str, shape: tuple[int, int] | None) -> Formula:
    """`fn` as a formula of the shape that the shader declares."""
    takes = arguments(fn, what, shape[0] if shape else None)
    outputs = _numbers(fn(*(X.param(k) for k in range(takes))), what, shape[1] if shape else None)
    asks: dict[int, bool] = {}   # by a node's id, whether anything under it is one of the arguments
    moves: dict[int, bool] = {}  # and whether anything is the scene's or the time
    order, stack = [], [(e, False) for e in reversed(outputs)]
    while stack:
        e, ready = stack.pop()
        if id(e) in asks:
            continue
        if not ready:
            stack.append((e, True))
            stack.extend((a, False) for a in reversed(e.args) if id(a) not in asks)
            continue
        asks[id(e)] = e.op == Op.Param or any(asks[id(a)] for a in e.args)
        moves[id(e)] = e.op in _MOVES or any(moves[id(a)] for a in e.args)
        order.append(e)
    given: list[Expr] = []
    known: dict[int, Expr] = {}
    seen, stack = set(), list(reversed(outputs))
    while stack:
        e = stack.pop()
        if id(e) in seen or not moves[id(e)]:
            continue
        seen.add(id(e))
        if not asks[id(e)] and not e.has_loop and e.type != Type.Tuple:
            p = X.param(takes + len(given))
            known[id(e)] = p if e.type == Type.F64 else p > 0.5
            given.append(e if e.type == Type.F64 else X.where(e, 1.0, 0.0))
        elif e.op in _MOVES:
            table = "numbers on a grid" if e.op == Op.Field else "a table"
            raise ValueError(f"{what}: the function looks {table} up at a place that the shader asks it at. Give the shader the numbers themselves as a field of "
                             "their own, a Field1 to Field3 or a Tex2D, and look them up there; the function says what is a formula")
        else:
            stack.extend(reversed(e.args))
    if len(given) > MOST:
        raise ValueError(f"{what}: the function goes by {len(given)} separate values of the scene; the most is {MOST}")
    return Formula(takes, X.replace_leaves(outputs, lambda leaf: None, known=known) if known else outputs, tuple(given))

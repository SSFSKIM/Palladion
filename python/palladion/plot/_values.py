"""Arithmetic of the coordinate systems on values (C3 AD3; V7): Manim's `interpolate`,
`normalize`, a dot product and dictionary merges, each exact on numbers and an
expression when an input is one.

On numbers each helper is Manim's own arithmetic, operation for operation, so the
goldens hold to the last bit's neighbourhood. On a value with an expression in it the
same formula is built through `Vector`'s arithmetic, which adds no node where a number
0 or 1 makes an operation an identity, so a coordinate the conversion does not touch
stays a number. A difference of two points that share an expression translation (two
ends of a line that an expression moved) cancels to a number, since a direction or a
length is constant under a translation.
"""

from __future__ import annotations

import itertools as it

import numpy as np

from palladion import expr as X
from palladion.expr import Expr
from palladion.mobject.values import Vector, fold, point, split_constant


def contains_expr(v) -> bool:
    """Whether `v` (a number, an expression, or a nested sequence or array) holds an expression."""
    if isinstance(v, Expr):
        return True
    if isinstance(v, np.ndarray):
        return v.dtype == object and any(contains_expr(x) for x in v.flat)
    if isinstance(v, (list, tuple)):
        return any(contains_expr(x) for x in v)
    return False


def constant(v):
    """`v` as a number where it is a constant (a number, or an expression a concrete read
    evaluates: C3 AD3's binding time), else None: the one test of whether a range end,
    a z or a derived graph's input varies."""
    if isinstance(v, Expr):
        try:
            return float(v)
        except Exception:  # noqa: BLE001 -- a read that needs a varying value: not a constant
            return None
    return v


def varies(v) -> bool:
    """Whether `v` (a value, or a nested sequence or array) holds a value that is not constant."""
    if isinstance(v, Expr):
        return constant(v) is None
    if isinstance(v, np.ndarray):
        return v.dtype == object and any(varies(x) for x in v.flat)
    if isinstance(v, (list, tuple)):
        return any(varies(x) for x in v)
    return False


def expr_batch(rows) -> np.ndarray:
    """A batch (an array of points or numbers) holding an expression, with every element
    an `Expr`: numpy's ufuncs act on an object array element by element, so a constant
    element is lifted to a constant expression, which still reads as its number."""
    out = np.array(rows, dtype=object)
    flat = out.reshape(-1)
    flat[:] = [X.lift(v) for v in flat]
    return out


def has_expr(v) -> bool:
    if isinstance(v, Expr):
        return True
    return isinstance(v, np.ndarray) and v.dtype == object


def interpolate(start, end, alpha):
    """Manim's `interpolate`, `(1 - alpha) * start + alpha * end`, on numbers; with an
    expression, `start + alpha * (end - start)`, the same value in fewer nodes, the
    difference cancelling a translation the two ends share."""
    if not (has_expr(start) or has_expr(end) or has_expr(alpha)):
        return (1 - alpha) * start + alpha * end
    alpha = fold(alpha)
    if np.ndim(start) == 0 and np.ndim(end) == 0:
        return fold(start + alpha * (end - start))
    s = point(list(start))
    a = Vector([alpha] * len(s)) if isinstance(alpha, Expr) else alpha
    return s + a * difference(end, start)


def difference(a, b):
    """`a - b` for two points, cancelling an expression the two share."""
    if not (has_expr(a) or has_expr(b)):
        return np.asarray(a) - np.asarray(b)
    out = []
    for x, y in zip(a, b, strict=True):
        ex, cx = split_constant(x)
        ey, cy = split_constant(y)
        out.append(cx - cy if ex is ey else fold(x - y))
    return point(out)


def normalize(vect, fall_back=None):
    """Manim's `normalize` (`manim/utils/space_ops.py`); `vect` must be numbers."""
    norm = np.linalg.norm(vect)
    if norm > 0:
        return np.array(vect) / norm
    return fall_back or np.zeros(len(vect))


def dot(a, b):
    """`np.dot(a, b)` for 1-D `a` and a constant `b`; a sum of expressions where `a` has them."""
    if not has_expr(a):
        return np.dot(a, b)
    total = 0.0
    for x, y in zip(a, b, strict=True):
        x = fold(x)
        if y == 0 or (not isinstance(x, Expr) and x == 0):
            continue
        term = x if y == 1 else x * y
        total = term if (not isinstance(total, Expr) and total == 0) else total + term
    return fold(total)


def merge_dicts_recursively(*dicts: dict) -> dict:
    """Manim's (`manim/utils/config_ops.py`): later dicts win; dict values merge."""
    result: dict = {}
    for key, value in it.chain(*(d.items() for d in dicts)):
        if key in result and isinstance(result[key], dict) and isinstance(value, dict):
            result[key] = merge_dicts_recursively(result[key], value)
        else:
            result[key] = value
    return result


def update_dict_recursively(current_dict: dict, *others: dict) -> None:
    current_dict.update(merge_dicts_recursively(current_dict, *others))

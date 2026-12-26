"""Traverse expression roots in authored values without losing container identity."""

import numpy as np

from palladion import expr as X
from palladion.theme.colors import LiveColor, ManimColor, _computed


PLAIN = frozenset((int, float, bool, str, bytes, type(None)))  # what holds none, told by its type alone
_NONE = PLAIN | {ManimColor}


def expressions(v, out: list) -> list:
    """The expressions in `v`, through tuples, lists, sets that don't change, dicts and object arrays."""
    if isinstance(v, X.Expr):
        out.append(v)
    elif isinstance(v, (tuple, list, frozenset)):
        for x in v:
            if type(x) not in _NONE:
                expressions(x, out)
    elif isinstance(v, dict):
        for x in v.values():
            if type(x) not in _NONE:
                expressions(x, out)
    elif isinstance(v, np.ndarray) and v.dtype == object:
        for x in v.flat:
            expressions(x, out)
    elif (stands := getattr(type(v), "_stands_for", None)) is not None:  # one of many copies: the point where it is
        expressions(stands(v), out)
    return out


def mapped(v, new: dict, memo=None):
    """`v` with each expression `e` replaced by `new[id(e)]`: new containers where
    anything changed, `v` itself where nothing did. Share a memo across
    related fields when a container's identity marks an authored write."""
    if memo is not None and id(v) in memo:
        return memo[id(v)]
    result = _mapped(v, new, memo)
    if memo is not None and result is not v:
        memo[id(v)] = result
    return result


def _mapped(v, new, memo):
    if isinstance(v, X.Expr):
        return new.get(id(v), v)
    if isinstance(v, (tuple, list)):
        xs = [mapped(x, new, memo) for x in v]
        if all(a is b for a, b in zip(xs, v, strict=True)):
            return v
        if isinstance(v, LiveColor):
            return _computed(xs)
        return type(v)(*xs) if hasattr(v, "_fields") else type(v)(xs)
    if isinstance(v, frozenset):
        out = frozenset(mapped(x, new, memo) for x in v)
        return v if out == v else out
    if isinstance(v, dict):
        out = {k: mapped(x, new, memo) for k, x in v.items()}
        return v if all(out[k] is v[k] for k in v) else out
    if isinstance(v, np.ndarray) and v.dtype == object:
        out = np.empty_like(v)
        changed = False
        for i, x in enumerate(v.flat):
            out.flat[i] = y = mapped(x, new, memo)
            changed = changed or y is not x
        return out if changed else v
    if (stands := getattr(type(v), "_stands_for", None)) is not None:
        at = stands(v)
        return v if (now := mapped(at, new, memo)) is at else now
    return v

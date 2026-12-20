"""Traverse expression roots in authored values without losing container identity."""

import numpy as np

from palladion import expr as X


def expressions(v, out: list) -> list:
    """The expressions in `v`, through tuples, lists, dicts and object arrays."""
    if isinstance(v, X.Expr):
        out.append(v)
    elif isinstance(v, (tuple, list)):
        for x in v:
            expressions(x, out)
    elif isinstance(v, dict):
        for x in v.values():
            expressions(x, out)
    elif isinstance(v, np.ndarray) and v.dtype == object:
        for x in v.flat:
            expressions(x, out)
    return out


def mapped(v, new: dict):
    """`v` with each expression `e` replaced by `new[id(e)]`: new containers where
    anything changed, `v` itself where nothing did."""
    if isinstance(v, X.Expr):
        return new.get(id(v), v)
    if isinstance(v, (tuple, list)):
        xs = [mapped(x, new) for x in v]
        if all(a is b for a, b in zip(xs, v, strict=True)):
            return v
        return type(v)(xs) if type(v) in (tuple, list) else type(v)(*xs)
    if isinstance(v, dict):
        out = {k: mapped(x, new) for k, x in v.items()}
        return v if all(out[k] is v[k] for k in v) else out
    if isinstance(v, np.ndarray) and v.dtype == object:
        out = np.empty_like(v)
        changed = False
        for i, x in enumerate(v.flat):
            out.flat[i] = y = mapped(x, new)
            changed = changed or y is not x
        return out if changed else v
    return v

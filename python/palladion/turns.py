"""`turn`: a turn in space, as the four numbers x, y, z, w that a row, a camera and a thing take; and what else says one."""

from __future__ import annotations

import numpy as np

from palladion import expr as X
from palladion.expr import Expr
from palladion.mobject.values import as_point
from palladion.theme import constants as C

_ALIKE = 1e-9  # the square of the sine between two axes that say no more than one of them


class Turns(np.ndarray):
    """What `turn` gives of numbers: four of them are one turn, however many rows there are."""


def _is_live(v) -> bool:
    return isinstance(v, Expr) or isinstance(v, np.ndarray) and v.dtype == object or isinstance(v, (tuple, list)) and any(map(_is_live, v))


def turn(angle=None, axis=C.OUT, **axes):
    """A turn in space, for the `turn` of a row or of a camera. `P.turn(angle, axis)` is by `angle` radians about `axis`.

    `P.turn(x=tangent, z=normal)` says where the thing's own axes point: the first that you name exactly, the second as nearly
    as it can. One alone, `P.turn(z=normal)`, goes there by the shortest way. Of arrays, angles or rows by 3, it gives a row
    for each; of what follows a value, expressions."""
    if angle is not None:
        if axes:
            raise TypeError(f"turn(angle, {next(iter(axes))}=...): by an angle about an axis, or to where two of its axes point, not both")
        return _about(angle, axis)
    if unknown := next((n for n in axes if n not in ("x", "y", "z")), None):
        raise TypeError(f"turn({unknown}=...): turn(angle, axis), or one or two of x=, y= and z=, where the thing's own axes point")
    if not 1 <= len(axes) <= 2:
        raise TypeError("turn(): " + ("two of its axes say how a thing is turned, and the third follows" if axes else
                                      "turn(angle, axis), or one or two of x=, y= and z=, where the thing's own axes point"))
    names, live = ["xyz".index(n) for n in axes], any(map(_is_live, axes.values()))
    ways = []
    for name, v in axes.items():
        if live:
            of = [X.lift(c) for c in as_point(v, f"turn({name}=...)")]
            long2 = sum(c * c for c in of)
            ways.append([c / X.sqrt(X.maximum(long2, 1e-24)) for c in of])
            continue
        of = np.asarray(v, float)
        if of.ndim == 0 or of.shape[-1] != 3:
            raise ValueError(f"turn({name}=...): a direction of 3 numbers, or rows of them, not {of.shape} numbers")
        long = np.linalg.norm(of, axis=-1, keepdims=True)
        if not (long > 0).all():
            row = "" if of.ndim == 1 else " in row " + ", ".join(map(str, np.argwhere(~(long[..., 0] > 0))[0]))
            raise ValueError(f"turn({name}=...): a direction of no length{row}")
        ways.append(list(np.moveaxis(of / long, -1, 0)))
    q = _to(names, ways, X if live else np)
    return tuple(q) if live else np.stack(np.broadcast_arrays(*q), -1).view(Turns)


def _about(angle, axis):
    if _is_live(angle) or _is_live(axis):
        x, y, z = as_point(axis, "axis")
        long = X.sqrt(x * x + y * y + z * z)
        half = 0.5 * angle
        s = X.sin(half) / long
        return s * x, s * y, s * z, X.cos(half)
    a, half = np.asarray(axis, float), 0.5 * np.asarray(angle, float)
    long = np.linalg.norm(a, axis=-1, keepdims=True)
    if a.shape[-1] != 3 or not (long > 0).all():
        raise ValueError(f"turn(axis={axis!r}): a direction of 3 numbers, not all of them 0")
    half, a = np.broadcast_arrays(half[..., None], a / long)
    return np.concatenate([np.sin(half) * a, np.cos(half[..., :1])], axis=-1).view(Turns)


def quaternion(angle, axis=C.OUT):
    """`turn(angle, axis)` by the name that it had until the fifty-second landing, so that the films which say it still build."""
    return _about(angle, axis)


# Of numbers a component is an array, of values that change an expression, and `m` the functions of either.
def _cross(a, b) -> list:
    return [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]]


def _to(names: list[int], ways: list, m) -> list:
    """The turn that takes the axis `names[0]` to `ways[0]`, and the other as near to the other as it goes."""
    i, u = names[0], ways[0]
    # The shortest way. To the opposite there are many, and it goes about z, or, of z itself, about x.
    k, over = (i + 1) % 3, (i + 2) % 3
    near = 1.0 + u[i]
    flips = near < 1e-15
    alone = [0.0] * 4
    alone[k], alone[over], alone[3] = -1.0 * u[over], u[k], near  # the axis times its way, and 1 + the cosine
    long = m.sqrt(m.maximum(sum(c * c for c in alone), 1e-300))
    alone = [m.where(flips, 1.0 if a == (0 if i == 2 else 2) else 0.0, c / long) for a, c in enumerate(alone)]
    if len(names) == 1:
        return alone
    j, v = names[1], ways[1]
    along = sum(a * b for a, b in zip(u, v, strict=True))
    v = [b - along * a for a, b in zip(u, v, strict=True)]
    apart = sum(c * c for c in v)
    long = m.sqrt(m.maximum(apart, 1e-300))
    v = [c / long for c in v]
    third = _cross(u, v) if (j - i) % 3 == 1 else _cross(v, u)
    columns: list = [None] * 3
    columns[i], columns[j], columns[3 - i - j] = u, v, third
    both = _of_matrix([[columns[c][r] for c in range(3)] for r in range(3)], m)
    return [m.where(apart < _ALIKE, a, b) for a, b in zip(alone, both, strict=True)]


def _of_matrix(r, m) -> list:
    """The turn of a rotation matrix, by the largest of its four numbers."""
    of = [[1 + r[0][0] - r[1][1] - r[2][2], r[0][1] + r[1][0], r[0][2] + r[2][0], r[2][1] - r[1][2]],
          [r[0][1] + r[1][0], 1 - r[0][0] + r[1][1] - r[2][2], r[1][2] + r[2][1], r[0][2] - r[2][0]],
          [r[0][2] + r[2][0], r[1][2] + r[2][1], 1 - r[0][0] - r[1][1] + r[2][2], r[1][0] - r[0][1]],
          [r[2][1] - r[1][2], r[0][2] - r[2][0], r[1][0] - r[0][1], 1 + r[0][0] + r[1][1] + r[2][2]]]
    best, most = of[3], of[3][3]
    for k in range(3):
        more = of[k][k] > most
        best = [m.where(more, a, b) for a, b in zip(of[k], best, strict=True)]
        most = m.where(more, of[k][k], most)
    long = m.sqrt(sum(c * c for c in best))
    return [c / long for c in best]


def as_turn(v, said: str, refuse):
    """What an author gives as a turn, as its four numbers: these, or a 3 by 3 rotation matrix, whose columns are where the
    thing's own axes point; None where it is neither. Of numbers an array, with as many rows before as it is given."""
    if _is_live(v):
        rows = list(v) if not isinstance(v, Expr) else []
        if len(rows) == 4 and not any(isinstance(c, (tuple, list, np.ndarray)) for c in rows):
            return tuple(rows)
        if len(rows) == 3 and all(isinstance(c, (tuple, list, np.ndarray)) and len(c) == 3 for c in rows):
            return tuple(_of_matrix([[X.lift(c) for c in row] for row in rows], X))
        return None
    try:
        a = np.asarray(v, float)
    except (TypeError, ValueError):
        return None
    if a.ndim >= 1 and a.shape[-1] == 4:
        return a.view(Turns)
    if a.ndim < 2 or a.shape[-2:] != (3, 3):
        return None
    off = np.abs(np.swapaxes(a, -1, -2) @ a - np.eye(3)).max(axis=(-1, -2))
    if not (off < 1e-3).all() or not (np.linalg.det(a) > 0).all():
        refuse(f"{said}: a 3 by 3 matrix that is no rotation: " + (
            "its columns, where the thing's own axes point, are each 1 long and at right angles to each other" if not (off < 1e-3).all()
            else "it mirrors. The third of its columns is the cross product of the first two"))
    q = _of_matrix([[a[..., r, c] for c in range(3)] for r in range(3)], np)
    return np.stack(q, -1).view(Turns)


__all__ = ["quaternion", "turn"]

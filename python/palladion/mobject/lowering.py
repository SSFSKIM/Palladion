"""Lowering an `.animate` chain (`animate.py`) to clips (C3 AD7; owner V3): the composed map
of a view's recorded edits, `x -> A x + b`, as progress clips of a node's translation,
angle and scale. Without a turn these are Manim's straight lines (a translation and a
scale per axis); with one, a turn about the map's fixed point, scaled by a factor of
either sign, so the ends are Manim's. Paint and tracker values move from the current
value toward their targets.
"""

from __future__ import annotations

import math

import numpy as np

from palladion.timeline.animation import Change

from .frame import add, affine_vector
from .values import fold

_TOL = 1e-12


def _from_current():
    from palladion.core import FROM_CURRENT

    return FROM_CURRENT


def _toward(target: tuple, r_of):
    def value(p, cur):
        r = r_of(p)
        return tuple(add(c, r * add(t, -c)) for c, t in zip(cur, target, strict=True))

    return value


def _composed(v):
    """The composed map of the view's edits, `x -> A x + b`, with the total turn about
    OUT and the first turn's point (None when nothing turns); refused here, at the
    author's line, when a node's transform could not follow it."""
    A = np.identity(3)
    b = [0.0, 0.0, 0.0]
    theta, centre = 0.0, None
    for op in v._ops:
        if op[0] == "shift":
            b = [add(b[i], op[1][i]) for i in range(3)]
            continue
        L, about, turn = op[1], op[2], op[3]
        if turn is not None:
            theta += turn
            if centre is None:
                centre = [fold(c) for c in about]
        A = L @ A
        b = affine_vector(L, b, about)
    k = None
    if centre is not None:  # A's plane part must be k · R(theta), k of either sign
        A2 = A[:2, :2]
        Rt = np.array([[math.cos(theta), -math.sin(theta)], [math.sin(theta), math.cos(theta)]])
        k = math.sqrt(abs(np.linalg.det(A2)))
        if np.max(np.abs(A2 + k * Rt)) < 1e-9 * max(1.0, k):
            k = -k  # a negative scale: the plane turned by a half turn more, kept as the scale's sign
        if not k or np.max(np.abs(A2 - k * Rt)) > 1e-9 * max(1.0, abs(k)) \
                or np.any(np.abs(A[2, :2]) > _TOL) or np.any(np.abs(A[:2, 2]) > _TOL):
            raise NotImplementedError(f"`.animate` on {v._real!r} turns it and stretches it unevenly, which a node's "
                                      "transform cannot hold (a shear): write the stretch as an animation of its "
                                      "own before the turn")
    return A, b, theta, centre, k


def _placement_changes(v, node, r_of) -> list[Change]:
    """The node's translation, angle and scale under the composed map of the view's edits."""
    if node.parent is not None and node.parent.parent is not None:
        raise NotImplementedError(f"`.animate` moves {v._real!r}, whose node is drawn inside another's "
                                  f"({node.parent.type_name}): a move in the scene's coordinates through its owner's "
                                  "transform is not available yet; animate the owner, or move the part before the "
                                  "timeline")
    A, b, theta, centre, k = _composed(v)
    out = []
    if centre is None:  # no turn: Manim's straight lines (a stretch of an unturned node)
        d = np.diag(A).copy()
        out.append(Change(node, "translation", _translation_lines(d, b, r_of)))
        if np.any(np.abs(d - 1) > _TOL):
            stretch = abs(d[0] - d[1]) > _TOL
            if stretch:
                _unturned(node, v)
            out.append(Change(node, "scale", _scale_lines(d, r_of), stretches=stretch))
        return out
    _unturned(node, v, angle_ok=True)
    A2 = A[:2, :2]
    kz = float(A[2, 2])
    M = np.identity(2) - A2
    if abs(np.linalg.det(M)) > 1e-9:  # the map's fixed point: the turn is about it
        Minv = np.linalg.inv(M)
        c = [add(Minv[i, 0] * b[0] if Minv[i, 0] else 0.0, Minv[i, 1] * b[1] if Minv[i, 1] else 0.0)
             for i in range(2)]
        e = [0.0, 0.0]
    else:  # whole turns: about the first turn's point, and what is left a move along a line
        c = centre[:2]
        e = [add(add(add(A2[i, 0] * c[0], A2[i, 1] * c[1]), b[i]), -c[i]) for i in range(2)]
    out.append(Change(node, "translation", _translation_turn(theta, k, kz, c, e, b[2], r_of)))
    out.append(Change(node, "angle", lambda p, cur: (add(cur[0], r_of(p) * theta),)))
    if abs(k - 1) > _TOL or abs(kz - 1) > _TOL:
        out.append(Change(node, "scale", _scale_lines(np.array([k, k, kz]), r_of)))
    return out


def _unturned(node, v, angle_ok: bool = False) -> None:
    """A stretch along the axes is a node's scale only where the node is not turned: its
    base must not be (a turn by a clip is the compile's to refuse)."""
    a = fold(node.base("angle"))
    q = [fold(c) for c in node.base("rotation")]
    turned = not angle_ok and (not isinstance(a, float) or abs(a) > _TOL)
    if turned or any(not isinstance(c, float) or abs(c) > _TOL for c in q[:3]):
        raise NotImplementedError(f"`.animate` stretches {v._real!r}, whose node is turned: in the scene's "
                                  "coordinates that is a shear, which a node's transform cannot hold: stretch it "
                                  "before it is turned, or write the shear as a warp (ApplyMatrix, V5)")


def _translation_lines(d, b, r_of):
    def value(p, cur):
        r = r_of(p)
        out = []
        for i in range(3):
            delta = add((d[i] - 1) * cur[i] if d[i] != 1 else 0.0, b[i])
            out.append(add(cur[i], r * delta) if _nonzero(delta) else cur[i])
        return tuple(out)

    return value


def _scale_lines(d, r_of):
    def value(p, cur):
        r = r_of(p)
        return tuple(cur[i] * add(1.0, r * (d[i] - 1)) if d[i] != 1 else cur[i] for i in range(3))

    return value


def _translation_turn(theta, k, kz, c, e, bz, r_of):
    """About `c` by `r · theta`, scaled by `1 + r (k - 1)`, plus `r · e`; z along a line."""
    from palladion import expr as X

    def value(p, cur):
        r = r_of(p)
        a = r * theta
        cs, sn = X.cos(a), X.sin(a)
        s = add(1.0, r * (k - 1))
        dx, dy = add(cur[0], -c[0]), add(cur[1], -c[1])
        x = add(add(c[0], s * add(cs * dx, -(sn * dy))), r * e[0] if _nonzero(e[0]) else 0.0)
        y = add(add(c[1], s * add(sn * dx, cs * dy)), r * e[1] if _nonzero(e[1]) else 0.0)
        z = add(cur[2], r * add((kz - 1) * cur[2] if kz != 1 else 0.0, bz)) if (kz != 1 or _nonzero(bz)) else cur[2]
        return (x, y, z)

    return value


def _nonzero(v) -> bool:
    v = fold(v)
    return not isinstance(v, (int, float)) or v != 0

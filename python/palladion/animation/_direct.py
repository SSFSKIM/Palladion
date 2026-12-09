"""Changes written directly, per node and property (C3 V5; AD7), for the animations whose
arithmetic the recorded chain (`recorded.py`) cannot hold: a turn composed with a scale
of 0 (`SpinInFromNothing`), a move along an arc (`CyclicReplace`), a turn out of the
plane (`Rotate` and `Rotating` about another axis).

Each is Manim's map of a point at a progress, an affine map of the points, written as
the node's translation, angle, scale or rotation from their values when the animation
starts and from reads captured then (the about-point, a mobject's centre). A node holds
`T · R · Rz(angle) · S` (the evaluator's `local_transform`): a map `x -> M x + c - M c`
of the scene, `M` a turn times a factor, is `T -> c + M (T - c)` with the turn on `R`
(or on `angle` about OUT) and the factor on `S`.

What these read (the family, the drawn members a lag staggers, the pivot as a captured
read: an expression taken when the animation starts) is set up at the hand-over
(`_base.HandOver`).
"""

from __future__ import annotations

import numpy as np

from palladion import expr as X
from palladion.mobject.frame import add


def placed(handle, what: str, members=None) -> list[tuple]:
    """`(node, index, count)` of each node a map of `handle`'s family moves: each node at
    the scene's root (or still to be put there), one drawn inside another of the family
    moving with it. Under a lag, `members` are the drawn members in Manim's order
    (`family_members_with_points()`, asked before any clip is written: once a node is
    animated its points are not read), and each node is one of them, at its index."""
    from palladion.mobject.handle import family_nodes
    from palladion.mobject.membership import _is_root

    nodes = family_nodes([handle], what)
    ids = {id(n) for n in nodes}
    top = []
    for n in nodes:
        if n.parent is None or _is_root(n.parent):
            top.append(n)
            continue
        p = n.parent
        while p is not None and not _is_root(p) and id(p) not in ids:
            p = p.parent
        if p is None or _is_root(p):
            raise NotImplementedError(f"{what} moves {handle!r}, whose node is drawn inside another's "
                                      f"({n.parent.type_name}): a move in the scene's coordinates through its owner's "
                                      "transform is not available yet; animate the owner, or move the part before the "
                                      "timeline")
    if members is None:
        return [(n, 0, 1) for n in top]
    index = {id(m.node): i for i, m in enumerate(members) if m.node is not None}
    roots = {id(n) for n in top}
    if len(members) > 1 and (len(index) != len(members) or roots != set(index)):
        raise NotImplementedError(f"{what}(lag_ratio=...) staggers the drawn members of {handle!r}, which a node of it "
                                  "carries as one: one transform cannot stagger what it carries; write it without a "
                                  "lag_ratio, or stagger animations of its own members")
    return [(n, index.get(id(n), 0), len(members)) for n in top]


def scales_plainly(handle) -> bool:
    """Whether `handle`'s own `scale` is the plain map `x -> p + k (x - p)` of its family's
    points and nothing else: its `scale(k, about_point=p)`, recorded on a chain that is
    discarded, edits each carrier by exactly that map, once, and records nothing more (no
    paint or style, no value, no turn). A `scale` that also sets the stroke, or keeps tips
    at their size (and reads the points to do it, which the chain refuses), is not.

    The kernel's own question (`scales_plainly` of `mobject/animate.py`, in the line-ends
    patch V3 takes) is the same; once it is on the base this is a call to it."""
    k, about = 0.75, np.array([0.375, -0.25, 0.125])  # a factor and a point no default coincides with
    chain = handle.animate
    try:
        chain.scale(k, about_point=about)
    except NotImplementedError:  # the class's `scale` reads the points: it is more than the map
        return False
    vs = chain._views
    carriers = {id(c) for c in vs.view(handle)._carriers()}
    for v in vs.views.values():
        real, ops = v._real, v._ops
        style, real_style = v.__dict__.get("_style"), real.__dict__.get("_style")
        if v._paint or v._values or v._drawn_whole or v._turned or (style is not None and (
                style.keys() != real_style.keys() or any(style[key] is not real_style[key] for key in style))):
            return False
        if id(v) not in carriers:
            if ops:
                return False
            continue
        if len(ops) != 1 or ops[0][0] != "affine" or ops[0][3] is not None:
            return False
        L, at = np.asarray(ops[0][1]), np.asarray(ops[0][2])
        if L.dtype == object or at.dtype == object or not (np.array_equal(L, k * np.identity(3))
                                                           and np.array_equal(at, about)):
            return False
    return not vs.turning


def own_scale(handle, what: str, how: str, *, grows: bool = False) -> None:
    """Refuses, at the hand-over, an animation whose Manim counterpart edits `handle` with
    its own `scale` (`how`: where Manim calls it) when that `scale` is not the plain map of
    its points (`scales_plainly`): Manim's points are then not one transform of its nodes.
    `grows`: the animation grows its subject from nothing, and `GrowArrow` grows an arrow."""
    if scales_plainly(handle):
        return
    if grows:
        remedy = ("to grow an arrow from its start, `GrowArrow` builds (it scales the tips with the line, as "
                  "Manim's `scale_tips=True` does)")
    else:
        remedy = ("the form that carries it is a morph to a copy edited by that `scale` (a Transform, C3 M3), which "
                  "is not available yet")
    raise NotImplementedError(f"{what} of {handle!r}: Manim's {what} {how} with the subject's own `scale`, and "
                              f"{handle!r}'s `scale` does more than scale its points (it keeps a part at its size or "
                              f"sets its style), so Manim's points are not one transform of its nodes; {remedy}")


def drawn(handle, lag_ratio) -> list | None:
    """The drawn members a lag staggers, in Manim's order, or None without a lag."""
    return handle.family_members_with_points() if lag_ratio else None


def captured_point(chain, handle, direction):
    """`handle`'s critical point toward `direction` (its centre for ORIGIN) as the chain
    reads it: the box when the animation starts, captured (AD7), with the chain's edits."""
    return [c for c in chain._views.view(handle).get_critical_point(direction)]


def turn_matrix(axis, phi) -> list[list]:
    """The turn by `phi` (an expression) about the unit `axis`, Rodrigues' formula: Manim's
    `rotation_matrix(phi, axis)`."""
    c, s = X.cos(phi), X.sin(phi)
    k = 1.0 - c
    x, y, z = (float(a) for a in axis)

    def term(i, j):
        u = (x, y, z)
        if i == j and u[i] * u[i] == 1:
            return 1.0
        out = k * (u[i] * u[j]) if u[i] * u[j] else 0.0
        if i == j:
            return add(c, out)
        w = {(0, 1): -z, (1, 0): z, (0, 2): y, (2, 0): -y, (1, 2): -x, (2, 1): x}[(i, j)]
        return add(out, s * w if w else 0.0)

    return [[term(i, j) for j in range(3)] for i in range(3)]


def about(M, cur, centre, factor=1.0) -> tuple:
    """`T -> T + (factor · M - I)(T - centre)`, which is `centre + factor · M (T - centre)`
    and gives `T` exactly where `factor · M` is the identity."""
    d = [add(cur[i], -centre[i]) if not _zero(centre[i]) else cur[i] for i in range(3)]
    out = []
    for i in range(3):
        acc = cur[i]
        for j in range(3):
            m = M[i][j]
            fm = m if _zero(m) or _one(factor) else factor * m
            coeff = add(fm, -1.0) if i == j else fm
            if not _zero(coeff):
                acc = add(acc, coeff * d[j])
        out.append(acc)
    return tuple(out)


def compose(q, cur) -> tuple:
    """The quaternion `q ⊗ cur` (x, y, z, w): the turn `cur`, then `q`."""
    qx, qy, qz, qw = q
    cx, cy, cz, cw = cur

    def dot(*pairs):
        acc = 0.0
        for a, b in pairs:
            if not (_zero(a) or _zero(b)):
                acc = add(acc, a * b)
        return acc

    return (dot((qw, cx), (qx, cw), (qy, cz), (_neg(qz), cy)),
            dot((qw, cy), (qy, cw), (qz, cx), (_neg(qx), cz)),
            dot((qw, cz), (qz, cw), (qx, cy), (_neg(qy), cx)),
            dot((qw, cw), (_neg(qx), cx), (_neg(qy), cy), (_neg(qz), cz)))


def _neg(v):
    return 0.0 if _zero(v) else -1.0 * v


def _zero(v) -> bool:
    return isinstance(v, (int, float)) and v == 0


def _one(v) -> bool:
    return isinstance(v, (int, float)) and v == 1


__all__ = ["scales_plainly", "own_scale", "placed", "drawn", "captured_point", "turn_matrix", "about", "compose"]

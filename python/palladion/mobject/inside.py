"""What in a layer goes by another part of it: `label.always.next_to(dot)` of `P.Layer(dot, label)`.

It is said in the scene, as everything is, and the layer carries both, as it carries whatever it holds: moved, turned or sized, it
takes the picture along, and the label with it. So what reads where a part is, reads that in the innermost layer that holds both,
and has it in the scene as that layer stood when it was said (`say`). A read that stayed the scene's would have the layer's moves
in it, and the layer would make them once more.

That is put down where the layer is about to move for the first time: before an edit of its place at a line, and as a timeline takes
it. What leaves the layer reads the scene again (`unsay`). A box is one along the scene's axes, so in a layer that is turned already
as it is said none is read (`left`): such a layer cannot be moved then: the line that would before the first play says so, and after it the compile.
"""

from __future__ import annotations

from dataclasses import replace

import numpy as np

from palladion import expr as X
from palladion.core.nodes import SAID_PLACES, Node, _Container

from .frame import linear_of

_BOXES = ("anchor_box", "points_box")


def _is_layer(n) -> bool:
    from .layer import Layer
    from .membership import _OWNER

    return isinstance(getattr(n, _OWNER, None), Layer)


def _above(n: Node, stop=None) -> list:
    """The nodes of the layers that hold `n`, the innermost first, up to `stop`."""
    out, p = [], n.parent
    while p is not None and p is not stop:
        if _is_layer(p):
            out.append(p)
        p = p.parent
    return out


def _to_scene(c: Node) -> tuple | None:
    """`(A, b)` with `x = A y + b` from what is drawn in `c` to the scene; None where that is no number here."""
    A, b = np.identity(3), np.zeros(3)
    while c is not None:
        t = c.base("translation")
        L = linear_of(c)
        if isinstance(c.parent, _Container) or L.dtype == object or any(isinstance(v, X.Expr) for v in t):
            return None
        A, b, c = L @ A, L @ b + np.array(t, float), c.parent
    return A, b


def _plus(terms, b):
    """The sum of `(factor, read)` and `b`, with nothing in it that adds or multiplies nothing."""
    out = None
    for k, e in terms:
        if k:
            e = e if k == 1. else k * e
            out = e if out is None else out + e
    return X.lift(b) if out is None else out if b == 0. else out + float(b)


def _mapped(r, frame, A, b):
    """The read `r` of a place as `A x + b` of what `frame` has there; None for a box that the map turns."""
    def of(component):
        return X.read(replace(r, component=component, frame=frame))

    if r.channel == "world":
        j, i = divmod(r.component, 4)
        return of(r.component) if i == 3 else _plus([(float(A[i, k]), of(4 * j + k)) for k in range(3)], float(b[i]) if j == 3 else 0.)
    side, i = divmod(r.component, 3)
    size = np.abs(A).max()
    along = [k for k in range(3) if abs(A[i, k]) > 1e-12 * size]
    if len(along) != 1:
        return None
    k, = along
    return _plus([(float(A[i, k]), of(3 * (side if A[i, k] > 0 else 1 - side) + k))], float(b[i]))


def place_read(e):
    """What the live read `e` of a place reads, or None."""
    r = e.owner if e.op == X.Op.Read else None
    return None if r is None or getattr(r, "captured", True) or r.channel not in ("world", *_BOXES) else r


def _within(n: Node, c: Node) -> bool:
    while n is not None and n is not c:
        n = n.parent
    return n is c


def reading(n: Node, maps: dict, real=lambda n: n):
    """`leaf(e)` for what `n` holds: how a live read of a part that a layer holds beside `n` is written. `maps`: those asked for
    so far. `real`: the node that one of a copy stands for, where `n` is of a copy of the layer."""
    above = [(c, real(c)) for c in _above(n)]

    def leaf(e):
        r = place_read(e)
        if r is None or r.frame is not None or r.node is n:
            return None
        part = real(r.node)
        here, both = next((cs for cs in above if _within(part, cs[1])), (None, None))
        if both is None or part is both:
            return None
        if id(here) not in maps:
            maps[id(here)] = _to_scene(here)
        return None if maps[id(here)] is None else _mapped(replace(r, node=part), both, *maps[id(here)])

    return leaf


def _replace(layer, of_node) -> None:
    """The reads in what places the parts of `layer`, by `of_node(node)(read)`: in their nodes, and in the points the script knows."""
    from palladion.timeline.view import replace_reads

    among = {}

    def looked_at(n) -> list:
        if id(n) not in among:
            among[id(n)] = placed(n) if _above(n) else []
        return among[id(n)]

    points = [(m, P) for m in layer.get_family() if m.node is not None and (P := m.__dict__.get("_pts")) is not None
              and P.dtype == object and looked_at(m.node)]
    for m, P in points:
        flat = [e for e in P.flat if isinstance(e, X.Expr)]
        new = dict(zip(map(id, flat), X.replace_leaves(flat, of_node(m.node)), strict=True))
        if any(new[id(e)] is not e for e in flat):
            m._pts = np.array([new.get(id(e), e) for e in P.flat], dtype=object).reshape(P.shape)
    replace_reads(layer.node, of_node=of_node, among=looked_at)


def say(layer) -> list:
    """What the parts of `layer` go by of one another, they go by in it from here on. What cannot (`left`)."""
    if not SAID_PLACES[0]:
        return []
    maps: dict = {}
    _replace(layer, lambda n: reading(n, maps))
    return left(layer.node)


def unsay(layer, leaving: list, to: Node | None) -> None:
    """Before the nodes `leaving` go out of `layer` under `to`: what goes by a place in a layer that holds no more both what
    reads it and what it reads, goes by the scene's, where that is now."""
    from palladion.timeline.view import _subtree

    out = {id(m) for n in leaving for m in _subtree(n)}
    left = [c for c in (layer.node, *_above(layer.node)) if to is None or not _within(to, c)]
    maps = {id(c): None if (m := _to_scene(c)) is None else (np.linalg.inv(m[0]), m[0], m[1]) for c in left}

    def of_node(n):
        def leaf(e):
            r = place_read(e)
            if r is None or maps.get(id(r.frame)) is None or id(n) not in out and id(r.node) not in out:
                return None
            inverse, _, b = maps[id(r.frame)]
            return _mapped(r, None, inverse, -inverse @ b)
        return leaf

    if left and SAID_PLACES[0]:
        _replace(layer, of_node)


def _placing(n: Node) -> list:
    """`(expressions, clip or None)` that say where `n` lies or what outline it has. Nothing where one goes by where `n` itself is in
    the scene: what is worked out from both places holds wherever the layer lies (a shadow's shape)."""
    from palladion.core.nodes import outline_exprs
    from palladion.core.properties import PLACING
    from palladion.timeline.view import _exprs, _fields

    props = n.stated_properties()
    out = [(es, c) for es, c in ((_exprs([[props[p] for p in PLACING if p in props], outline_exprs(n)], []), None),
                                 *((_exprs([_fields(c)], []), c) for c in n.clips() if c.prop.name in PLACING)) if es]
    above = {id(n), *map(id, _above(n))}
    return [] if any((r := place_read(e)) is not None and r.frame is None and id(r.node) in above
                     for es, _ in out for e in X.leaves(*es)) else out


def placed(n: Node) -> list:
    """The expressions that say where `n` lies or what outline it has (`_placing`)."""
    return [e for es, _ in _placing(n) for e in es]


def left(root: Node, more=()) -> list:
    """`(node, the box it reads, the layer, by what)` for each box that what a layer holds under `root` reads of what lies beside it,
    in the scene; by the clip that does, or None. `more`: `(node, expressions, by what)` that the nodes don't hold yet."""
    from palladion.timeline.view import _subtree

    out = []
    for n, exprs, by in (*((n, *it) for n in _subtree(root) if _above(n) for it in _placing(n)), *more):
        if not exprs or not (above := _above(n)):
            continue
        for e in X.leaves(*exprs):
            r = place_read(e)
            if r is not None and r.frame is None and r.node is not n and (
                    both := next((c for c in above if _within(r.node, c) and r.node is not c), None)) is not None:
                out.append((n, r.node, both, by))
    return out


__all__ = ["left", "place_read", "placed", "reading", "say", "unsay"]

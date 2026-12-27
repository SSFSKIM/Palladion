"""Bodies that several surfaces bound together (package.fbs Surface.body_with): the parts of a model's mesh in several
materials, the faces of a polyhedron.

Such surfaces are children of one node and name one `Skin`, which a copy of them shares. Which of them bound a body is
asked of their triangles, where something first cuts them, and holds where the same Cutters act on all of it and none of it
moves, comes or goes by itself."""

from __future__ import annotations

from typing import NamedTuple

import numpy as np

from palladion.expr import Expr

from . import meshes
from .nodes import _PLACED, Node, P, Surface


class Body(NamedTuple):
    surfaces: tuple  # of Surface, in their order below the node that holds them: how its cut faces look, the first says
    turned: frozenset  # the ids of those whose triangles run the other way round


class Skin:
    """What surfaces beside one another name in `Surface.skin`. `turns`: they are drawn from both sides, so one that faces
    inwards may be turned. `closed`: what the author says of all that bound no body alone, or None, by their triangles."""

    def __init__(self, turns: bool = False, closed: bool | None = None):
        self.turns, self.closed, self.known = turns, closed, {}
        self.told = False  # that one of them goes its own way (`cuts._apart`)

    def beside(self, n: Surface) -> list:
        return [n] if n.parent is None else [c for c in n.parent.children if isinstance(c, Surface) and c.skin is self]

    def bodies(self, n: Surface) -> list[Body]:
        """What `n` and those beside it bound, as they stand at the start; one that is a body by itself is none of these."""
        if self.closed is False:
            return []
        rest = [m for m in self.beside(n) if not m.alone()]
        if any(m.mesh is None or any(isinstance(v, Expr) for pid in _PLACED for v in m._props.get(pid, ())) for m in rest):
            return []
        places = [None if m.is_unplaced() else _placed(m) for m in rest]
        key = tuple((id(m.mesh[0]), id(m.mesh[1]), None if at is None else at.tobytes()) for m, at in zip(rest, places))
        if key not in self.known:
            parts = [(m.mesh[0].reshape(-1, 3) if at is None else m.mesh[0].reshape(-1, 3) @ at[:3, :3].T + at[:3, 3], m.mesh[1].reshape(-1, 3))
                     for m, at in zip(rest, places)]
            # The arrays, which the key names by their ids, are kept with the answer.
            self.known[key] = meshes.bodies(parts, self.turns, bool(self.closed)), [m.mesh for m in rest]
        return [Body(tuple(rest[i] for i in some), frozenset(id(rest[i]) for i in turned)) for some, turned in self.known[key][0]]


def _placed(n: Node) -> np.ndarray:
    from .lighting import _Start

    return _Start().placed(n)


def of(n: Surface) -> Body | None:
    """The body that `n` bounds with others."""
    if n.skin is None or n.alone():
        return None
    return next((b for b in n.skin.bodies(n) if any(m is n for m in b.surfaces)), None)


def all_bound(nodes) -> bool:
    """Whether each of the surfaces `nodes` bounds a body, alone or with those beside it."""
    asked: dict = {}
    for n in nodes:
        if n.skin is None or n.alone():
            if not n.alone():
                return False
            continue
        at = id(n.parent), id(n.skin)
        if at not in asked:
            asked[at] = {id(m) for b in n.skin.bodies(n) for m in b.surfaces}
        if id(n) not in asked[at]:
            return False
    return True


def firsts(nodes, whole: bool) -> list:
    """Of the surfaces `nodes`, those that say how the cut faces of a body look: `whole`, of one all of which is among them."""
    given = {id(n) for n in nodes}
    out, asked = [], {}
    for n in nodes:
        if n.skin is None or n.alone():
            if n.alone():
                out.append(n)
            continue
        at = id(n.parent), id(n.skin)
        if at not in asked:
            asked[at] = {id(b.surfaces[0]) for b in n.skin.bodies(n) if not whole or all(id(m) in given for m in b.surfaces)}
        if id(n) in asked[at]:
            out.append(n)
    return out


def _moments(scene) -> dict:
    """The moment of the film at which each interval that is pinned to one begins, by the interval's id."""
    return {id(c.b.target): (c.a.kind, id(c.a.target), c.lo) for c in scene._constraints if c.lo == c.hi and c.b.kind == 1}


def _comes(n: Node, moments: dict) -> tuple:
    """When `n` is there by itself, apart from what it hangs from."""
    opacity = n.base("opacity")
    return (str(n.base("visible")), not isinstance(opacity, Expr) and opacity == 0,
            *((c.kind, moments.get(id(c.interval), id(c.interval)), str(c.start), str(c.end)) for c in n._clips if c.prop.pid == P.Visible))


def breaks(b: Body, scene) -> Surface | None:
    """The one of a body's surfaces that moves, comes or goes by itself, so that they are sheets for the whole film."""
    moments = _moments(scene) if any(c.prop.pid == P.Visible for n in b.surfaces for c in n._clips) else {}
    comes = _comes(b.surfaces[0], moments)
    for n in b.surfaces:
        if any(c.prop.pid in _PLACED for c in n._clips) or _comes(n, moments) != comes:
            return n
    return None


def at_rest(n: Surface) -> tuple:
    """How the points of `n` lie in the body as it was made, in metres (package.fbs Surface.at_rest): `(matrix, sizes)`, a matrix of
    numbers, or None where the two are one, and the sizes that multiply what it gives where those follow a value, else None."""
    from palladion.mobject import frame
    from palladion.mobject.values import fold

    if n.rest is not None:
        return n.rest, None
    if n.made is None:
        return None, None
    place, turn, size = ([fold(v) for v in of] for of in n.made)
    if not n.inner:
        return (None, tuple(size)) if frame.is_live(*size) else (np.diag([*map(float, size), 1.0]), None)
    if frame.is_live(*size, *place, *turn):
        raise ValueError("its size follows a value, and it is one of several parts, each turned and placed in the whole")
    out = np.eye(4)
    out[:3, :3] = frame.quaternion_matrix(turn) @ np.diag(size)
    out[:3, 3] = place
    return out, None


def is_cut(n: Node) -> bool:
    while n is not None and not n.cut_by:
        n = n.parent
    return n is not None


def asked(n: Surface) -> list[Body]:
    """The bodies that the package is to speak of, by those of `n`'s skin: of what a Cutter acts on, all of it alike, and of
    what says what it is made of inside."""
    beside = n.skin.beside(n)
    if not any(P.CutColor in m._props or m.inside is not None for m in beside) and not any(m.cut_by for m in beside) and not is_cut(n):
        return []
    return [b for b in n.skin.bodies(n) if len({frozenset(map(id, m.cut_by)) for m in b.surfaces}) == 1
            and (is_cut(b.surfaces[0]) or any(P.CutColor in m._props or m.inside is not None for m in b.surfaces))]


def said(n: Surface, scene) -> dict:
    """What the package says of the surfaces of `n`'s skin that bound a body together: `id -> (the first of them, whether the
    triangles of this one are written the other way round)`."""
    return {id(m): (b.surfaces[0], id(m) in b.turned) for b in asked(n) if breaks(b, scene) is None for m in b.surfaces}

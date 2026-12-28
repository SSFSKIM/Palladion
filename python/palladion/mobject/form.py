"""What an animation makes of a node: the map `x -> A(p) x + b(p)` of the scene at its progress p (`Form`).

A node holds a place, a turn, a lean and a size, and any map that flattens nothing is a change of those. Most are said
shortly: a turn adds to `angle`, a stretch of what stands upright multiplies `scale`. That is so only while the node, and
what it is drawn inside, stand as the short changes need (`own`, `above`). Where they may not when the animation starts,
which the compile knows once every clip is written (`Compiler._settle_stands`), the same map is written at length: each
property is that part of the product of the map and what the node held (`frame.carried`).
"""

from __future__ import annotations

from dataclasses import replace

import numpy as np

from palladion import expr as X
from palladion.core.properties import LINEAR, PLACING
from palladion.timeline.animation import Change

from .frame import _alike, _is, add, affine_vector, carried, leans, less, matmul3, mul, own_linear, solid
from .values import fold, is_expr

_TOL = 1e-12
_FLAT = ((0, 2), (1, 2), (2, 0), (2, 1))  # what a map of the picture's plane leaves 0

# How a node stands, where that is not as a node of its own stands
TURNED, TILTED, LEANED, DEEP, UNEVEN, STRETCHED = (
    "turned", "turned out of the plane", "leaned", "leaned in depth", "stretched unevenly", "stretched")
# `UNEVEN` in the plane, a mirror included; `STRETCHED` along any axis against another


def _zero(v) -> bool:
    return not is_expr(v) and abs(v) <= _TOL


def stands(node) -> frozenset:
    """How `node` stands by its base (a baked call's node as the frame has it), a value that follows something being any."""
    from .frame import even

    q, (angle,), skew, size = (own_linear(node, prop) for prop in LINEAR)
    out = set()
    if not (_zero(q[0]) and _zero(q[1])):
        out |= {TURNED, TILTED}
    elif not (_zero(q[2]) and _zero(angle)):
        out.add(TURNED)
    if leans(skew):
        out.add(LEANED)
        if not (_zero(skew[1]) and _zero(skew[2])):
            out.add(DEEP)
    if size[0] is not size[1] and (is_expr(size[0]) or is_expr(size[1])
                                   or abs(size[0] - size[1]) > _TOL * max(abs(size[0]), abs(size[1]))):
        out |= {UNEVEN, STRETCHED}
    elif not even(node):
        out.add(STRETCHED)
    return frozenset(out)


def by_hand(lies) -> frozenset:
    """How a hand has turned what it has: `lies`, sixteen numbers, is how that lies then (`rig.holding`)."""
    M = np.reshape(lies, (4, 4))[:3, :3]
    if abs(M[2, 2] - 1.0) > 1e-6:
        return frozenset({TURNED, TILTED})
    return frozenset({TURNED}) if np.abs(M - np.identity(3)).max() > 1e-6 else frozenset()


class Form:
    """One animation's map of `node`: `at(p)` is `(A, b, turn)`, `turn` how far about OUT it has turned, which no matrix
    counts. `simple`: its changes while what `own` names isn't so of the node, nor what `above` names of any node it is
    drawn inside; without any it is written at length. `plane`: `at` keeps the picture's plane. How a hand has it is
    known where the animation starts (`by_hand`)."""

    def __init__(self, node, at, simple=(), *, own=(), above=(), plane=True, captured=True, chain=None):
        from .lowering import _chain, hand_of
        from .spin import on_card

        self.node, self.at, self.own, self.above = node, at, frozenset(own), frozenset(above)
        self.plane, self.captured, self.chain = plane, captured, chain
        self.short = {c.prop: c for c in simple}
        inside = _chain(node)
        self.general = not simple or bool(self.own & stands(node)) or any(self.above & stands(n) for n in inside) or (
            not captured and TURNED in self.above and hand_of(node) is not None)
        # Flat: the product stays in the plane, and the node keeps its `rotation`
        self.card = on_card(node)
        self.flat = plane and not solid(node) and TILTED not in stands(node) and DEEP not in stands(node) and (
            self.card or not any(stands(n) & {TILTED, DEEP} for n in inside))
        self._frame, self._held = None, {}
        if self.general and not captured:  # in an updater's step: read as the step has it, not when the change is asked
            self._held = {p: self._found(p) for p in LINEAR}
            if (above := self._above()) is not None:
                above[1]()

    def changes(self) -> list[Change]:
        """A change of each property, those that the map leaves alone as it is written now saying so (`Change.silent`)."""
        like = next(iter(self.short.values()), None)
        kept = dict(chain=self.chain) if like is None else dict(chain=like.chain, places=like.places)
        return [replace(c, value=self._value(p, c.value), form=self) for p, c in self.short.items()] + [
            Change(self.node, p, self._value(p, None), form=self, **kept) for p in PLACING if p not in self.short]

    def silent(self, prop: str) -> bool:
        return prop == "rotation" and self.flat if self.general else prop not in self.short

    def _value(self, prop, short):
        def value(p, cur):
            return self._made(prop, p, cur) if self.general else tuple(cur) if short is None else short(p, cur)

        return value

    # -- at length
    def _made(self, prop, p, cur) -> tuple:
        A, b, turn = self.at(p)
        if prop == "translation":
            return self._place(A, b, cur)
        found = {name: self._found(name, cur if name == prop else None) for name in LINEAR}
        parts = dict(zip(LINEAR, carried(found["rotation"], found["angle"][0], found["skew"], found["scale"],
                                         self._inside(A), turn=self._way(turn), flat=self.flat), strict=True))
        return (parts["angle"],) if prop == "angle" else tuple(parts[prop])

    def _found(self, prop, cur=None) -> tuple:
        """What the node held of `prop` as the animation starts, `cur` where that is given."""
        node = self.node
        if self.flat and prop == "rotation":
            return tuple(own_linear(node, prop))
        if cur is None and prop in self._held:
            return self._held[prop]
        n = getattr(type(node), prop).components
        out = tuple(node.read(prop, i, captured=self.captured) for i in range(n)) if cur is None else tuple(cur)
        return (out[0], 0.0, 0.0) if self.flat and prop == "skew" else out

    def _above(self) -> tuple | None:
        """`(W, t)`, the linear part (its columns) and the place that take what the node is placed in to the scene."""
        if self._frame is None or self._frame[0] != self.flat:
            from .lowering import _chain, _frame_place, _world_linear
            from .membership import in_hand

            node, held, got = self.node, in_hand(self.node), None
            if held is not None or _chain(node):
                W = _world_linear(node.parent if held is None else held, self.captured)
                if self.flat and not self.card:
                    W = [[0.0 if (i, j) in _FLAT else v for i, v in enumerate(col)] for j, col in enumerate(W)]
                got = W, _frame_place(node, W, self.captured)
            self._frame = self.flat, got
        return self._frame[1]

    def _inside(self, A) -> np.ndarray:
        """`A` in the coordinates the node is placed in."""
        A, above = np.asarray(A), self._above()
        if above is not None and not all(_is(A[i, j], 0.0) if i != j else _alike(A[i, i], A[0, 0])
                                         for i in range(3) for j in range(3)):
            from .lowering import _solve

            W = above[0]
            AW = matmul3(A, np.array(W, dtype=object).T)
            A = np.array([_solve(W, list(AW[:, j])) for j in range(3)], dtype=object).T
        if self.flat:
            A = A.copy()
            for ij in _FLAT:
                A[ij] = 0.0
        return A

    def _way(self, turn):
        """The turn about OUT as the node's `angle` counts it: the other way round where what holds it mirrors."""
        above = self._above()
        if above is None or _is(turn, 0.0):
            return turn
        W = above[0]
        across = fold(less(mul(W[0][0], W[1][1]), mul(W[1][0], W[0][1])))
        if not is_expr(across):
            return turn if across >= 0 else mul(-1.0, turn)
        return X.where(across < 0.0, -1.0, 1.0) * turn

    def _place(self, A, b, cur) -> tuple:
        above, A = self._above(), np.asarray(A)
        if above is None:
            return tuple(add(x, y) for x, y in zip(affine_vector(A, list(cur), (0.0, 0.0, 0.0)), b, strict=True))
        from .lowering import _solve

        W, t = above[0], above[1]()
        moved = [add(less(x, y), z) for x, y, z in zip(affine_vector(A, t, (0.0, 0.0, 0.0)), t, b, strict=True)]
        out = zip(affine_vector(self._inside(A), list(cur), (0.0, 0.0, 0.0)), _solve(W, moved), strict=True)
        return tuple(add(x, y) for x, y in out)


# -- maps on their way ----------------------------------------------------------------------------
def _toward(A, r) -> np.ndarray:
    """`I + r (A - I)`: every point on its straight line."""
    A = np.asarray(A)
    return np.array([[add(float(i == j), mul(r, add(A[i, j], -float(i == j)))) for j in range(3)] for i in range(3)],
                    dtype=object)


def straight(A, b, r_of):
    """Every point goes straight to its image."""
    def at(p):
        r = r_of(p)
        return _toward(A, r), [mul(r, v) for v in b], 0.0

    return at


def about_out(a, k=1.0, kz=None) -> np.ndarray:
    """A turn by `a` about OUT and an even size `k` in the plane."""
    c, s = X.cos(a), X.sin(a)
    return np.array([[mul(k, c), mul(-1.0, mul(k, s)), 0.0], [mul(k, s), mul(k, c), 0.0], [0.0, 0.0, k if kz is None else kz]],
                    dtype=object)


def around(A, centre, slide=None) -> list:
    """The `b` of `x -> A (x - centre) + centre + slide`."""
    out = [less(c, v) for c, v in zip(centre, affine_vector(A, list(centre), (0.0, 0.0, 0.0)), strict=True)]
    return out if slide is None else [add(x, y) for x, y in zip(out, slide, strict=True)]


__all__ = ["DEEP", "LEANED", "STRETCHED", "TILTED", "TURNED", "UNEVEN", "Form", "about_out", "around", "by_hand", "stands", "straight"]

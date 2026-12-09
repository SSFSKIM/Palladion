"""The frame a table's, matrix's or brace label's members share, and adding a piece where
it was drawn (C3 Z4; V6 M3).

**The rule.** A table, matrix or brace label lives in one frame: the frame of the
innermost owner all its members share (`owner_of` up each member's chain), the scene's
when there is none. Its accessors do Manim's arithmetic in that frame (`MembersFrame`:
reads mapped into it by the inverse of the owner's member-to-scene affine,
`scene_affine`), and what they build is drawn in that frame: mapped to the scene
(`to_scene`) and, when the collection takes it, added with `add_as_drawn`. Under no
owner the frame is the scene's and every read is the kernel's own, unchanged.

**`add_as_drawn`** is the interim of the kernel's
`palladion.mobject.membership.add_as_drawn` (same name, signature and contract; when the
kernel's lands this one goes and its callers import that one).
"""

from __future__ import annotations

import numpy as np

from palladion.mobject.membership import owner_of, scene_affine
from palladion.mobject.values import is_expr

_I = np.identity(3)
_O = np.zeros(3)


def node_handles(m) -> list:
    """The outermost handles with a node in `m`'s family (a collection has none)."""
    if m.node is not None:
        return [m]
    return [h for s in m._submobjects for h in node_handles(s)]


def _chain(h) -> list:
    """`(owner, child)` up the owners above `h`, innermost first."""
    out = []
    while (o := owner_of(h)) is not None:
        out.append((o, h))
        h = o
    return out


def _affine_of(handle, rewrite: str, got=False) -> tuple[np.ndarray, np.ndarray]:
    """The affine from `handle`'s own coordinates to the scene's (identity when unowned),
    as numbers; a transform that is singular or reached by time or a runtime input is
    refused, naming `rewrite`. `got`: `scene_affine(handle)` as read earlier."""
    if got is False:
        got = scene_affine(handle)
    if got is None:
        return _I, _O
    A, b = got
    if any(is_expr(v) for v in [*np.asarray(A, dtype=object).reshape(-1), *b]):
        raise ValueError(f"{handle!r} is drawn under an owner whose transform varies (time or a runtime input), so "
                         f"what is built from it has no one place: {rewrite}")
    A, b = np.asarray(A, dtype=float), np.asarray([float(v) for v in b])
    sv = np.linalg.svd(A, compute_uv=False)  # relative to its own scale: a tiny uniform scale is invertible
    if sv[-1] <= 1e-12 * sv[0]:
        raise ValueError(f"{handle!r} is drawn under an owner that flattens it (a singular transform): {rewrite}")
    return A, b


_REWRITE = "build it before placing the collection under that owner, or after making the owner's transform constant"


class MembersFrame:
    """The frame of the innermost owner all of `members` are under (the scene's when none)."""

    def __init__(self, members) -> None:
        chains = [_chain(h) for m in members for h in node_handles(m)]
        self.A, self.b = _I, _O
        if chains and all(chains):
            for owner, child in chains[0]:
                if all(any(o is owner for o, _ in c) for c in chains[1:]):
                    self.A, self.b = _affine_of(child, _REWRITE)
                    break
        self.scene = self.A is _I or (np.array_equal(self.A, _I) and not self.b.any())
        self._Ai = _I if self.scene else np.linalg.inv(self.A)

    def _in(self, pts) -> np.ndarray:
        return (np.asarray(pts, dtype=float).reshape(-1, 3) - self.b) @ self._Ai.T

    # -- reading in the frame ------------------------------------------------------------
    def critical(self, m, direction):
        """Manim's `get_critical_point(direction)` of `m`, in this frame: on the scene's,
        the kernel's own read, as it is (a coordinate that is an expression stays one)."""
        if self.scene:
            return m.get_critical_point(direction)
        pts = self._in(m.get_points_defining_boundary())
        result = np.zeros(3)
        if len(pts) == 0:
            return result
        for d in range(3):
            lo, hi = pts[:, d].min(), pts[:, d].max()
            result[d] = (hi + lo) / 2 if direction[d] == 0 else (lo if direction[d] < 0 else hi)
        return result

    def _reduce(self, m, dim: int, take_min: bool, skip: frozenset = frozenset()):
        """Manim's `reduce_across_dimension` in this frame, walked as the kernel walks it on
        the scene's (`Placement._reduce_across_dimension`): a leaf with no points counts as
        the frame's 0; a branch left with nothing only because the walk skipped what it held
        is absent (None)."""
        own = self._in(m._own_points())
        kids, skip = m._geo_kids(skip)
        if not len(own) and not m._geometry_children():
            return 0.0
        rv = (own[:, dim].min() if take_min else own[:, dim].max()) if len(own) else None
        for k in kids:
            v = self._reduce(k, dim, take_min, skip)
            if v is not None:
                rv = v if rv is None else (min(rv, v) if take_min else max(rv, v))
        return rv

    def length(self, m, dim: int):
        """Manim's `length_over_dim` of `m` (every point), in this frame."""
        if self.scene:
            return m.length_over_dim(dim)
        hi, lo = self._reduce(m, dim, False), self._reduce(m, dim, True)
        return 0.0 if hi is None else hi - lo

    def next_to(self, m, point, direction, buff) -> None:
        """Manim's `m.next_to(point, direction, buff)` with `point` in this frame, for `m`
        placed anywhere: the shift is computed in this frame and applied in the scene."""
        direction = np.asarray(direction, dtype=float)
        delta = np.asarray(point, dtype=float) - self.critical(m, -direction) + buff * direction
        m.shift(self.shift_in_scene(delta))

    def copy_in(self, m):
        """A detached copy of `m` whose own coordinates are this frame's."""
        c = m.copy()
        if not self.scene:
            c.apply_matrix(self._Ai, about_point=_O)
            c.shift(-(self._Ai @ self.b))
        return c

    # -- drawing what was built in the frame ---------------------------------------------
    def to_scene(self, m):
        """`m`, detached and built in this frame's coordinates, moved to where the frame
        draws it."""
        if not self.scene:
            m.apply_matrix(self.A, about_point=_O)
            m.shift(self.b)
        return m

    def shift_in_scene(self, delta):
        """A displacement in this frame, as a displacement in the scene."""
        return delta if self.scene else self.A @ np.asarray(delta, dtype=float)


def add_as_drawn(collection, *mobjects):
    """Interim of the kernel's `membership.add_as_drawn`: `collection.add(*mobjects)`, after
    which every node-bearing handle in the added families whose owner changed reads in
    the scene where it read before (mapped by new⁻¹ ∘ old), unless the old or the new
    owner keeps its members placed (an equation converts them itself). A new owner chain
    that is singular or reached by time or a runtime input refuses, with the add undone.
    The kernel's refusals of a result leaving its plane and of a layout container as the
    new owner are left to the kernel's."""
    handles = [h for m in mobjects for h in node_handles(m)]
    before = [(h, owner_of(h), scene_affine(h)) for h in handles]
    members = list(collection._submobjects)
    collection.add(*mobjects)
    try:
        moves = []
        for h, old_owner, old_affine in before:
            new_owner = owner_of(h)
            if new_owner is old_owner or any(getattr(o, "KEEPS_MEMBERS_PLACED", False)
                                             for o in (old_owner, new_owner) if o is not None):
                continue
            A0, b0 = _affine_of(h, "take it out of that owner first", old_affine)
            A1, b1 = _affine_of(h, "add it before placing the collection under that owner")
            moves.append((h, A0, b0, A1, b1))
    except ValueError:
        collection.submobjects = members
        raise
    for h, A0, b0, A1, b1 in moves:
        # Reads now give A1 x + b1 for own coordinates x; they gave A0 x + b0. Map the scene
        # reading p back: p -> A0 A1^-1 (p - b1) + b0.
        h.apply_matrix(A0 @ np.linalg.inv(A1), about_point=b1)
        h.shift(b0 - b1)
    return collection


__all__ = ["MembersFrame", "add_as_drawn", "node_handles"]

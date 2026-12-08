"""The frame a collection's members share, for geometry built from them after they are
placed (C3 Z4; V6 M3).

A table's cell, a highlighted cell, a brace label's new label or brace are built from
the members with Manim's arithmetic, and Manim does it in the one frame its mobjects
have. Here the members may be drawn under an owner (an `InWorld`, scaled, lifted off the
picture plane): reads are in scene coordinates, but the arithmetic around them (a buff,
a font size, `z = 0`) belongs to the members' own frame. So the geometry is built in the
frame of the innermost owner every member is under, with Manim's arithmetic, and is then
placed by the kernel: a detached result is mapped to the scene by that owner's affine
(`scene_affine`); one the collection takes is added with the kernel's add, and if the
owner it lands under (`owner_of`) draws in another frame, it is moved there by one scene
edit. Under no owner the frame is the scene's and nothing is mapped, so the arithmetic is
the scene's exactly.
"""

from __future__ import annotations

import numpy as np

from palladion.mobject.membership import owner_of, scene_affine

_I = np.identity(3)
_O = np.zeros(3)


def _node_handles(m) -> list:
    """The outermost handles with a node in `m`'s family (a collection has none)."""
    if m.node is not None:
        return [m]
    return [h for s in m._submobjects for h in _node_handles(s)]


def _chain(h) -> list:
    """`(owner, child)` up the owners above `h`, innermost first."""
    out = []
    while (o := owner_of(h)) is not None:
        out.append((o, h))
        h = o
    return out


def _affine_of(handle) -> tuple[np.ndarray, np.ndarray]:
    """The affine from `handle`'s own coordinates to the scene's (identity when unowned)."""
    got = scene_affine(handle)
    if got is None:
        return _I, _O
    A, b = got
    return np.asarray(A, dtype=float), np.asarray([float(v) for v in b])


class MembersFrame:
    """The frame of the innermost owner all of `members` are under (the scene's when none)."""

    def __init__(self, members) -> None:
        chains = [_chain(h) for m in members for h in _node_handles(m)]
        self.A, self.b = _I, _O
        if chains and all(chains):
            for owner, child in chains[0]:
                if all(any(o is owner for o, _ in c) for c in chains[1:]):
                    self.A, self.b = _affine_of(child)
                    break
        self.scene = self.A is _I
        self._Ai = _I if self.scene else np.linalg.inv(self.A)

    # -- reading in the frame ------------------------------------------------------------
    def critical(self, m, direction) -> np.ndarray:
        """Manim's `get_critical_point(direction)` of `m`, in this frame."""
        if self.scene:
            return np.asarray(m.get_critical_point(direction), dtype=float)
        pts = (np.asarray(m.get_points_defining_boundary(), dtype=float) - self.b) @ self._Ai.T
        result = np.zeros(3)
        if len(pts) == 0:
            return result
        for d in range(3):
            lo, hi = pts[:, d].min(), pts[:, d].max()
            result[d] = (hi + lo) / 2 if direction[d] == 0 else (lo if direction[d] < 0 else hi)
        return result

    def length(self, m, dim: int) -> float:
        """Manim's `length_over_dim` of `m` (every point), in this frame."""
        if self.scene:
            return float(m.length_over_dim(dim))
        pts = (np.asarray(m.get_all_points(), dtype=float) - self.b) @ self._Ai.T
        return float(pts[:, dim].max() - pts[:, dim].min()) if len(pts) else 0.0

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

    # -- placing what was built in the frame ---------------------------------------------
    def to_scene(self, m):
        """`m`, detached and built in this frame, moved to where the frame draws it."""
        if not self.scene:
            m.apply_matrix(self.A, about_point=_O)
            m.shift(self.b)
        return m

    def shift_in_scene(self, delta) -> np.ndarray:
        """A displacement in this frame, as a displacement in the scene."""
        return np.asarray(delta, dtype=float) if self.scene else self.A @ np.asarray(delta, dtype=float)

    def settle(self, m):
        """`m`, built in this frame and just added by the kernel: if the owner it landed
        under draws its members in another frame, one scene edit moves it to where this
        frame draws it."""
        A_d, b_d = _affine_of(m)
        if np.array_equal(A_d, self.A) and np.array_equal(b_d, self.b):
            return m
        M = self.A @ np.linalg.inv(A_d)
        m.apply_matrix(M, about_point=b_d)
        m.shift(self.b - b_d)
        return m


__all__ = ["MembersFrame"]

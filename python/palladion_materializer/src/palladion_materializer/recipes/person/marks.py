"""Where the features of a generated face lie in space: a detector's marks in pictures of the mesh, from in front and from both
sides a little, each taken from where its skin is seen best, and brought back onto the mesh."""

from __future__ import annotations

from dataclasses import dataclass, replace
from typing import Callable

import numpy as np

from ..rays import Rays
from . import detect
from .plain import MEET, OVAL
from .surface import Surface, View, normals


@dataclass
class Marks:
    at: np.ndarray  # (478, 3)
    sure: np.ndarray  # 0 to 1
    wide: float  # of the face, from side to side
    pixels: np.ndarray  # (478, 2) in the picture from in front
    view: View
    back: Callable[[np.ndarray], np.ndarray] = lambda x: x  # noqa: E731 - from where the mesh lies now to where that picture was taken
    shut: bool | None = None  # whether its lips touch, where that is known of the picture the mesh was made from

    def lipped(self, shut: bool) -> "Marks":
        """The same of a face whose lips are known to touch, or not to."""
        at, pixels = self.at.copy(), self.pixels.copy()
        for a, b in MEET if shut else ():
            for v in (at, pixels):
                v[[a, b]] = (v[a] + v[b]) / 2
        return replace(self, at=at, pixels=pixels, shut=shut)

    def moved(self, go, back) -> "Marks":
        at = go(self.at)
        return replace(self, at=at, wide=float(np.ptp(at[OVAL, 0])), back=back)


def apart(at: np.ndarray) -> float:
    """How far the lips are from one another, of the face's width."""
    return float(np.median([np.linalg.norm(at[a] - at[b]) for a, b in MEET]) / np.ptp(at[OVAL, 0]))


def found(s: Surface, where: tuple | None = None) -> Marks | None:
    """The marks of the face of a mesh that looks to us; ``where``: about where it is and how wide a picture of it is to be."""
    low, high = s.points.min(0), s.points.max(0)
    tall, rays = float(high[2] - low[2]), Rays(s.points, s.faces)
    tries = [where] if where else [((0, 0, low[2] + tall * z), tall * w) for z, w in ((.5, 1.1), (.6, .8), (.72, .6))]
    at = None
    for middle, wide in tries:
        for turn in (0, -12, 12):
            v = View([s], middle, wide, 900, turn, rays=rays)
            if (xy := detect.face(v.picture())) is not None:
                at = v.lift(xy[:, :2])[0]
                break
        if at is not None:
            break
    if at is None:
        return None
    n = normals(s.points, s.faces)
    for _ in range(2):  # again, near
        middle, wide = np.median(at[OVAL], 0), 1.75 * float(np.ptp(at[OVAL], axis=0)[[0, 2]].max())
        got = []
        for turn in (0, -16, 16):
            v = View([s], middle, wide, 1024, turn, rays=rays)
            if (xy := detect.face(v.picture())) is None:
                continue
            here, face, off = v.lift(xy[:, :2])
            facing = np.clip(-(n[s.faces[face]].mean(1) @ v.axes[1]), .02, 1) ** 2 / (1 + off)
            got.append((here, facing, xy[:, :2], v))
        if not got:
            return None
        g, w = np.stack([a for a, *_ in got]), np.stack([b for _, b, *_ in got])
        at = (g * w[..., None]).sum(0) / w.sum(0)[:, None]
    spread = np.linalg.norm(g - at, axis=2).max(0) / wide
    sure = np.clip(w.max(0), .05, 1) / (1 + (spread / .015) ** 2)
    pixels, view = got[0][2:]
    if view.turn:  # from straight ahead none was found; what is laid over this picture was drawn from there
        view = View([s], middle, wide, 1024, rays=rays)
        pixels = view.pixels(at)[:, :2]
    return Marks(at, sure, float(np.ptp(at[OVAL, 0])), pixels, view)

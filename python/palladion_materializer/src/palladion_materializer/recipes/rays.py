"""Rays against a mesh (Embree 4, Apache-2.0, through ``embreex``, BSD), on the processor's cores."""

from __future__ import annotations

import os
from concurrent.futures import ThreadPoolExecutor
from typing import Callable, NamedTuple

import numpy as np

CORES = min(os.cpu_count() or 1, 8)


def unit(v: np.ndarray) -> np.ndarray:
    size = np.sqrt(dot(v, v))[..., None]
    return v / np.where(size > 0, size, 1)


def dot(a: np.ndarray, b: np.ndarray) -> np.ndarray:
    return np.einsum("...i,...i->...", a, b)


def across(points: np.ndarray, faces: np.ndarray) -> np.ndarray:
    """Twice each triangle's area along its normal."""
    a, b, c = (points[faces[:, k]] for k in range(3))
    return np.cross(b - a, c - a)


def in_parts(work: Callable[[slice], object], count: int, part: int) -> list:
    """``work`` over the rows in parts, side by side, its results in their order."""
    parts = [slice(i, min(i + part, count)) for i in range(0, count, part)]
    if len(parts) < 2:
        return [work(p) for p in parts]
    with ThreadPoolExecutor(CORES) as pool:
        return list(pool.map(work, parts))


class Hits(NamedTuple):
    face: np.ndarray  # -1 where nothing was met
    far: np.ndarray
    second: np.ndarray  # how much of the triangle's second and third corner the place has
    third: np.ndarray


class Rays:
    """The mesh is moved to the middle and brought to a size of 1, since Embree counts in 32 bits. All lengths told and
    given are the mesh's."""

    def __init__(self, points: np.ndarray, faces: np.ndarray):
        from embreex.mesh_construction import TriangleMesh
        from embreex.rtcore_scene import EmbreeScene

        used = points[faces.ravel()]
        low, high = used.min(0), used.max(0)
        self.middle, self.size = (low + high) / 2, float((high - low).max()) or 1.0
        self.scene = EmbreeScene()
        self._mesh = TriangleMesh(self.scene, self._here(points), faces.astype(np.int32))
        self.scene.run(np.zeros((1, 3), "f4"), np.ones((1, 3), "f4"))  # it is built at the first ray, by one thread

    def _here(self, points: np.ndarray) -> np.ndarray:
        return ((points - self.middle) / self.size).astype(np.float32)

    def cast(self, start: np.ndarray, way: np.ndarray, most: float | np.ndarray = np.inf) -> Hits:
        """The first triangle that each ray meets, from either side. ``way`` is of length 1."""
        most = np.broadcast_to(np.minimum(np.asarray(most, float) / self.size, 1e30), len(start)).astype(np.float32)

        def some(s: slice):
            r = self.scene.run(self._here(start[s]), way[s].astype(np.float32), dists=most[s].copy(), output=1)
            return r["primID"], r["tfar"], r["u"], r["v"]

        parts = in_parts(some, len(start), 1 << 16)
        if not parts:
            return Hits(np.zeros(0, int), *(np.zeros(0),) * 3)
        face, far, u, v = (np.concatenate(c) for c in zip(*parts))
        return Hits(face.astype(np.int64), far.astype(float) * self.size, u.astype(float), v.astype(float))

    def free(self, start: np.ndarray, way: np.ndarray) -> np.ndarray:
        """Whether a ray goes on for ever."""
        parts = in_parts(lambda s: self.scene.run(self._here(start[s]), way[s].astype(np.float32), query="OCCLUDED") < 0, len(start), 1 << 16)
        return np.concatenate(parts) if parts else np.zeros(0, bool)

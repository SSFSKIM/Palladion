"""The pole of inaccessibility of a polygon with holes: the inner point farthest from its
edges, found by refining square cells (C3 V4; `LabeledPolygram` places its label there).

Ported from `manim/utils/polylabel.py` of Manim CE 0.20.1 (MIT; licences in this
directory, NOTICE.md), operation for operation. Manim's queue is a `queue.PriorityQueue`
of cells ordered by their distance `d` alone, so it hands out the cell *nearest* the
edges first (not the most promising one, as Mapbox's polylabel does) and which cell is
pruned depends on that order. The queue here is the same binary heap (`heapq`, which
`PriorityQueue` wraps) with the same comparisons, so cells of equal distance come out in
Manim's order and the result is Manim's to the bit.
"""

from __future__ import annotations

import heapq

import numpy as np


class Polygon:
    """Rings (each closed: its last point repeats its first) as one array of edges."""

    def __init__(self, rings) -> None:
        np_rings = [np.asarray(ring) for ring in rings]
        csum = np.cumsum([ring.shape[0] for ring in np_rings])
        self.array = np.concatenate(np_rings, axis=0)
        # The edges: each point to the next within its ring.
        self.start = np.delete(self.array, csum - 1, axis=0)
        self.stop = np.delete(self.array, csum % csum[-1], axis=0)
        self.diff = np.delete(np.diff(self.array, axis=0), csum[:-1] - 1, axis=0)
        self.norm = self.diff / np.einsum("ij,ij->i", self.diff, self.diff).reshape(-1, 1)
        x, y = self.start[:, 0], self.start[:, 1]
        xr, yr = self.stop[:, 0], self.stop[:, 1]
        self.area = 0.5 * (np.dot(x, yr) - np.dot(xr, y))
        if self.area:  # a polygon of no area has no centroid, and `polylabel` fails reading it, as Manim's does
            factor = x * yr - xr * y
            cx = np.sum((x + xr) * factor) / (6.0 * self.area)
            cy = np.sum((y + yr) * factor) / (6.0 * self.area)
            self.centroid = np.array([cx, cy])

    def compute_distance(self, point) -> float:
        """The distance from `point` to the nearest edge, negative outside."""
        scalars = np.einsum("ij,ij->i", self.norm, point - self.start)
        clips = np.clip(scalars, 0, 1).reshape(-1, 1)
        d = np.min(np.linalg.norm(self.start + self.diff * clips - point, axis=1))
        return d if self.inside(point) else -d

    def _is_point_on_segment(self, x_point, y_point, x0, y0, x1, y1) -> bool:
        if min(x0, x1) <= x_point <= max(x0, x1) and min(y0, y1) <= y_point <= max(y0, y1):
            dx = x1 - x0
            dy = y1 - y0
            cross = dx * (y_point - y0) - dy * (x_point - x0)
            return bool(np.isclose(cross, 0.0))
        return False

    def _ray_crosses_segment(self, x_point, y_point, x0, y0, x1, y1) -> bool:
        if (y0 > y_point) != (y1 > y_point):
            slope = (x1 - x0) / (y1 - y0)
            x_intersect = slope * (y_point - y0) + x0
            return bool(x_point < x_intersect)
        return False

    def inside(self, point) -> bool:
        """On an edge, or inside by the even-odd rule over every ring."""
        point_x, point_y = point
        start_x, start_y = self.start[:, 0], self.start[:, 1]
        stop_x, stop_y = self.stop[:, 0], self.stop[:, 1]
        segment_count = len(start_x)
        for i in range(segment_count):
            if self._is_point_on_segment(point_x, point_y, start_x[i], start_y[i], stop_x[i], stop_y[i]):
                return True
        crossings = 0
        for i in range(segment_count):
            if self._ray_crosses_segment(point_x, point_y, start_x[i], start_y[i], stop_x[i], stop_y[i]):
                crossings += 1
        return crossings % 2 == 1


class Cell:
    """A square of half-side `h` at `c`: `d` its centre's distance to the edges, `p` the
    most any point in it could have."""

    def __init__(self, c, h: float, polygon: Polygon) -> None:
        self.c = np.asarray(c)
        self.h = h
        self.d = polygon.compute_distance(self.c)
        self.p = self.d + self.h * np.sqrt(2)

    def __lt__(self, other: Cell) -> bool:
        return self.d < other.d

    def __gt__(self, other: Cell) -> bool:
        return self.d > other.d

    def __le__(self, other: Cell) -> bool:
        return self.d <= other.d

    def __ge__(self, other: Cell) -> bool:
        return self.d >= other.d


def polylabel(rings, precision: float = 0.01) -> Cell:
    """The cell whose centre `c` is the pole of the closed `rings` (3D points; z is
    dropped) and whose `d` is its distance to the nearest edge, within `precision`."""
    np_rings = [np.asarray(ring)[:, :2] for ring in rings]
    polygon = Polygon(np_rings)
    mins = np.min(polygon.array, axis=0)
    maxs = np.max(polygon.array, axis=0)
    dims = maxs - mins
    s = np.min(dims)
    h = s / 2.0
    queue: list[Cell] = []
    # The bounding box covered by squares of the shorter side.
    xv, yv = np.meshgrid(np.arange(mins[0], maxs[0], s), np.arange(mins[1], maxs[1], s))
    for corner in np.vstack([xv.ravel(), yv.ravel()]).T:
        heapq.heappush(queue, Cell(corner + h, h, polygon))
    best = Cell(polygon.centroid, 0, polygon)
    bbox = Cell(mins + dims / 2, 0, polygon)
    if bbox.d > best.d:
        best = bbox
    directions = np.array([[-1, -1], [1, -1], [-1, 1], [1, 1]])
    while queue:
        cell = heapq.heappop(queue)
        if cell > best:
            best = cell
        # A cell that could hold a better point is split in four.
        if cell.p - best.d > precision:
            h = cell.h / 2.0
            offsets = cell.c + directions * h
            heapq.heappush(queue, Cell(offsets[0], h, polygon))
            heapq.heappush(queue, Cell(offsets[1], h, polygon))
            heapq.heappush(queue, Cell(offsets[2], h, polygon))
            heapq.heappush(queue, Cell(offsets[3], h, polygon))
    return best

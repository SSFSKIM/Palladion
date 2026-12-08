"""QuickHull: the convex hull of points in any dimension, as facets with outward normals
(C3 V4; `ConvexHull` walks a 2D hull's facets into its vertex cycle). Imports only numpy:
the golden's generator loads this file to seed Manim's QuickHull with the same simplex.

Ported from `manim/utils/qhull.py` of Manim CE 0.20.1 (MIT; licences in this directory,
NOTICE.md), arithmetic for arithmetic. Manim's hull is not reproducible from one run to
the next, and three things here differ to make it so:

- Manim starts from `dim + 1` points drawn by an unseeded `numpy.random.default_rng()`.
  The hull's extreme points do not depend on that draw, but a point drawn into the
  simplex stays a vertex where it lies on an edge (a collinear or repeated point), and
  some draws (a flat simplex, a repeated point) end in a wrong hull or an exception.
  Here the simplex is drawn deterministically from extreme points
  (`initial_simplex`), so no point on an edge is made a vertex by the draw: Manim's
  most frequent outcome on the sets measured.
- Manim keeps facets, subfacets and a horizon's facets in `set`s and `frozenset`s and
  iterates them; their order follows `hash(bytes)`, which Python randomises per
  process. Here they are kept in insertion order (tuples and dicts), with Manim's
  equality and hashing for membership.
- `canonical_cycle` orders a 2D hull's vertices: counter-clockwise from the
  lexicographically smallest vertex. Manim's walk starts at a facet popped from a set
  and goes round in a direction its frozenset's order picks; counter-clockwise is the
  more frequent of its two directions, and its lexicographically smallest vertex the
  most frequent start (measured on the pinned release across 40 interpreter runs, on
  a scattered set and a triangle; `tests/parity/generators/v4_convex_hull.py`).
"""

from __future__ import annotations

import numpy as np


class QuickHullPoint:
    def __init__(self, coordinates) -> None:
        self.coordinates = coordinates

    def __hash__(self) -> int:
        return hash(self.coordinates.tobytes())

    def __eq__(self, other: object) -> bool:
        if not isinstance(other, QuickHullPoint):
            raise ValueError
        return bool(np.array_equal(self.coordinates, other.coordinates))


class SubFacet:
    """A facet's boundary piece: the facet's points less one."""

    def __init__(self, coordinates) -> None:
        self.coordinates = coordinates
        self.points = frozenset(QuickHullPoint(c) for c in coordinates)

    def __hash__(self) -> int:
        return hash(self.points)

    def __eq__(self, other: object) -> bool:
        if not isinstance(other, SubFacet):
            raise ValueError
        return self.points == other.points


class Facet:
    """`dim` points with their centre and the normal pointing away from `internal`.
    `subfacets` is in the order of the point each leaves out; equality is Manim's (the
    set of subfacets)."""

    def __init__(self, coordinates, internal) -> None:
        self.coordinates = coordinates
        self.center = np.mean(coordinates, axis=0)
        self.normal = self.compute_normal(internal)
        subfacets: dict[SubFacet, None] = {}
        for i in range(self.coordinates.shape[0]):
            subfacets.setdefault(SubFacet(np.delete(self.coordinates, i, axis=0)))
        self.subfacets = tuple(subfacets)
        self._subfacet_set = frozenset(subfacets)

    def compute_normal(self, internal):
        centered = self.coordinates - self.center
        _, _, vh = np.linalg.svd(centered)
        normal = vh[-1, :]
        normal /= np.linalg.norm(normal)
        if np.dot(normal, self.center - internal) < 0:
            normal *= -1
        return normal

    def __hash__(self) -> int:
        return hash(self._subfacet_set)

    def __eq__(self, other: object) -> bool:
        if not isinstance(other, Facet):
            raise ValueError
        return self._subfacet_set == other._subfacet_set


class Horizon:
    """The facets an eye point sees (in the order found) and the subfacets bounding them."""

    def __init__(self) -> None:
        self.facets: dict[Facet, None] = {}
        self.boundary: list[SubFacet] = []


def initial_simplex(points: np.ndarray) -> np.ndarray:
    """The indices of `dim + 1` extreme points: the lexicographically smallest point, then
    each time the point farthest from the affine span of those chosen. Of points equally
    far (within rounding), the lexicographically smallest is taken: they lie on a
    supporting hyperplane, where that one is extreme, so the pick is a hull vertex whatever
    the input order. Points that span less than the space give a flat simplex, as a draw
    of Manim's can."""
    points = np.asarray(points, dtype=float)
    _, dim = points.shape
    order = np.lexsort(points.T[::-1])
    rank = np.empty(len(points), dtype=int)
    rank[order] = np.arange(len(points))
    chosen = [int(order[0])]
    rel = points - points[chosen[0]]
    # Distances below `eps` of the diameter are rounding: what is left of a point in the
    # span after projecting is taken as zero, and distances that close count as equal.
    eps = 1e-12 * float(np.sqrt(np.max(np.einsum("ij,ij->i", rel, rel))))
    for _ in range(dim):
        span = rel[chosen[1:]]
        off = rel
        if span.size:
            q, _ = np.linalg.qr(span.T)
            off = rel - (rel @ q) @ q.T
        dist = np.sqrt(np.einsum("ij,ij->i", off, off))
        dist[dist <= eps] = 0.0
        dist[chosen] = -np.inf
        tied = np.flatnonzero(dist >= np.max(dist) - eps)
        chosen.append(int(tied[np.argmin(rank[tied])]))
    return np.array(chosen)


class QuickHull:
    """`build(points)` leaves the hull's facets in `facets` less those in `removed`, and
    each subfacet's facets in `neighbors`."""

    def __init__(self, tolerance: float = 1e-05) -> None:
        self.facets: list[Facet] = []
        self.removed: set[Facet] = set()
        self.outside: dict = {}
        self.neighbors: dict[SubFacet, dict[Facet, None]] = {}
        self.unclaimed = None
        self.internal = None
        self.tolerance = tolerance

    def initialize(self, points: np.ndarray) -> None:
        simplex = points[initial_simplex(points)]
        self.unclaimed = points
        new_internal = np.mean(simplex, axis=0)
        self.internal = new_internal
        for c in range(simplex.shape[0]):
            facet = Facet(np.delete(simplex, c, axis=0), internal=new_internal)
            self.classify(facet)
            self.facets.append(facet)
        for f in self.facets:
            for sf in f.subfacets:
                self.neighbors.setdefault(sf, {})[f] = None

    def classify(self, facet: Facet) -> None:
        """Claims for `facet` the unclaimed points beyond it, and its farthest (its eye)."""
        if not self.unclaimed.size:
            self.outside[facet] = (None, None)
            return
        projections = (self.unclaimed - facet.center) @ facet.normal
        arg = np.argmax(projections)
        mask = projections > self.tolerance
        eye = self.unclaimed[arg] if projections[arg] > self.tolerance else None
        outside = self.unclaimed[mask]
        self.outside[facet] = (outside, eye)
        self.unclaimed = self.unclaimed[~mask]

    def compute_horizon(self, eye, start_facet: Facet) -> Horizon:
        horizon = Horizon()
        self._recursive_horizon(eye, start_facet, horizon)
        return horizon

    def _recursive_horizon(self, eye, facet: Facet, horizon: Horizon) -> bool:
        visible = np.dot(facet.normal, eye - facet.center) > 0
        if not visible:
            return False
        horizon.facets[facet] = None
        for subfacet in facet.subfacets:
            # Manim pops from a set: one neighbour in a well-formed hull, and an error with none.
            others = [f for f in self.neighbors[subfacet] if f != facet]
            if not others:
                raise KeyError("pop from an empty set")
            neighbor = others[0]
            if neighbor not in horizon.facets and not self._recursive_horizon(eye, neighbor, horizon):
                horizon.boundary.append(subfacet)
        return True

    def build(self, points: np.ndarray) -> None:
        num, dim = points.shape
        if dim == 0 or num < dim + 1:
            raise ValueError("Not enough points supplied to build Convex Hull!")
        if dim == 1:
            raise ValueError("The Convex Hull of 1D data is its min-max!")
        self.initialize(points)
        while True:
            updated = False
            for facet in self.facets:
                if facet in self.removed:
                    continue
                outside, eye = self.outside[facet]
                if eye is not None:
                    updated = True
                    horizon = self.compute_horizon(eye, facet)
                    for f in horizon.facets:
                        points_to_append = self.outside[f][0]
                        self.unclaimed = np.vstack((self.unclaimed, points_to_append))
                        self.removed.add(f)
                        for sf in f.subfacets:
                            self.neighbors[sf].pop(f, None)
                            if not self.neighbors[sf]:
                                del self.neighbors[sf]
                    for sf in horizon.boundary:
                        nf = Facet(np.vstack((sf.coordinates, eye)), internal=self.internal)
                        self.classify(nf)
                        self.facets.append(nf)
                        for nsf in nf.subfacets:
                            self.neighbors.setdefault(nsf, {})[nf] = None
            if not updated:
                break


def canonical_cycle(coordinates: np.ndarray) -> np.ndarray:
    """A closed polygon's vertex cycle (n × 2) from its lexicographically smallest vertex
    (the first of equals), counter-clockwise: the turn at that vertex from its next to its
    previous neighbour is positive, or, where they are collinear with it, the next is the
    lexicographically smaller. Exact for either direction of the same cycle."""
    coordinates = np.asarray(coordinates)
    n = len(coordinates)
    if n < 3:
        return coordinates
    first = int(np.lexsort(coordinates.T[::-1])[0])
    order = np.roll(np.arange(n), -first)
    v0, a, b = coordinates[order[0]], coordinates[order[1]], coordinates[order[-1]]
    turn = (a[0] - v0[0]) * (b[1] - v0[1]) - (a[1] - v0[1]) * (b[0] - v0[0])
    if turn < 0 or (turn == 0 and tuple(b) < tuple(a)):
        order = np.concatenate([order[:1], order[1:][::-1]])
    return coordinates[order]

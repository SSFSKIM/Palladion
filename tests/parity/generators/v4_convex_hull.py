"""Golden: Manim CE 0.20.1's `ConvexHull` (`manim/mobject/geometry/polygram.py`, on
`manim/utils/qhull.py`; C3 V4, done-means 1), with its vertex cycle put in one order.

Manim's hull is not reproducible from run to run, so what is compared is narrowed to
what is (measured on the pinned release over many interpreter runs):

- **Order.** The walk starts at a facet popped from a `set` and goes round in the order
  of a two-element `frozenset`; both follow `hash(bytes)`, which Python randomises per
  process. Every start and both directions occur (counter-clockwise about 58% of the
  time; the lexicographically smallest vertex the most frequent start). The golden's
  hull is Manim's, its vertex cycle rotated and, where Manim went clockwise, reversed
  into `canonical_cycle`'s order (`python/palladion/geometry/_qhull.py`), and its
  points rebuilt from that cycle as `Polygram` builds them. So the vertex *cycle* is
  compared (which vertices, which neighbours which) and the control points, style and
  reads of the shape built from it; Manim's start vertex and direction are not.
- **Initial simplex.** Manim draws its first `dim + 1` points from an unseeded
  `numpy.random.default_rng()`. The extreme points of a hull do not depend on the
  draw; but a drawn point lying on an edge (collinear or repeated) stays a vertex, and
  some draws end in a wrong hull or a `KeyError`/`ValueError`. Here Manim's QuickHull
  runs from the simplex Palladion draws (`initial_simplex`, extreme points), its
  arithmetic otherwise unchanged. For each case the generator also builds Manim's own
  ConvexHull `UNSEEDED_RUNS` times and checks that the vertex cycle above is the most
  frequent outcome, warning where in that sample it is not; it prints each case's
  outcomes (not recorded: they vary).

    ~/.local/share/palladion-spikes/s2/venv/bin/python -I tests/parity/generators/v4_convex_hull.py
"""

from __future__ import annotations

import collections
import importlib.util
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

import numpy as np  # noqa: E402

import manim  # noqa: E402
import manim.mobject.geometry.polygram as manim_polygram  # noqa: E402
from manim.utils.qhull import Facet, QuickHull  # noqa: E402
from _v4 import Namespace, built, new, run_cases  # noqa: E402

_spec = importlib.util.spec_from_file_location(
    "palladion_qhull", Path(__file__).resolve().parents[3] / "python" / "palladion" / "geometry" / "_qhull.py")
QH = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(QH)

UNSEEDED_RUNS = 200
ManimConvexHull = manim.ConvexHull


class SeededQuickHull(QuickHull):
    def initialize(self, points):
        """Manim's `QuickHull.initialize`, with the simplex Palladion draws."""
        simplex = points[QH.initial_simplex(points)]
        self.unclaimed = points
        new_internal = np.mean(simplex, axis=0)
        self.internal = new_internal
        for c in range(simplex.shape[0]):
            facet = Facet(np.delete(simplex, c, axis=0), internal=new_internal)
            self.classify(facet)
            self.facets.append(facet)
        for f in self.facets:
            for sf in f.subfacets:
                self.neighbors.setdefault(sf, set()).add(f)


def cycle_of(hull) -> tuple:
    return tuple(map(tuple, QH.canonical_cycle(hull.get_vertices()[:, :2]).tolist()))


class ConvexHull(ManimConvexHull):
    """Manim's ConvexHull from Palladion's simplex, its cycle in canonical order."""

    def __init__(self, *points, **kwargs):
        manim_polygram.QuickHull = SeededQuickHull
        try:
            super().__init__(*points, **kwargs)
        finally:
            manim_polygram.QuickHull = QuickHull
        cycle = QH.canonical_cycle(self.get_vertices()[:, :2])
        vertices = np.hstack((cycle, np.zeros((len(cycle), 1))))
        self.clear_points()
        first_vertex, *rest = vertices
        first_vertex = np.array(first_vertex)
        self.start_new_path(first_vertex)
        self.add_points_as_corners([*(np.array(v) for v in rest), first_vertex])


def pts(a) -> list:
    return [[round(float(x), 4), round(float(y), 4), round(float(z), 4)] for x, y, z in a]


_rng = np.random.default_rng(20261207)
SCATTER = pts(np.column_stack([_rng.uniform(-2, 2, 12), _rng.uniform(-1.5, 1.5, 12), np.zeros(12)]))
_r = np.sqrt(_rng.uniform(0, 1, 40)) * 2.5
_t = _rng.uniform(0, 2 * np.pi, 40)
DISC = pts(np.column_stack([_r * np.cos(_t), _r * np.sin(_t), np.zeros(40)]))
SQUARE_EDGES = [[0.0, 0.0, 0.0], [1.0, 0.0, 0.0], [2.0, 0.0, 0.0], [2.0, 1.0, 0.0], [2.0, 2.0, 0.0],
                [1.0, 2.0, 0.0], [0.0, 2.0, 0.0], [0.0, 1.0, 0.0], [0.7, 1.3, 0.0], [1.0, 1.0, 0.0],
                [0.3, 0.5, 0.0], [1.6, 0.4, 0.0], [1.2, 1.7, 0.0], [0.5, 0.9, 0.0], [1.5, 1.1, 0.0],
                [0.4, 1.6, 0.0]]
DUPLICATES = [[0.0, 0.0, 0.0], [2.0, 0.0, 0.0], [2.0, 0.0, 0.0], [1.0, 2.0, 0.0], [1.0, 0.5, 0.0],
              [1.0, 0.5, 0.0], [0.0, 0.0, 0.0], [0.6, 0.3, 0.0], [1.2, 0.9, 0.0], [0.9, 1.1, 0.0],
              [1.4, 0.2, 0.0], [0.8, 0.6, 0.0]]
TIES = [[0.0, 0.0, 0.0], [0.0, 1.0, 0.0], [0.0, 2.0, 0.0], [0.0, 3.0, 0.0], [1.0, 3.0, 0.0], [2.0, 3.0, 0.0],
        [3.0, 1.5, 0.0], [1.0, -0.5, 0.0], [2.0, -0.5, 0.0], [1.5, 1.2, 0.0], [0.8, 2.1, 0.0],
        [2.1, 0.4, 0.0], [1.1, 0.7, 0.0], [2.2, 2.2, 0.0]]
NEAR_EDGE = [[0.0, 0.0, 0.0], [2.0, 0.0, 0.0], [2.0, 2.0, 0.0], [0.0, 2.0, 0.0], [1.0, -1e-6, 0.0],
             [1.0, 1.0, 0.0], [0.5, 0.4, 0.0], [1.5, 1.6, 0.0], [0.3, 1.7, 0.0], [1.7, 0.6, 0.0]]
OUT_OF_PLANE = [[0.0, 0.0, 1.0], [2.0, 0.2, -3.0], [1.7, 1.9, 0.5], [0.1, 1.5, 2.0], [1.0, 1.0, 9.0],
                [0.9, 0.4, -1.0]]
READS = ("get_vertices", "get_vertex_groups", "get_direction")

CASES = [
    ("scatter", built("ConvexHull", *SCATTER, reads=READS)),
    ("disc of forty", built("ConvexHull", *DISC, reads=READS)),
    ("triangle", built("ConvexHull", [0.0, 0.0, 0.0], [2.0, 0.0, 0.0], [1.0, 1.5, 0.0], reads=READS)),
    ("collinear points on every edge", built("ConvexHull", *SQUARE_EDGES, reads=READS)),
    ("duplicate points", built("ConvexHull", *DUPLICATES, reads=READS)),
    ("ties at the extremes", built("ConvexHull", *TIES, reads=READS)),
    ("points out of the plane", built("ConvexHull", *OUT_OF_PLANE, reads=READS)),
    ("a point within the tolerance of an edge", built("ConvexHull", *NEAR_EDGE, reads=READS)),
    ("tolerance below that point's distance", built("ConvexHull", *NEAR_EDGE, tolerance=1e-8, reads=READS)),
    ("tolerance past a vertex", built("ConvexHull", *SCATTER, tolerance=0.3, reads=READS)),
    ("styled", built("ConvexHull", *SCATTER[:7], color="#83C167", fill_opacity=0.4, stroke_width=2, z_index=2)),
    ("of two points", [new("m", "ConvexHull", [0.0, 0.0, 0.0], [1.0, 1.0, 0.0])]),
    ("all collinear", built("ConvexHull", [0.0, 0.0, 0.0], [1.0, 1.0, 0.0], [2.0, 2.0, 0.0], [3.0, 3.0, 0.0],
                            reads=READS)),
]
# Cases where no outcome of Manim's is most frequent: a flat set, of which Manim keeps
# whichever three points it drew, each three about equally often.
NOT_MANIMS_MOST_FREQUENT = {"all collinear"}


def unseeded_outcomes(name: str, steps: list) -> None:
    """Builds Manim's own ConvexHull of the case's points `UNSEEDED_RUNS` times; prints
    the outcomes and checks that the golden's cycle is the most frequent one."""
    _, _, _, *args = steps[0]
    kwargs = args.pop() if isinstance(args[-1], dict) else {}
    points = [np.array(p, dtype=float) for p in args]
    try:
        mine = cycle_of(ConvexHull(*points, **kwargs))
    except Exception as e:  # noqa: BLE001 -- compared by class
        mine = type(e).__name__
    outcomes: collections.Counter = collections.Counter()
    for _ in range(UNSEEDED_RUNS):
        try:
            outcomes[cycle_of(ManimConvexHull(*points, **kwargs))] += 1
        except Exception as e:  # noqa: BLE001 -- counted by class
            outcomes[type(e).__name__] += 1
    print(f"{name}: Manim unseeded, {UNSEEDED_RUNS} runs:",
          ", ".join(f"{n}x {'the golden' if o == mine else o}" for o, n in outcomes.most_common()))
    if name not in NOT_MANIMS_MOST_FREQUENT and outcomes.most_common(1)[0][0] != mine:
        # A sample: where two outcomes are close, a run may rank them either way.
        print("  WARNING: in this sample the golden's cycle is not Manim's most frequent outcome")


if __name__ == "__main__":
    for case_name, case_steps in CASES:
        unseeded_outcomes(case_name, case_steps)
    print(run_cases("v4_convex_hull", CASES, __file__, Namespace(ConvexHull=ConvexHull)))

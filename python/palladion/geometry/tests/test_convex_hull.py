"""`ConvexHull` is a `better` row (C3 coverage): the pinned Manim draws QuickHull's first
simplex at random, unseeded, and starts and turns its cycle by the process's hash
order, so the same points give a different vertex order from run to run, and on
degenerate input (collinear or repeated points) a different hull or an exception. Here
the cycle runs counter-clockwise from the lexicographically smallest vertex on every
run, the outcome Manim gives most often. So its golden (`v4_convex_hull.json`, checked
in `test_goldens.py`) compares Manim's cycle up to rotation and direction, and this
test checks the order Palladion promises."""

from __future__ import annotations

import numpy as np

from palladion.geometry import ConvexHull

POINTS = [(1.0, 1.0, 0.0), (-1.0, 0.5, 0.0), (0.2, -1.3, 0.0), (0.0, 0.0, 0.0), (1.5, -0.4, 0.0),
          (-1.0, -1.0, 0.0), (0.5, 1.0, 0.0), (1.0, 0.0, 0.0)]


def test_the_cycle_is_counter_clockwise_from_the_smallest_vertex_on_every_build() -> None:
    v = ConvexHull(*POINTS).get_vertices()[:, :2]
    assert np.array_equal(v[0], min(map(tuple, v)))
    signed_area = sum(a[0] * b[1] - b[0] * a[1] for a, b in zip(v, np.roll(v, -1, axis=0), strict=True))
    assert signed_area > 0
    assert all(np.array_equal(v, ConvexHull(*POINTS).get_vertices()[:, :2]) for _ in range(5))
    assert np.array_equal(v, ConvexHull(*reversed(POINTS)).get_vertices()[:, :2])


def test_integer_points_are_taken() -> None:
    v = ConvexHull((0, 0), (2, 0), (0, 1)).get_vertices()
    np.testing.assert_array_equal(v, [[0, 0, 0], [2, 0, 0], [0, 1, 0]])


def test_a_thin_hull_keeps_the_points_just_off_its_long_axis() -> None:
    """A millionth of the diameter off the line is off it: only rounding counts as on."""
    v = ConvexHull((0.0, 0.0), (1e6, 0.0), (3.0, 0.0), (1.0, 0.01), (3.0, -0.01)).get_vertices()[:, :2]
    np.testing.assert_array_equal(v, [[0, 0], [3, -0.01], [1e6, 0], [1, 0.01]])


def test_points_equally_far_from_the_first_edge_give_no_collinear_vertex_in_either_order() -> None:
    points = [(0, 0), (4, 0), (2, 1), (1, 1), (3, 1)]
    expected = [[0, 0], [4, 0], [3, 1], [1, 1]]
    np.testing.assert_array_equal(ConvexHull(*points).get_vertices()[:, :2], expected)
    np.testing.assert_array_equal(ConvexHull(*reversed(points)).get_vertices()[:, :2], expected)

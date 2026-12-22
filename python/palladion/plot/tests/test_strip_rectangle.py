"""A static Riemann rectangle built directly (`graphing._strip_rectangle`) is the shape
Manim's construction makes, `Rectangle().replace(VGroup(*map(VectorizedPoint, box)),
stretch=True)` over the box of its corners clipped whole to the clip box: the same class,
control points to the bit (signed zeros included), path state and node, over a grid of
boxes that includes the degenerate ones (no height, no width, a point, cut by the clip
box, wholly outside it)."""

from __future__ import annotations

import itertools

import numpy as np
import pytest

from palladion.geometry import Rectangle
from palladion.mobject import Mobject, VectorizedPoint, VGroup
from palladion.plot import Axes
from palladion.plot.graphing import _strip_rectangle, clip_to_box
from palladion.theme.default import current_theme


def _manim(corners) -> Rectangle:
    """The construction the direct one replaces, as `get_riemann_rectangles` made it."""
    lo, hi = np.min(corners, axis=0), np.max(corners, axis=0)
    box = clip_to_box([lo, (hi[0], lo[1], lo[2]), hi, (lo[0], hi[1], lo[2])])
    points = VGroup(*map(VectorizedPoint, box or [np.zeros(3)]))
    return Rectangle().replace(points, stretch=True)


def _same(a, b, path: str) -> None:
    """Equal to the bit: arrays by dtype, shape and bytes; mobjects by class and members."""
    if isinstance(a, np.ndarray) or isinstance(b, np.ndarray):
        assert type(a) is type(b), path
        a, b = np.asarray(a), np.asarray(b)
        assert (a.dtype, a.shape) == (b.dtype, b.shape), path
        assert a.tobytes() == b.tobytes(), f"{path}: {a!r} != {b!r}"
    elif isinstance(a, Mobject):
        assert type(a) is type(b) and len(a.submobjects) == len(b.submobjects) == 0, path
    elif isinstance(a, dict):
        assert sorted(a) == sorted(b), path
        for k in a:
            _same(a[k], b[k], f"{path}[{k!r}]")
    elif isinstance(a, (list, tuple)):
        assert type(a) is type(b) and len(a) == len(b), path
        for i, (x, y) in enumerate(zip(a, b, strict=True)):
            _same(x, y, f"{path}[{i}]")
    elif isinstance(a, float) and isinstance(b, float):
        assert np.float64(a).tobytes() == np.float64(b).tobytes(), f"{path}: {a!r} != {b!r}"
    else:
        assert a == b, f"{path}: {a!r} != {b!r}"


def _assert_identical(got: Rectangle, want: Rectangle) -> None:
    assert type(got) is Rectangle
    _same({k: v for k, v in vars(got).items() if k != "node"},
          {k: v for k, v in vars(want).items() if k != "node"}, "handle")
    # The node: everything but where it was made (the test's two lines) and the tree it hangs in.
    skip = {"site", "parent", "children"}
    _same({k: v for k, v in vars(got.node).items() if k not in skip},
          {k: v for k, v in vars(want.node).items() if k not in skip}, "node")
    _same(got.points, want.points, "points")
    _same(got.get_anchors(), want.get_anchors(), "anchors")


def _grid():
    """Three corners (two on the base, the graph's point) per case: Manim's sign of height
    either way, flat, thin, a point, signed zeros, the clip box crossed on each side,
    wholly beyond it, a depth, and values of no size."""
    theme = current_theme()
    hx, hy = 2**7 * theme.frame_width, 2**7 * theme.frame_height
    xs = [-3.0, -0.0, 0.0, 0.1, 1 / 3, 2.5, 1e-12, hx - 0.25, hx + 5.0, -hx - 1.0, 1e6]
    ys = [-1.75, -0.0, 0.0, 0.2, 1 / 7, 4.0, 1e-300, hy + 3.0, -hy - 3.0, 1e9, -1e9]
    widths = [0.5, 0.25 * 1.001, 0.0, 1e-9, 3.0]
    for x, w, y0, y1 in itertools.product(xs[::2], widths, ys[::2], ys[1::2]):
        yield [(x, y0, 0.0), (x + w, y0, 0.0), (x + w / 2, y1, 0.0)]
    for x, y0, y1 in itertools.product(xs, ys, ys):
        yield [(x, y0, 0.0), (x + 0.5, y0, 0.0), (x, y1, 0.0)]
    yield [(0.0, 0.0, 0.0)] * 3
    yield [(-0.0, -0.0, -0.0)] * 3
    yield [(1.0, 2.0, 0.5), (1.5, 2.0, 0.5), (1.2, -1.0, -0.25)]  # a depth
    yield [(hx + 1, hy + 1, 0.0), (hx + 2, hy + 1, 0.0), (hx + 1.5, hy + 9, 0.0)]  # wholly beyond the box
    yield [(0.0, 0.0, 0.0), (1.0, 0.0, 0.0), (0.5, np.inf, 0.0)]
    yield [(0.0, 0.0, 0.0), (1.0, 0.0, 0.0), (0.5, -np.inf, 0.0)]
    yield [(0.0, 0.0, 0.0), (1.0, 0.0, 0.0), (0.5, np.nan, 0.0)]


CORNERS = [np.array(c, dtype=float) for c in _grid()]


@np.errstate(invalid="ignore")
def test_the_grid_reaches_every_kind_of_box() -> None:
    kinds = set()
    for c in CORNERS:
        lo, hi = np.min(c, axis=0), np.max(c, axis=0)
        box = clip_to_box([lo, (hi[0], lo[1], lo[2]), hi, (lo[0], hi[1], lo[2])])
        kinds.add("empty" if not box else "cut" if any(not np.array_equal(p, q) for p, q in zip(
            box, [lo, (hi[0], lo[1], lo[2]), hi, (lo[0], hi[1], lo[2])], strict=False)) or len(box) != 4 else "whole")
        kinds.add("flat" if lo[1] == hi[1] else "thin" if lo[0] == hi[0] else "area")
    assert kinds == {"empty", "cut", "whole", "flat", "thin", "area"}


@pytest.mark.parametrize("chunk", range(8))
def test_a_strip_is_manims_rectangle_to_the_bit(chunk) -> None:
    for corners in CORNERS[chunk::8]:
        with np.errstate(invalid="ignore"):
            made = [build(corners) for build in (_strip_rectangle, _manim)]
        _assert_identical(*made)


def test_a_strip_is_made_at_the_authors_line() -> None:
    ax = Axes()
    rects = ax.get_riemann_rectangles(ax.plot(np.sin), x_range=(0, 2), dx=0.5)
    line = test_a_strip_is_made_at_the_authors_line.__code__.co_firstlineno + 2
    assert [r.node.site for r in rects] == [(__file__, line)] * 4
    assert all(type(r) is Rectangle and len(r.grid_lines) == 0 for r in rects)


def test_a_strip_is_a_rectangle_to_edit() -> None:
    # Built without Rectangle's constructor, it still edits and reads as one.
    corners = np.array([(0.0, 0.0, 0.0), (0.5, 0.0, 0.0), (0.25, 1.5, 0.0)])
    got, want = _strip_rectangle(corners), _manim(corners)
    for r in (got, want):
        r.shift(np.array([1.0, -2.0, 0.0])).stretch(1.5, 1).set_fill(opacity=0.5)
    _assert_identical(got, want)
    _same(got.get_vertices(), want.get_vertices(), "vertices")
    assert got.width == want.width and got.height == want.height

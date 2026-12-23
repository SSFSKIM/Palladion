"""A moving region against the constant one built from the same numbers (C3 V7, the M2
follow-up): the constant path is Manim's `get_area` and `get_riemann_rectangles`, held to
Manim's goldens, so it is the oracle. Every cell of {shift, rotate, scale, reflect} x {the region,
the graph, the axes, a Group of axes and graph} x {before the region is made, after} x
{area, area with bounded_graph, Riemann rectangles} builds both with every tracker at its
base value, and compares, through Python:

- the polygon: the moving region's base vertices through its transform against the
  constant one's vertices, each reduced to its corners (duplicates and collinear
  vertices dropped: the graphs are lines, so the two are one polygon with different
  subdivisions);
- the box: get_center, width, height and the four extremes;
- a plain `Dot().next_to(region, RIGHT)`;
- the signed area, which a reversed traversal flips.

Exact (1e-9) where the graph lies on its axes as plotted. Where the graph has moved
relative to its axes, Manim's polygon takes the drawn graph's step samples that fall in
the interval, and the moving one samples the interval itself, so the two agree within one
sample step of the graph (`_STEP`, and `_SLIVER` for the signed area), and the polygon's
corners are not compared. The
region cannot be transformed before it is made: those cells are not in the matrix. A cell
the moving form refuses by design is listed in `REFUSED` and asserted to refuse."""

from __future__ import annotations

import itertools as it

import numpy as np
import pytest

from palladion.geometry import Dot
from palladion.mobject import Group, ValueTracker, VGroup
from palladion.mobject.frame import frame_of
from palladion.mobject.membership import to_scene
from palladion.mobject.placement import _stack
from palladion.plot import Axes
from palladion.plot.regions import MovingRegion, at_base

RIGHT = np.array([1.0, 0.0, 0.0])
TRANSFORMS = {
    "shift": lambda m: m.shift((0.6, -0.4, 0.0)),
    "rotate": lambda m: m.rotate(0.3),
    "scale": lambda m: m.scale(1.5),
    "reflect": lambda m: m.stretch(-1, 0, about_point=np.zeros(3)),  # the drawn x falls as the input rises
}
TARGETS = ("region", "graph", "axes", "group")
TIMINGS = ("before", "after")
KINDS = ("area", "bounded", "riemann")
CELLS = [c for c in it.product(KINDS, TRANSFORMS, TARGETS, TIMINGS) if not (c[2] == "region" and c[3] == "before")]
# Refused by design:
# - the graph turned relative to its axes before an area is made: its drawn x then depends
#   on its y, which no fixed sampling of the interval follows;
# - a turn or a scale about the centre of a graph that reads a tracker (the rectangles'
#   moving graph): its centre is a read of its points, which are not numbers (M2's rule).
REFUSED = {
    **{(kind, "rotate", target, "before"): (NotImplementedError, "turned or sheared")
       for kind in ("area", "bounded") for target in ("graph", "axes")},
    **{("riemann", t, target, timing): (TypeError, r"axes\.live\.i2gp") for t in ("rotate", "scale")
       for target in ("graph", "group") for timing in TIMINGS},
}
_SLIVER = 0.05  # square units: the area between Manim's last step sample and the interval's end
_STEP = 0.2  # scene units: one sample step of the graph (0.1 axis units) scaled by 1.5, with its slope


def _build(kind: str, transform: str, target: str, timing: str, moving: bool):
    """The region, built moving (a tracker at its base value) or constant (the number)."""
    b = ValueTracker(2.0).get_value() if moving else 2.0
    k = ValueTracker(0.5).get_value() if moving else 0.5
    ax = Axes()
    g = ax.plot(lambda x: (k if kind == "riemann" else 0.5) * x + 1)
    lower = ax.plot(lambda x: -0.25 * x - 0.5) if kind == "bounded" else None
    move = TRANSFORMS[transform]
    if timing == "before":
        move({"graph": g, "axes": ax, "group": Group(ax, g, *([lower] if lower else []))}[target])
    if kind == "riemann":
        region = ax.get_riemann_rectangles(g, x_range=(0, 2), dx=0.5)
    else:
        region = ax.get_area(g, x_range=(0, b), bounded_graph=lower)
    if timing == "after":
        move({"region": region, "graph": g, "axes": ax, "group": Group(ax, g, *([lower] if lower else []))}[target])
    return region, (timing == "before" and target == "graph") or (timing == "before" and target == "axes")


def _scene_vertices(shape) -> np.ndarray:
    if isinstance(shape, MovingRegion):
        groups = to_scene(shape, frame_of(shape).map_groups([(shape._base_vertices(), (None,) * 3)]))
        return at_base(_stack(groups), "test")[:, :2]
    return np.asarray(shape.get_vertices(), dtype=float)[:, :2]


def _corners(pts: np.ndarray) -> np.ndarray:
    """The polygon's corners: consecutive duplicates and collinear vertices dropped."""
    pts = [p for i, p in enumerate(pts) if i == 0 or np.linalg.norm(p - pts[i - 1]) > 1e-9]
    if len(pts) > 1 and np.linalg.norm(pts[0] - pts[-1]) <= 1e-9:
        pts = pts[:-1]
    changed = True
    while changed and len(pts) > 3:
        changed = False
        for i in range(len(pts)):
            a, p, c = pts[i - 1], pts[i], pts[(i + 1) % len(pts)]
            u, v = p - a, c - p
            if abs(u[0] * v[1] - u[1] * v[0]) <= 1e-9 * (np.linalg.norm(u) * np.linalg.norm(v) + 1e-30):
                del pts[i]
                changed = True
                break
    pts = np.array(pts)
    start = min(range(len(pts)), key=lambda i: (round(pts[i][0], 6), round(pts[i][1], 6)))
    return np.roll(pts, -start, axis=0)


def _signed_area(v: np.ndarray) -> float:
    return 0.5 * float(np.sum(v[:, 0] * np.roll(v[:, 1], -1) - np.roll(v[:, 0], -1) * v[:, 1]))


def _box(region) -> np.ndarray:
    return np.array([*region.get_center()[:2], region.width, region.height, region.get_left()[0],
                     region.get_right()[0], region.get_top()[1], region.get_bottom()[1]], dtype=float)


@pytest.mark.parametrize("cell", CELLS, ids=["-".join(c) for c in CELLS])
def test_a_moving_region_is_its_constant_form(cell) -> None:
    kind, transform, target, timing = cell
    if cell in REFUSED:
        error, message = REFUSED[cell]
        with pytest.raises(error, match=message):
            _build(*cell, moving=True)
        return
    moving, relative = _build(*cell, moving=True)
    constant, _ = _build(*cell, moving=False)
    relative = relative and kind != "riemann"  # rectangles read the graph's function, as Manim's
    atol = _STEP if relative else 1e-9
    m_shapes = list(moving) if kind == "riemann" else [moving]
    c_shapes = list(constant) if kind == "riemann" else [constant]
    assert len(m_shapes) == len(c_shapes)
    assert all(isinstance(m, MovingRegion) for m in m_shapes)
    for m, c in zip(m_shapes, c_shapes, strict=True):  # the traversal: the signed area (a reversed edge flips it)
        assert _signed_area(_scene_vertices(m)) == pytest.approx(_signed_area(_scene_vertices(c)),
                                                                 abs=_SLIVER if relative else 1e-9)
    if not relative:
        for m, c in zip(m_shapes, c_shapes, strict=True):
            mc, cc = _corners(_scene_vertices(m)), _corners(_scene_vertices(c))
            assert mc.shape == cc.shape, (mc, cc)
            np.testing.assert_allclose(mc, cc, atol=atol)
    m_group = VGroup(*m_shapes) if kind == "riemann" else moving
    c_group = VGroup(*c_shapes) if kind == "riemann" else constant
    np.testing.assert_allclose(_box(m_group), _box(c_group), atol=atol)
    np.testing.assert_allclose(Dot().next_to(m_group, RIGHT).get_center(), Dot().next_to(c_group, RIGHT).get_center(),
                               atol=atol)


def test_the_matrix_is_what_it_says() -> None:
    assert len(CELLS) == 84 and len(REFUSED) == 12 and set(REFUSED) <= set(CELLS)

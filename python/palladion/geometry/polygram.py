"""Polygons, stars, rectangles and squares (C3 V4; AD4).

Ported from `manim/mobject/geometry/polygram.py` of Manim CE 0.20.1 (MIT; licences in
this directory, NOTICE.md), operation for operation: a vertex group is a subpath that
starts at its first vertex and runs through each vertex back to the first, one cubic
curve per side; `round_corners` replaces each corner by an `ArcBetweenPoints` and joins
the arcs with straight curves (on an expression path the corner's turn and its sign are
expressions, the sign by `where`). A `Rectangle`'s grid lines are keyed
`child_key("grid_x<i>")` and `child_key("grid_y<i>")` (Z4).

A `ConvexHull` is Manim's QuickHull (`_qhull.py`) walked into one vertex cycle, with
two differences that make it reproducible, which Manim's is not: the hull starts from
extreme points rather than a random draw, so a point on an edge is never a vertex, and
the cycle runs counter-clockwise from its lexicographically smallest vertex, where
Manim's start and direction follow per-process hash order (`_qhull.py`).
"""

from __future__ import annotations

from functools import cache
from math import ceil

import numpy as np

from palladion.core.nodes import FILL_RULES
from palladion.mobject import VGroup, VMobject
from palladion.mobject import manim_math as mm
from palladion.mobject.values import is_expr, pack, static
from palladion.mobject.vmobject import closed_corners, straight
from palladion.theme.colors import BLUE
from palladion.theme.constants import DL, DOWN, DR, RIGHT, TAU, UL, UR
from palladion.theme.tokens import named

from ._params import _follows, classified
from ._space import adjacent_n_tuples, adjacent_pairs, angle_between, cross, regular_vertices, sign, times, unit, varies
from .arc import ArcBetweenPoints, arc_between


class Polygram(VMobject):
    """One closed subpath per vertex group."""

    @classified(expression=("vertex_groups",), inert=("color",))
    def __init__(self, *vertex_groups, color=BLUE, **kwargs):
        super().__init__(color=color, **kwargs)
        vertex_groups = [list(vertices) for vertices in vertex_groups]
        # At once: a path that grows a subpath at a time is written to its node anew for each.
        steps = "start_new_path", "add_points_as_corners"
        if (self._is_new() and not len(self._pts) and all(getattr(type(self), n) is getattr(VMobject, n) for n in steps)
                and (points := closed_corners(vertex_groups)) is not None):
            self._set_points(points)
            return
        for vertices in vertex_groups:
            first_vertex, *vertices = vertices
            first_vertex = np.array(first_vertex)
            self.start_new_path(first_vertex)
            self.add_points_as_corners([*(np.array(vertex) for vertex in vertices), first_vertex])

    def get_vertices(self) -> np.ndarray:
        return self.get_start_anchors()

    def get_vertex_groups(self) -> list[np.ndarray]:
        vertex_groups = []
        group = []
        for start, end in zip(self.get_start_anchors(), self.get_end_anchors(), strict=True):
            group.append(start)
            if self.consider_points_equals(end, group[0]):
                vertex_groups.append(np.array(group))
                group = []
        return vertex_groups

    def round_corners(self, radius: float | list[float] = 0.5, evenly_distribute_anchors: bool = False,
                      components_per_rounded_corner: int = 2):
        radius = [named(r, "a corner's radius", "number") for r in radius] if isinstance(radius, (list, tuple)) else named(radius, "a corner's radius", "number")
        if is_expr(radius):
            radius = [radius]
        elif radius == 0:
            return self
        from .line import Line

        plain = type(components_per_rounded_corner) is int and not (Line._defaults_changed()
                                                                    or ArcBetweenPoints._defaults_changed())
        new_points: list = []
        for vertex_group in self.get_vertex_groups():
            vertex_group = pack(vertex_group)  # numbers as float64; with an expression, a `Vector`
            corners = []  # each arc's start, end and angle
            # A list of radii is repeated to the number of vertices.
            if isinstance(radius, (int, float)):
                radius_list = [radius] * len(vertex_group)
            else:
                radius_list = radius * ceil(len(vertex_group) / len(radius))
            for current_radius, (v1, v2, v3) in zip(radius_list, adjacent_n_tuples(vertex_group, 3), strict=True):
                vect1 = v2 - v1
                vect2 = v3 - v2
                unit_vect1 = unit(vect1)
                unit_vect2 = unit(vect2)
                angle = angle_between(vect1, vect2)
                # A negative radius turns the arc inward.
                angle *= np.sign(current_radius)
                # Length cut off each side, and which way to turn.
                cut_off_length = current_radius * np.tan(angle / 2)
                turn_sign = sign(cross(vect1, vect2)[2])
                corners.append((v2 - times(unit_vect1, cut_off_length), v2 + times(unit_vect2, cut_off_length),
                                turn_sign * angle))
            if plain and not varies(corners):
                new_points.extend(_corners_of_numbers(corners, evenly_distribute_anchors, components_per_rounded_corner))
                continue
            arcs = [ArcBetweenPoints(start, end, angle=turn, num_components=components_per_rounded_corner)
                    for start, end, turn in corners]
            if evenly_distribute_anchors:
                # Arcs of zero length have no curves worth counting.
                nonzero_length_arcs = [arc for arc in arcs if len(arc.points) > 4]
                if len(nonzero_length_arcs) > 0:
                    total_arc_length = sum([arc.get_arc_length() for arc in nonzero_length_arcs])
                    num_curves = sum([len(arc.points) for arc in nonzero_length_arcs]) / 4
                    average_arc_length = total_arc_length / num_curves
                else:
                    average_arc_length = 1.0
            # The arcs start at the second vertex: the last one goes first.
            arcs = [arcs[-1], *arcs[:-1]]
            for arc1, arc2 in adjacent_pairs(arcs):
                new_points.extend(arc1.points)
                line = Line(arc1.get_end(), arc2.get_start())
                # Lines as many curves long as the average arc's.
                if evenly_distribute_anchors:
                    line.insert_n_curves(ceil(line.get_length() / average_arc_length))
                new_points.extend(line.points)
        self.set_points(np.array(new_points))
        return self


def _corners_of_numbers(corners, evenly_distribute_anchors: bool, num_components: int) -> np.ndarray:
    """`Polygram.round_corners` of one vertex group of numbers: the points of its arcs and of the lines between them."""
    arcs = [arc_between(start, end, turn, num_components) for start, end, turn in corners]
    if evenly_distribute_anchors:
        curved = [arc for arc in arcs if len(arc) > 4]
        average = 1.0
        if curved:
            lengths = [sum(np.sum(p) for p in mm.length_pieces(arc.reshape(-1, 4, 3))) for arc in curved]
            average = sum(lengths) / (sum(map(len, curved)) / 4)
    pieces = []
    for arc, after in adjacent_pairs([arcs[-1], *arcs[:-1]]):
        line = straight(arc[-1:], after[:1])
        if evenly_distribute_anchors:
            added = ceil(float(np.linalg.norm(line[0] - line[-1])) / average)
            line = mm.bezier_remap(line.reshape(1, 4, 3), 1 + added).reshape(-1, 3)
        pieces += arc, line
    return np.concatenate(pieces)


class Polygon(Polygram):
    """The closed shape through the corners given, `Polygon(a, b, c)`. A corner may follow a value."""

    @classified(expression=("vertices",))
    def __init__(self, *vertices, **kwargs) -> None:
        super().__init__(vertices, **kwargs)


class RegularPolygram(Polygram):
    @classified(
        expression=("radius", "start_angle"),
        structural={"num_vertices": "how many vertices it has", "density": "which vertices its sides join"},
    )
    def __init__(self, num_vertices: int, *, density: int = 2, radius: float = 1, start_angle: float | None = None,
                 **kwargs) -> None:
        # A star polygon may be several polygons ("gons") of equal density.
        num_gons = np.gcd(num_vertices, density)
        num_vertices //= num_gons
        density //= num_gons

        def gen_polygon_vertices(start_angle):
            reg_vertices, start_angle = regular_vertices(num_vertices, radius=radius, start_angle=start_angle)
            vertices = []
            i = 0
            while True:
                vertices.append(reg_vertices[i])
                i += density
                i %= num_vertices
                if i == 0:
                    break
            return vertices, start_angle

        first_group, self.start_angle = gen_polygon_vertices(start_angle)
        vertex_groups = [first_group]
        for i in range(1, num_gons):
            start_angle = self.start_angle + (i / num_gons) * (TAU / num_vertices)
            group, _ = gen_polygon_vertices(start_angle)
            vertex_groups.append(group)
        super().__init__(*vertex_groups, **kwargs)


class RegularPolygon(RegularPolygram):
    """`n` equal sides. `radius` (1) runs from the centre to a corner, and `start_angle` is the
    direction of the first corner; both may follow a value. By default an odd one points up and
    an even one has a corner at the right."""

    @classified(structural={"n": "how many vertices it has"})
    def __init__(self, n: int = 6, **kwargs) -> None:
        super().__init__(n, density=1, **kwargs)


class Star(Polygon):
    @classified(
        expression=("outer_radius", "inner_radius", "start_angle"),
        structural={"n": "how many points it has", "density": "which vertices its sides join"},
    )
    def __init__(self, n: int = 5, *, outer_radius: float = 1, inner_radius: float | None = None, density: int = 2,
                 start_angle: float | None = TAU / 4, **kwargs) -> None:
        inner_angle = TAU / (2 * n)
        if inner_radius is None:
            # The inner radius at which the sides of a regular star polygon of this
            # density would cross.
            if density <= 0 or density >= n / 2:
                raise ValueError(f"Incompatible density {density} for number of points {n}")
            outer_angle = TAU * density / n
            inverse_x = 1 - np.tan(inner_angle) * ((np.cos(outer_angle) - 1) / np.sin(outer_angle))
            inner_radius = outer_radius / (np.cos(inner_angle) * inverse_x)
        outer_vertices, self.start_angle = regular_vertices(n, radius=outer_radius, start_angle=start_angle)
        inner_vertices, _ = regular_vertices(n, radius=inner_radius, start_angle=self.start_angle + inner_angle)
        vertices: list = []
        for pair in zip(outer_vertices, inner_vertices, strict=True):
            vertices.extend(pair)
        super().__init__(*vertices, **kwargs)


class Triangle(RegularPolygon):
    """Three equal sides, on its base: `Triangle(radius=1)`, the radius from the centre to a corner.
    Any other triangle is `Polygon(a, b, c)`."""

    @classified()
    def __init__(self, **kwargs) -> None:
        super().__init__(n=3, **kwargs)


@cache
def _rectangle_template():
    # The default rectangle's four straight cubics, centred at the origin.
    points = np.array(Rectangle(width=4., height=2., grid_xstep=None, grid_ystep=None)._pts, dtype=float)
    points.flags.writeable = False
    return points, np.ptp(points[:, :2], axis=0)


class Rectangle(Polygon):
    @classmethod
    def _from_bounds(cls, lo, hi):
        """An editable, axis-aligned rectangle from numeric extents, with
        no grid. Avoid the two general stretches and placement per strip.
        Keep the same straight cubic controls, including for zero extents."""
        points, size = _rectangle_template()
        placed = points.copy()
        placed[:, :2] *= (hi[:2] - lo[:2]) / size
        placed += (lo + hi) / 2
        placed += 0.  # canonical +0 on collapsed edges, as after placement
        rect = cls.__new__(cls)
        VMobject.__init__(rect)
        rect._set_points(static(placed))
        rect.grid_lines = VGroup()
        return rect

    @classified(
        expression=("height", "width"),
        structural={"grid_xstep": "how many grid lines it has", "grid_ystep": "how many grid lines it has"},
        inert=("color", "mark_paths_closed", "close_new_points"),
    )
    def __init__(self, color=None, height: float = 2.0, width: float = 4.0, grid_xstep: float | None = None,
                 grid_ystep: float | None = None, mark_paths_closed: bool = True, close_new_points: bool = True,
                 **kwargs):
        # `mark_paths_closed` and `close_new_points` are taken and unused, as in Manim.
        super().__init__(UR, UL, DL, DR, color=color, **kwargs)
        if not self._size_at_once(width, height):
            self.stretch_to_fit_width(width)
            self.stretch_to_fit_height(height)
        self.grid_lines = VGroup()
        if grid_xstep or grid_ystep:
            from .line import Line

            v = self.get_vertices()
        if grid_xstep:
            grid_xstep = abs(grid_xstep)
            count = int(width / grid_xstep)
            grid = VGroup(*(Line(v[1] + i * grid_xstep * RIGHT, v[1] + i * grid_xstep * RIGHT + height * DOWN,
                                 color=color, key=self.child_key(f"grid_x{i}")) for i in range(1, count)))
            self.grid_lines.add(grid)
        if grid_ystep:
            grid_ystep = abs(grid_ystep)
            count = int(height / grid_ystep)
            grid = VGroup(*(Line(v[1] + i * grid_ystep * DOWN, v[1] + i * grid_ystep * DOWN + width * RIGHT,
                                 color=color, key=self.child_key(f"grid_y{i}")) for i in range(1, count)))
            self.grid_lines.add(grid)
        if self.grid_lines:
            self.add(self.grid_lines)


class Square(Rectangle):
    @classified(expression=("side_length",))
    def __init__(self, side_length: float = 2.0, **kwargs) -> None:
        super().__init__(height=side_length, width=side_length, **kwargs)

    @property
    def side_length(self) -> float:
        return float(np.linalg.norm(self.get_vertices()[0] - self.get_vertices()[1]))

    @side_length.setter
    def side_length(self, value: float) -> None:
        self.scale(value / self.side_length)


class RoundedRectangle(Rectangle):
    @classified(
        structural={"corner_radius": "whether the corners are rounded (at 0 Manim keeps the four sharp corners)"},
    )
    def __init__(self, corner_radius: float | list[float] = 0.5, **kwargs):
        super().__init__(**kwargs)
        self.corner_radius = corner_radius
        self.round_corners(self.corner_radius)


class Cutout(VMobject):
    """A shape with holes: each further shape is appended turning the other way.

    Where one of them varies (corners that are expressions, a `.move_to` of a value), which way it
    turns is not a number to choose by: every shape is appended as it is, and the fill leaves out
    what lies inside an even number of them, which is the same holes at every instant."""

    @classified(targets=("main_shape", "mobjects"))
    def __init__(self, main_shape, *mobjects, **kwargs) -> None:
        super().__init__(**kwargs)
        if _follows(main_shape) or any(map(_follows, mobjects)):
            for mobject in (main_shape, *mobjects):
                self._append_points(mobject.points)
            self.node.fill_rule = FILL_RULES["evenodd"]
            return
        self._append_points(main_shape.points)
        sub_direction = "CCW" if main_shape.get_direction() == "CW" else "CW"
        for mobject in mobjects:
            self._append_points(mobject.force_direction(sub_direction).points)


class ConvexHull(Polygram):
    """The convex hull of `points` in the xy-plane (z is dropped), one vertex per extreme
    point, counter-clockwise from the lexicographically smallest; a point within
    `tolerance` of an edge is inside."""

    @classified(
        structural={
            "points": "which points are the hull's vertices",
            "tolerance": "which points are the hull's vertices",
        },
    )
    def __init__(self, *points, tolerance: float = 1e-05, **kwargs) -> None:
        from ._qhull import QuickHull, canonical_cycle

        array = np.array(points, dtype=float)[:, :2]  # integer points too
        hull = QuickHull(tolerance)
        hull.build(array)
        # Manim's walk: from one facet's two points, on through each next facet's other point.
        facets = [f for f in dict.fromkeys(hull.facets) if f not in hull.removed]
        facet = facets.pop(0)
        subfacets = list(facet.subfacets)
        while len(subfacets) <= len(facets):
            sf = subfacets[-1]
            (facet,) = [f for f in hull.neighbors[sf] if f != facet]
            (sf,) = [s for s in facet.subfacets if s != sf]
            subfacets.append(sf)
        coordinates = canonical_cycle(np.vstack([sf.coordinates for sf in subfacets]))
        vertices = np.hstack((coordinates, np.zeros((len(coordinates), 1))))
        super().__init__(vertices, **kwargs)


__all__ = ["Polygram", "Polygon", "RegularPolygram", "RegularPolygon", "Star", "Triangle", "Rectangle", "Square",
           "RoundedRectangle", "Cutout", "ConvexHull"]

"""Arcs, circles, dots, sectors and the tip behaviour of open paths (C3 V4; AD4).

Ported from `manim/mobject/geometry/arc.py` of Manim CE 0.20.1 (MIT; licences in this
directory, NOTICE.md), operation for operation, so control points, curve counts and
subpath order are Manim's: an `Arc` is `num_components - 1` cubic curves whose handles
sit at `4/3 · tan(dθ/4)` along the tangents, built on the unit circle, scaled by the
radius about the origin and shifted to its centre.

`TipableVMobject` is the tip behaviour of an open path: `add_tip` makes a tip
(`tips.py`), turns it to the path's last tangent, and pulls the path's end back to the
tip's base. A tip `add_tip` makes is keyed `child_key("tip")` (or `"start_tip"`; a later
tip at the same end `"tip2"`, `"tip3"`, ...), so a keyed arrow's tips keep their identity
across edits of the scene (Z4); `create_tip` and `get_unpositioned_tip` return unkeyed
tips, as Manim's do, and `add_tip` goes through them so a subclass's override is used.
"""

from __future__ import annotations

import itertools
import warnings

import numpy as np

from palladion.mobject import VGroup, VMobject
from palladion.theme.colors import BLACK, BLUE, RED, WHITE
from palladion.theme.constants import (DEFAULT_ARROW_TIP_LENGTH, DEFAULT_DOT_RADIUS, LEFT, ORIGIN, OUT, PI, RIGHT,
                                       SMALL_BUFF, TAU, UP)

from ._params import classified
from ._space import (adjacent_pairs, angle_between_vectors, angle_of_vector, cartesian_to_spherical,
                     line_intersection, perpendicular_bisector, rotate_vector)


class TipableVMobject(VMobject):
    """An open path that can carry a tip at either end (Manim's base of arcs and lines)."""

    @classified(expression=("tip_length",), inert=("normal_vector", "tip_style"))
    def __init__(self, tip_length: float = DEFAULT_ARROW_TIP_LENGTH, normal_vector=OUT, tip_style: dict | None = None,
                 **kwargs) -> None:
        self.tip_length = tip_length
        self.normal_vector = normal_vector
        self.tip_style = tip_style if tip_style is not None else {}
        super().__init__(**kwargs)

    # -- adding, creating and positioning tips ------------------------------------------
    def add_tip(self, tip=None, tip_shape=None, tip_length: float | None = None, tip_width: float | None = None,
                at_start: bool = False):
        if tip is None:
            tip = self.create_tip(tip_shape, tip_length, tip_width, at_start)
            if tip.key is None:
                self._key_tip(tip, at_start)
        else:
            self.position_tip(tip, at_start)
        self.reset_endpoints_based_on_tip(tip, at_start)
        self.assign_tip_attr(tip, at_start)
        self.add(tip)
        return self

    def _key_tip(self, tip, at_start: bool) -> None:
        """Keys a tip `add_tip` made by its role, `tip` or `start_tip`; a later tip at the
        same end takes the first of `<role>2`, `<role>3`, ... that no member of the path
        holds, so every tip of a keyed path has its own key (Z4)."""
        role = "start_tip" if at_start else "tip"
        if self.child_key(role) is None:
            return
        held = {n.key for n in self.family_nodes()}
        key = next(k for k in (self.child_key(role if i == 1 else f"{role}{i}") for i in itertools.count(1))
                   if k not in held)
        if not isinstance(key, str) or not key:  # as `Node.__init__` validates `key=`
            raise ValueError("key= is a non-empty string")
        tip.node.key = key

    def create_tip(self, tip_shape=None, tip_length: float | None = None, tip_width: float | None = None,
                   at_start: bool = False):
        """A tip styled and positioned at the start or end (Manim's); unkeyed, as `add_tip`
        keys the tips it makes."""
        tip = self.get_unpositioned_tip(tip_shape, tip_length, tip_width)
        self.position_tip(tip, at_start)
        return tip

    def get_unpositioned_tip(self, tip_shape=None, tip_length: float | None = None, tip_width: float | None = None):
        """A tip styled from the path and `tip_style`, not yet positioned (Manim's); unkeyed
        unless `tip_style` gives `key`."""
        from .tips import ArrowTriangleFilledTip

        style: dict = {}
        if tip_shape is None:
            tip_shape = ArrowTriangleFilledTip
        if tip_shape is ArrowTriangleFilledTip:
            if tip_width is None:
                tip_width = self.get_default_tip_length()
            style.update({"width": tip_width})
        if tip_length is None:
            tip_length = self.get_default_tip_length()
        color = self.get_color()
        style.update({"fill_color": color, "stroke_color": color})
        style.update(self.tip_style)
        return tip_shape(length=tip_length, **style)

    def position_tip(self, tip, at_start: bool = False):
        if at_start:
            anchor = self.get_start()
            handle = self.get_first_handle()
        else:
            handle = self.get_last_handle()
            anchor = self.get_end()
        angles = cartesian_to_spherical(handle - anchor)
        tip.rotate(angles[1] - PI - tip.tip_angle)  # along the azimuth
        if not hasattr(self, "_init_positioning_axis"):
            axis = np.array([np.sin(angles[1]), -np.cos(angles[1]), 0])  # the tip's perpendicular
            tip.rotate(-angles[2] + PI / 2, axis=axis)  # along the vertical, about that axis
            self._init_positioning_axis = axis
        tip.shift(anchor - tip.tip_point)
        return tip

    def reset_endpoints_based_on_tip(self, tip, at_start: bool):
        if self.get_length() == 0:
            return self
        if at_start:
            self.put_start_and_end_on(tip.base, self.get_end())
        else:
            self.put_start_and_end_on(self.get_start(), tip.base)
        return self

    def assign_tip_attr(self, tip, at_start: bool):
        if at_start:
            self.start_tip = tip
        else:
            self.tip = tip
        return self

    # -- checking for, removing and reading tips ---------------------------------------
    def has_tip(self) -> bool:
        return hasattr(self, "tip") and self.tip in self

    def has_start_tip(self) -> bool:
        return hasattr(self, "start_tip") and self.start_tip in self

    def pop_tips(self) -> VGroup:
        start, end = self.get_start_and_end()
        result = self.get_group_class()()
        if self.has_tip():
            result.add(self.tip)
            self.remove(self.tip)
        if self.has_start_tip():
            result.add(self.start_tip)
            self.remove(self.start_tip)
        if result.submobjects:
            self.put_start_and_end_on(start, end)
        return result

    def get_tips(self) -> VGroup:
        result = self.get_group_class()()
        if hasattr(self, "tip"):
            result.add(self.tip)
        if hasattr(self, "start_tip"):
            result.add(self.start_tip)
        return result

    def get_tip(self):
        tips = self.get_tips()
        if len(tips) == 0:
            raise Exception("tip not found")
        return tips[0]

    def get_default_tip_length(self) -> float:
        return self.tip_length

    def get_first_handle(self) -> np.ndarray:
        return self.points[1]

    def get_last_handle(self) -> np.ndarray:
        return self.points[-2]

    def get_end(self):
        if self.has_tip():
            return self.tip.get_start()
        return super().get_end()

    def get_start(self):
        if self.has_start_tip():
            return self.start_tip.get_start()
        return super().get_start()

    def get_length(self) -> float:
        start, end = self.get_start_and_end()
        return float(np.linalg.norm(start - end))


class Arc(TipableVMobject):
    """A circular arc of `angle` from `start_angle`, of `num_components - 1` cubic curves."""

    @classified(
        expression=("radius", "start_angle", "angle", "arc_center"),
        structural={"num_components": "how many curves the arc has"},
    )
    def __init__(self, radius: float | None = 1.0, start_angle: float = 0, angle: float = TAU / 4,
                 num_components: int = 9, arc_center=ORIGIN, **kwargs) -> None:
        if radius is None:  # ArcBetweenPoints passes None
            radius = 1.0
        self.radius = radius
        self.num_components = num_components
        self.arc_center = np.asarray(arc_center)
        self.start_angle = start_angle
        self.angle = angle
        self._failed_to_get_center = False
        super().__init__(**kwargs)

    def generate_points(self) -> None:
        self._set_pre_positioned_points()
        self.scale(self.radius, about_point=ORIGIN)
        self.shift(self.arc_center)

    def _set_pre_positioned_points(self) -> None:
        anchors = np.array([np.cos(a) * RIGHT + np.sin(a) * UP
                            for a in np.linspace(self.start_angle, self.start_angle + self.angle,
                                                 self.num_components)])
        # The tangent vectors are rotations of the anchors by a quarter turn.
        d_theta = self.angle / (self.num_components - 1.0)
        tangent_vectors = np.zeros(anchors.shape)
        tangent_vectors[:, 1] = anchors[:, 0]
        tangent_vectors[:, 0] = -anchors[:, 1]
        factor = 4 / 3 * np.tan(d_theta / 4)
        handles1 = anchors[:-1] + factor * tangent_vectors[:-1]
        handles2 = anchors[1:] - factor * tangent_vectors[1:]
        self.set_anchors_and_handles(anchors[:-1], handles1, handles2, anchors[1:])

    def get_arc_center(self, warning: bool = True) -> np.ndarray:
        """The centre, from the normals at the first curve's two anchors."""
        a1, h1, h2, a2 = self.points[:4]
        if np.all(a1 == a2):  # a single point
            return np.copy(a1)
        t1 = h1 - a1
        t2 = h2 - a2
        n1 = rotate_vector(t1, TAU / 4)
        n2 = rotate_vector(t2, TAU / 4)
        try:
            return line_intersection(line1=(a1, a1 + n1), line2=(a2, a2 + n2))
        except Exception:
            if warning:
                warnings.warn("Can't find Arc center, using ORIGIN instead", stacklevel=1)
            self._failed_to_get_center = True
            return np.array(ORIGIN)

    def move_arc_center_to(self, point):
        self.shift(point - self.get_arc_center())
        return self

    def stop_angle(self) -> float:
        return angle_of_vector(self.points[-1] - self.get_arc_center()) % TAU


class ArcBetweenPoints(Arc):
    """An arc from `start` to `end`, of `angle`, or of `radius` (its sign picks the side)."""

    @classified(
        expression=("start", "end", "angle"),
        structural={"radius": "which side the arc bows to (the radius's sign) and whether it can join the points"},
    )
    def __init__(self, start, end, angle: float = TAU / 4, radius: float | None = None, **kwargs) -> None:
        if radius is not None:
            self.radius = radius
            if radius < 0:
                sign = -2
                radius *= -1
            else:
                sign = 2
            halfdist = np.linalg.norm(np.array(start) - np.array(end)) / 2
            if radius < halfdist:
                raise ValueError("ArcBetweenPoints called with a radius that is smaller than half the distance "
                                 "between the points.")
            arc_height = radius - np.sqrt(radius**2 - halfdist**2)
            angle = np.arccos((radius - arc_height) / radius) * sign
        super().__init__(radius=radius, angle=angle, **kwargs)
        if angle == 0:
            self.set_points_as_corners(np.array([LEFT, RIGHT]))
        self.put_start_and_end_on(start, end)
        if radius is None:
            center = self.get_arc_center(warning=False)
            if not self._failed_to_get_center:
                self.radius = float(np.linalg.norm(np.array(start) - np.array(center)))
            else:
                self.radius = np.inf


class TangentialArc(ArcBetweenPoints):
    """The arc of `radius` tangent to two lines, in the quadrant `corner` picks."""

    @classified(
        structural={
            "radius": "which side the arc bows to (the radius's sign) and whether it can join the points",
            "corner": "which of the four corners between the lines the arc rounds",
        },
        targets=("line1", "line2"),
    )
    def __init__(self, line1, line2, radius: float, corner=(1, 1), **kwargs):
        self.line1 = line1
        self.line2 = line2
        intersection_point = line_intersection([line1.get_start(), line1.get_end()],
                                               [line2.get_start(), line2.get_end()])
        s1, s2 = corner
        unit_vector1 = s1 * line1.get_unit_vector()
        unit_vector2 = s2 * line2.get_unit_vector()
        corner_angle = angle_between_vectors(unit_vector1, unit_vector2)
        tangent_point_distance = radius / np.tan(corner_angle / 2)
        tangent_point1 = intersection_point + tangent_point_distance * unit_vector1
        tangent_point2 = intersection_point + tangent_point_distance * unit_vector2
        cross_product = unit_vector1[0] * unit_vector2[1] - unit_vector1[1] * unit_vector2[0]
        if cross_product < 0:
            start_point, end_point = tangent_point1, tangent_point2
        else:
            start_point, end_point = tangent_point2, tangent_point1
        super().__init__(start=start_point, end=end_point, radius=radius, **kwargs)


class CurvedArrow(ArcBetweenPoints):
    @classified(expression=("start_point", "end_point"))
    def __init__(self, start_point, end_point, **kwargs) -> None:
        from .tips import ArrowTriangleFilledTip

        tip_shape = kwargs.pop("tip_shape", ArrowTriangleFilledTip)
        super().__init__(start_point, end_point, **kwargs)
        self.add_tip(tip_shape=tip_shape)


class CurvedDoubleArrow(CurvedArrow):
    @classified(expression=("start_point", "end_point"))
    def __init__(self, start_point, end_point, **kwargs) -> None:
        if "tip_shape_end" in kwargs:
            kwargs["tip_shape"] = kwargs.pop("tip_shape_end")
        from .tips import ArrowTriangleFilledTip

        tip_shape_start = kwargs.pop("tip_shape_start", ArrowTriangleFilledTip)
        super().__init__(start_point, end_point, **kwargs)
        self.add_tip(at_start=True, tip_shape=tip_shape_start)


class Circle(Arc):
    @classified(expression=("radius",), inert=("color",))
    def __init__(self, radius: float | None = None, color=RED, **kwargs) -> None:
        super().__init__(radius=radius, start_angle=0, angle=TAU, color=color, **kwargs)

    def surround(self, mobject, dim_to_match: int = 0, stretch: bool = False, buffer_factor: float = 1.2):
        self.replace(mobject, dim_to_match, stretch)
        self.width = np.sqrt(mobject.width**2 + mobject.height**2)
        return self.scale(buffer_factor)

    def point_at_angle(self, angle: float):
        proportion = angle / TAU
        proportion -= np.floor(proportion)
        return self.point_from_proportion(proportion)

    @staticmethod
    def from_three_points(p1, p2, p3, **kwargs) -> Circle:
        center = line_intersection(perpendicular_bisector([np.asarray(p1), np.asarray(p2)]),
                                   perpendicular_bisector([np.asarray(p2), np.asarray(p3)]))
        radius = float(np.linalg.norm(p1 - center))
        return Circle(radius=radius, **kwargs).shift(center)


class Dot(Circle):
    @classified(expression=("point", "radius"), inert=("stroke_width", "fill_opacity", "color"))
    def __init__(self, point=ORIGIN, radius: float = DEFAULT_DOT_RADIUS, stroke_width: float = 0,
                 fill_opacity: float = 1.0, color=WHITE, **kwargs) -> None:
        super().__init__(arc_center=point, radius=radius, stroke_width=stroke_width, fill_opacity=fill_opacity,
                         color=color, **kwargs)


class AnnotationDot(Dot):
    @classified(expression=("radius",), inert=("stroke_width", "stroke_color", "fill_color"))
    def __init__(self, radius: float = DEFAULT_DOT_RADIUS * 1.3, stroke_width: float = 5, stroke_color=WHITE,
                 fill_color=BLUE, **kwargs) -> None:
        super().__init__(radius=radius, stroke_width=stroke_width, stroke_color=stroke_color, fill_color=fill_color,
                         **kwargs)


class LabeledDot(Dot):
    """A dot sized to hold a label; a string label is a black `MathTex` keyed `child_key("label")`."""

    @classified(expression=("radius", "buff"), targets=("label",))
    def __init__(self, label, radius: float | None = None, buff: float = SMALL_BUFF, **kwargs) -> None:
        if isinstance(label, str):
            from palladion.tex import MathTex

            key = kwargs.get("key")
            rendered_label = MathTex(label, color=BLACK, key=None if key is None else f"{key}.label")
        else:
            rendered_label = label
        if radius is None:
            radius = buff + float(np.linalg.norm([rendered_label.width, rendered_label.height]) / 2)
        super().__init__(radius=radius, **kwargs)
        rendered_label.move_to(self.get_center())
        self.add(rendered_label)


class Ellipse(Circle):
    @classified(expression=("width", "height"))
    def __init__(self, width: float = 2, height: float = 1, **kwargs) -> None:
        super().__init__(**kwargs)
        self.stretch_to_fit_width(width)
        self.stretch_to_fit_height(height)


class AnnularSector(Arc):
    @classified(
        expression=("inner_radius", "outer_radius", "angle", "start_angle"),
        inert=("fill_opacity", "stroke_width", "color"),
    )
    def __init__(self, inner_radius: float = 1, outer_radius: float = 2, angle: float = TAU / 4,
                 start_angle: float = 0, fill_opacity: float = 1, stroke_width: float = 0, color=WHITE,
                 **kwargs) -> None:
        self.inner_radius = inner_radius
        self.outer_radius = outer_radius
        super().__init__(start_angle=start_angle, angle=angle, fill_opacity=fill_opacity, stroke_width=stroke_width,
                         color=color, **kwargs)

    def generate_points(self) -> None:
        inner_arc, outer_arc = (Arc(start_angle=self.start_angle, angle=self.angle, radius=radius,
                                    arc_center=self.arc_center) for radius in (self.inner_radius, self.outer_radius))
        outer_arc.reverse_points()
        self._append_points(inner_arc.points)
        self.add_line_to(outer_arc.points[0])
        self._append_points(outer_arc.points)
        self.add_line_to(inner_arc.points[0])


class Sector(AnnularSector):
    @classified(expression=("radius",))
    def __init__(self, radius: float = 1, **kwargs) -> None:
        super().__init__(inner_radius=0, outer_radius=radius, **kwargs)


class Annulus(Circle):
    @classified(
        expression=("inner_radius", "outer_radius"),
        inert=("fill_opacity", "stroke_width", "color", "mark_paths_closed"),
    )
    def __init__(self, inner_radius: float = 1, outer_radius: float = 2, fill_opacity: float = 1,
                 stroke_width: float = 0, color=WHITE, mark_paths_closed: bool = False, **kwargs) -> None:
        self.mark_paths_closed = mark_paths_closed  # here for Manim's signature
        self.inner_radius = inner_radius
        self.outer_radius = outer_radius
        super().__init__(fill_opacity=fill_opacity, stroke_width=stroke_width, color=color, **kwargs)

    def generate_points(self) -> None:
        self.radius = self.outer_radius
        outer_circle = Circle(radius=self.outer_radius)
        inner_circle = Circle(radius=self.inner_radius)
        inner_circle.reverse_points()
        self._append_points(outer_circle.points)
        self._append_points(inner_circle.points)
        self.shift(self.arc_center)


class CubicBezier(VMobject):
    @classified(expression=("start_anchor", "start_handle", "end_handle", "end_anchor"))
    def __init__(self, start_anchor, start_handle, end_handle, end_anchor, **kwargs) -> None:
        super().__init__(**kwargs)
        self.add_cubic_bezier_curve(start_anchor, start_handle, end_handle, end_anchor)


class ArcPolygon(VMobject):
    """A closed path of arcs between consecutive vertices; the arcs are also its
    submobjects (as Manim draws them), keyed `child_key("arc<i>")`."""

    @classified(
        expression=("vertices", "angle"),
        structural={"radius": "whether the sides are arcs of one radius or of one angle"},
        passed=("arc_config",),
    )
    def __init__(self, *vertices, angle: float = PI / 4, radius: float | None = None,
                 arc_config: list[dict] | dict | None = None, **kwargs) -> None:
        n = len(vertices)
        point_pairs = [(vertices[k], vertices[(k + 1) % n]) for k in range(n)]
        if not arc_config:
            if radius:
                all_arc_configs = itertools.repeat({"radius": radius}, len(point_pairs))
            else:
                all_arc_configs = itertools.repeat({"angle": angle}, len(point_pairs))
        elif isinstance(arc_config, dict):
            all_arc_configs = itertools.repeat(arc_config, len(point_pairs))
        else:
            assert len(arc_config) == n
            all_arc_configs = arc_config
        key = kwargs.get("key")
        arcs = [ArcBetweenPoints(*pair, **{"key": None if key is None else f"{key}.arc{i}", **conf})
                for i, (pair, conf) in enumerate(zip(point_pairs, all_arc_configs, strict=True))]
        super().__init__(**kwargs)
        self.add(*arcs)
        for arc in arcs:
            self._append_points(arc.points)
        self.arcs = arcs


class ArcPolygonFromArcs(VMobject):
    """A closed path through given arcs, joined by straight curves; the arcs are also
    its submobjects."""

    @classified(
        structural={
            "arcs": "how many straight curves join each arc to the next (Manim counts them from the arcs' lengths)",
        },
    )
    def __init__(self, *arcs, **kwargs) -> None:
        if not all(isinstance(m, (Arc, ArcBetweenPoints)) for m in arcs):
            raise ValueError("All ArcPolygon submobjects must be of type Arc/ArcBetweenPoints")
        super().__init__(**kwargs)
        self.add(*arcs)
        self.arcs = [*arcs]
        from .line import Line

        for arc1, arc2 in adjacent_pairs(arcs):
            self._append_points(arc1.points)
            line = Line(arc1.get_end(), arc2.get_start())
            len_ratio = line.get_length() / arc1.get_arc_length()
            if np.isnan(len_ratio) or np.isinf(len_ratio):
                continue
            line.insert_n_curves(int(arc1.get_num_curves() * len_ratio))
            self._append_points(line.points)


# TipableVMobject is a `general` row (the tip behaviour of open paths): importable by
# its path, not exported.
__all__ = ["Arc", "ArcBetweenPoints", "CurvedArrow", "CurvedDoubleArrow", "Circle", "Dot",
           "AnnotationDot", "LabeledDot", "Ellipse", "AnnularSector", "Sector", "Annulus", "CubicBezier",
           "ArcPolygon", "ArcPolygonFromArcs", "TangentialArc"]

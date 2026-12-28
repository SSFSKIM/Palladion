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

A shape whose parameter varies is an expression path (`_params.py`) built by the same
arithmetic on expressions, where it is the same operations, and otherwise by these
forms, which agree with Manim's to rounding: angles spread as `np.linspace` spreads
them; a tip on a path that varies is one too, turned about its centre by the matrix of
its turn (which leaves its sheen direction as it was), the turn toward the plane's
normal, by 0 there, left out; Manim's choices of a value (`TangentialArc`'s corner)
by `where`; an arc whose start angle alone varies is the numeric arc turned by it, so
a whole circle's seam closes. An `ArcBetweenPoints` whose `angle` varies is built
stably in its chord's frame (`_arc_between`), where Manim's unit arc put on its ends
loses every digit at small angles. Named differences: where that angle is 0, it is
Manim's line from start to end held in the arc's curves (collinear, handles at thirds;
Manim's line is one curve), so no value makes it not finite; its `radius` (a radius it
was not given) is `|end - start| / (2 |sin(angle / 2)|)`, which Manim reads from the
arc's centre. A given `radius` with ends that vary is refused (Manim raises where the
ends are too far apart for it, which an expression cannot be held to), but in
`TangentialArc`, whose tangent points never are; there, where the lines are parallel
(Manim raises), the arc is degenerate and finite. An `ArcPolygon` on an expression
path draws each arc's ends at its vertices, where Manim's land within rounding of
them, so its arcs join in one subpath. A path of several pieces (an `Annulus`) appends
each piece's own path, which carries where its seam closes.
"""

from __future__ import annotations

import functools
import itertools
import warnings

import numpy as np

from palladion import expr as X
from palladion.expr import Expr
from palladion.mobject import VGroup, VMobject
from palladion.mobject.manim_math import onto_ends, put_on_ends, rotation_matrix
from palladion.mobject.values import Vector, as_middle, as_point, in_plane
from palladion.mobject.vmobject import _interleave, straight
from palladion.paint.node import making
from palladion.theme.colors import BLACK, BLUE, RED, WHITE
from palladion.theme.constants import (DEFAULT_ARROW_TIP_LENGTH, DEFAULT_DOT_RADIUS, LEFT, ORIGIN, OUT, PI, RIGHT,
                                       SMALL_BUFF, TAU, UP)

from ._params import classified, refuse_varying
from ._space import (adjacent_pairs, angle_between, angle_of_vector, cartesian_to_spherical, line_intersection, norm,
                     perpendicular_bisector, rotate_vector, times, varies)


def _linspace(start, stop, num: int):
    """`np.linspace(start, stop, num)`; with an expression end, NumPy's arithmetic on it
    (`i · ((stop - start) / (num - 1)) + start`, the first value `start` and the last
    `stop` themselves)."""
    if not (varies(start) or varies(stop)):
        return np.linspace(start, stop, num)
    if num == 1:
        return [start]
    step = (stop - start) / (num - 1)
    return [start, *(i * step + start for i in range(1, num - 1)), stop]


def _choose(cond, if_true, if_false):
    """`where(cond, if_true, if_false)` per coordinate of two point arrays; a coordinate
    the two hold as one number, but for rounding, stays that number."""
    a, b = np.asarray(if_true, dtype=object), np.asarray(if_false, dtype=object)
    out = np.empty(np.broadcast_shapes(a.shape, b.shape), dtype=object)
    for i, (x, y) in enumerate(zip(np.broadcast_to(a, out.shape).flat, np.broadcast_to(b, out.shape).flat,
                                    strict=True)):
        out.flat[i] = x if (x is y or (not varies(x) and not varies(y) and abs(x - y) <= 1e-12)) else X.where(cond, x, y)
    return out.view(Vector)


def _arc_between(start, end, angle, n: int):
    """The control points of Manim's arc of `n` curves from `start` to `end` turning by
    `angle` (an expression), built stably: Manim builds the unit arc and puts its ends on
    the points, a scale by the chord's inverse that loses every digit where the angle is
    small. Here each point is `start + x · t + y · t⊥` (`t = end - start`), where `(x, y)`
    is the point's offset from the arc's start over the chord, in the chord's frame:
    `sin(jθ / 2n) / sin(θ / 2)` along the direction `jθ / 2n - θ / 2` for anchor `j`, and
    the handles `4/3 · tan(θ / 4n)` along the tangent, over the chord. These are exact as
    the angle goes to 0, where the arc is the line from start to end with its handles at
    thirds of each curve (Manim's line, held in the arc's curves), selected where the
    angle's half sine is 0."""
    if not (start[2] is end[2] or not (varies(start[2]) or varies(end[2])) and start[2] == end[2]):
        raise TypeError("an arc between points turning by an expression is built in the plane of the screen: give "
                        "its ends the same z")
    half = angle * 0.5
    S = np.sin(half)

    def anchor(j: int):
        if j == 0:
            return 0.0, 0.0
        if j == n:  # sin(θ / 2) over itself, along the chord
            return 1.0, 0.0
        a = angle * (j / (2 * n))
        r, b = np.sin(a) / S, a - half
        return r * np.cos(b), r * np.sin(b)

    def tangent(j: int):
        b = angle * (j / n) - half
        return np.cos(b), np.sin(b)

    f = 4 / 3 * np.tan(angle / (4 * n)) / (2 * S)
    arc, line = [], []
    for i in range(n):
        (x0, y0), (x1, y1), (u0, v0), (u1, v1) = anchor(i), anchor(i + 1), tangent(i), tangent(i + 1)
        arc += [(x0, y0), (x0 + f * u0, y0 + f * v0), (x1 - f * u1, y1 - f * v1), (x1, y1)]
        line += [((i + k / 3) / n, 0.0) for k in range(4)]
    rel = _choose(X.eq(S, 0.0), np.array(line), np.array(arc, dtype=object))
    t = Vector(end) - Vector(start)
    along, across = Vector([t[0], t[1], 0.0]), Vector([-t[1], t[0], 0.0])
    return np.array([list(Vector(start) + along * x + across * y) for x, y in rel], dtype=object).view(Vector)


def _unit_arc(start_angle, angle, num_components: int) -> tuple:
    """Manim's arc of the unit circle about the origin: its curves' anchors and handles."""
    angles = _linspace(start_angle, start_angle + angle, num_components)
    if isinstance(angles, np.ndarray):  # Manim's arithmetic
        anchors = np.array([np.cos(a) * RIGHT + np.sin(a) * UP for a in angles])
    else:  # the same on `Vector`s, which add no node for a factor of 0 or 1
        anchors = np.array([Vector(RIGHT) * np.cos(a) + Vector(UP) * np.sin(a) for a in angles],
                           dtype=object).view(Vector)
    # The tangent vectors are rotations of the anchors by a quarter turn.
    d_theta = angle / (num_components - 1.0)
    tangent_vectors = np.zeros(anchors.shape, dtype=anchors.dtype).view(type(anchors))
    tangent_vectors[:, 1] = anchors[:, 0]
    tangent_vectors[:, 0] = -anchors[:, 1]
    factor = 4 / 3 * np.tan(d_theta / 4)
    handles1 = anchors[:-1] + tangent_vectors[:-1] * factor
    handles2 = anchors[1:] - tangent_vectors[1:] * factor
    return anchors[:-1], handles1, handles2, anchors[1:]


_REAL = frozenset((int, float, np.float64))
_UNIT_ARCS: dict[tuple, np.ndarray] = {}  # by start angle, angle and number of components: `_arc_of_numbers`


def _arc_of_numbers(start_angle, angle, num_components: int, radius=1.0, centre=ORIGIN) -> np.ndarray:
    """The points of an `Arc` of numbers: the arc of the unit circle, which many shapes share, scaled about the origin
    and shifted."""
    given = start_angle, angle, num_components
    unit = _UNIT_ARCS.get(given)
    if unit is None:
        unit = _interleave(*_unit_arc(*given))
        if np.isfinite(unit).all():  # else each says what numpy says of it
            if len(_UNIT_ARCS) >= 1024:
                _UNIT_ARCS.clear()
            _UNIT_ARCS[given] = unit
    origin = np.asarray(ORIGIN, dtype=float)
    points = float(radius) * (unit - origin)
    points += origin
    return points + centre.astype(float)


def arc_between(start, end, angle, num_components: int) -> np.ndarray:
    """The points of `ArcBetweenPoints(start, end, angle, num_components=...)` of numbers, without the object."""
    points = straight(LEFT[None], RIGHT[None]) if angle == 0 else _arc_of_numbers(0, angle, num_components)
    if not len(points) or np.all(points[0] == points[-1]):
        return ArcBetweenPoints(start, end, angle, num_components=num_components).points  # which says that it can't be
    return put_on_ends(points, points[0], start, *onto_ends(points[0], points[-1], start, end))


class TipableVMobject(VMobject):
    """An open path that can carry a tip at either end (Manim's base of arcs and lines)."""

    @classified(expression=("tip_length",), passed=("tip_style",), inert=("normal_vector",))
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
        with making():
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
        if self.expression_points:  # a tip turned and moved by expressions is one too
            style.setdefault("expression_points", True)
        tip = tip_shape(length=tip_length, **style)
        if isinstance(bright := self.get_brightness(), Expr) or bright != 1:
            tip.set_brightness(bright)
        return tip

    @making()
    def position_tip(self, tip, at_start: bool = False):
        if at_start:
            anchor = self.get_start()
            handle = self.get_first_handle()
        else:
            handle = self.get_last_handle()
            anchor = self.get_end()
        angles = cartesian_to_spherical(in_plane(handle - anchor) if varies(handle) or varies(anchor)
                                        else handle - anchor)
        azimuth = angles[1] - PI - tip.tip_angle
        if varies(azimuth):  # Manim's turn about the tip's centre, as a matrix (rotate takes a number)
            c, s = np.cos(azimuth), np.sin(azimuth)
            tip.apply_matrix(np.array([[c, -s], [s, c]], dtype=object), about_point=tip.get_center())
        else:
            tip.rotate(azimuth)  # along the azimuth
        if not hasattr(self, "_init_positioning_axis"):
            axis = np.array([np.sin(angles[1]), -np.cos(angles[1]), 0])  # the tip's perpendicular
            vertical = -angles[2] + PI / 2
            if varies(vertical):
                raise TypeError("a tip on a path whose end leaves the plane of the screen by an expression "
                                "turns about an axis that varies, which has no linear form: keep the path's end "
                                "in the plane")
            if not varies(axis):
                tip.rotate(vertical, axis=axis)  # along the vertical, about that axis
            # else: the end is in the plane, so the turn is by 0 (Manim's leaves the points
            # within rounding of where they are)
            self._init_positioning_axis = axis
        tip.shift(anchor - tip.tip_point)
        return tip

    def reset_endpoints_based_on_tip(self, tip, at_start: bool):
        length = self.get_length()
        if not varies(length) and length == 0:  # a length that varies is taken as not 0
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
        return self._may_have("tip") and hasattr(self, "tip") and self.tip in self

    def has_start_tip(self) -> bool:
        return self._may_have("start_tip") and hasattr(self, "start_tip") and self.start_tip in self

    def _may_have(self, name: str) -> bool:
        """False only where `hasattr` would be, which costs more: a name missed is looked for among Manim's idioms."""
        cls = type(self)
        return (name in self.__dict__ or "_real" in self.__dict__ or hasattr(cls, name)
                or getattr(cls, "__getattr__", None) is not getattr(TipableVMobject, "__getattr__", None))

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
            with making():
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
        """The chord from the start to the end (an expression where it varies)."""
        start, end = self.get_start_and_end()
        if varies(start) or varies(end):
            return norm(start - end)
        return float(np.linalg.norm(start - end))


_QUARTER_TURN = rotation_matrix(TAU / 4, OUT)


class Arc(TipableVMobject):
    """A circular arc about `arc_center`, from the direction `start_angle` through `angle`, in
    radians, anticlockwise where positive.

        mark = P.Arc(radius=.5, start_angle=0, angle=v.value * P.DEGREES, arc_center=corner)

    Radius, both angles and the centre may follow a value, past half a turn too. It is drawn as
    `num_components - 1` cubic curves."""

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
        if self._made_of_numbers():
            return
        self._set_pre_positioned_points()
        self.scale(self.radius, about_point=ORIGIN)
        self.shift(self.arc_center)

    def _made_of_numbers(self) -> bool:
        """The three steps of `generate_points` in one where all is numbers, by the same arithmetic in the same order:
        the arc of the unit circle, which many shapes share, scaled about the origin and shifted. Where the radius or
        the centre follows a value, the steps that are numbers."""
        given = self.start_angle, self.angle, self.num_components
        centre = self.arc_center
        if (centre.shape != (3,) or type(given[0]) not in _REAL or type(given[1]) not in _REAL
                or type(given[2]) is not int or not self._is_new()
                or any([getattr(type(self), n) is not getattr(TipableVMobject, n) for n in ("scale", "shift")])
                or type(self)._set_pre_positioned_points is not Arc._set_pre_positioned_points):
            return False
        sized = type(self.radius) in _REAL
        if self._expression_path:
            self._set_points(_arc_of_numbers(*given, self.radius if sized else 1.0))
            if not sized:
                self.scale(self.radius, about_point=ORIGIN)
            self.shift(centre)
            return True
        if not sized or centre.dtype.kind not in "fi":
            return False
        self._set_points(_arc_of_numbers(*given, self.radius, centre))
        return True

    def _set_pre_positioned_points(self) -> None:
        if varies(self.start_angle) and not varies(self.angle):
            # The arc from 0 in numbers, turned by the start angle: the seam is the turn's,
            # so a whole circle still closes (an arc built from the expression angles would
            # end on a different expression from its start).
            start_angle, self.start_angle = self.start_angle, 0.0
            try:
                self._set_pre_positioned_points()
            finally:
                self.start_angle = start_angle
            c, s = np.cos(start_angle), np.sin(start_angle)
            self.apply_matrix(np.array([[c, -s], [s, c]], dtype=object), about_point=ORIGIN)
            return
        self.set_anchors_and_handles(*_unit_arc(self.start_angle, self.angle, self.num_components))

    def get_arc_center(self, warning: bool = True) -> np.ndarray:
        """The centre, from the normals at the first curve's two anchors."""
        a1, h1, h2, a2 = self.points[:4]
        if varies(a1) or varies(a2):
            # The anchors the same by identity: a single point. Otherwise the normals'
            # intersection as an expression, which is the first anchor where they are
            # parallel (a single point at that value, as Manim's first branch gives).
            pairs = list(zip(a1, a2, strict=True))
            if all(x is y or (not varies(x) and not varies(y) and x == y) for x, y in pairs):
                return np.copy(a1)
            n1, n2 = rotate_vector(h1 - a1, TAU / 4), rotate_vector(h2 - a2, TAU / 4)
            try:
                center = line_intersection(line1=(a1, a1 + n1), line2=(a2, a2 + n2))
            except ValueError:  # off the plane: Manim's ORIGIN, but where the anchors meet
                if warning:
                    warnings.warn("Can't find Arc center, using ORIGIN instead", stacklevel=1)
                self._failed_to_get_center = True
                center = np.array(ORIGIN, dtype=float)
            if any(not (varies(x) or varies(y)) and x != y for x, y in pairs):
                return center
            moving = [(x, y) for x, y in pairs if x is not y and (varies(x) or varies(y))]  # of numbers it is settled
            meet = functools.reduce(X.logical_and, [X.eq(x, y) for x, y in moving])
            return _choose(meet, a1, center)
        if np.all(a1 == a2):  # a single point
            return np.copy(a1)
        t1 = h1 - a1
        t2 = h2 - a2
        n1 = _QUARTER_TURN @ t1  # `rotate_vector`'s
        n2 = _QUARTER_TURN @ t2
        try:
            return line_intersection(line1=(a1, a1 + n1), line2=(a2, a2 + n2))
        except Exception:
            if warning:
                warnings.warn("Can't find Arc center, using ORIGIN instead", stacklevel=1)
            self._failed_to_get_center = True
            return np.array(ORIGIN)

    def move_arc_center_to(self, point):
        self.shift(as_point(point) - self.get_arc_center())
        return self

    def stop_angle(self) -> float:
        return angle_of_vector(self.points[-1] - self.get_arc_center()) % TAU


class ArcBetweenPoints(Arc):
    """An arc from `start` to `end` that turns by `angle`, anticlockwise where positive (from left
    to right a positive one hangs down, a negative one bows up), or of `radius`, whose sign picks
    the side. The ends and the angle may follow a value."""

    @classified(
        expression=("start", "end", "angle"),
        structural={"radius": "which side the arc bows to (the radius's sign) and whether it can join the points"},
    )
    def __init__(self, start, end, angle: float = TAU / 4, radius: float | None = None, **kwargs) -> None:
        start, end = as_point(start, "start"), as_point(end, "end")
        if varies(start) or varies(end):
            start, end = in_plane(start), in_plane(end)
        if radius is not None:
            if varies(start) or varies(end):
                refuse_varying(
                    type(self).__name__, f"{type(self).__name__} is given a `radius` and ends that vary: Manim raises "
                    "where the ends are more than twice the radius apart, and an expression cannot be held to that; "
                    "give an `angle` (it may vary) instead of the radius")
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
        if isinstance(angle, Expr):
            # Scene points: the translation the arc's centre installed is cleared first.
            self._T = (None, None, None)
            self._set_points(_arc_between(start, end, angle, self.num_components - 1))
        else:
            if angle == 0:
                self.set_points_as_corners(np.array([LEFT, RIGHT]))
            with making():
                self.put_start_and_end_on(start, end)
        if radius is None and self.expression_points:
            # The radius Manim reads from the arc's centre, in closed form (infinite at an angle of 0).
            chord = np.asarray(self.get_end() - self.get_start(), dtype=object)
            half = np.sqrt(chord[0] * chord[0] + chord[1] * chord[1] + chord[2] * chord[2]) / 2
            self.radius = half / abs(np.sin(X.lift(angle) / 2))
        elif radius is None:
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
        corner_angle = angle_between(unit_vector1, unit_vector2)
        if varies(corner_angle):  # parallel lines (Manim raises): the arc degenerate at the intersection's fallback
            half_tan = np.tan(corner_angle / 2)
            tangent_point_distance = X.where(X.eq(half_tan, 0.0), 0.0, radius / half_tan)
        else:
            tangent_point_distance = radius / np.tan(corner_angle / 2)
        # Manim's `d · u`, the vector first: the same products.
        tangent_point1 = intersection_point + times(unit_vector1, tangent_point_distance)
        tangent_point2 = intersection_point + times(unit_vector2, tangent_point_distance)
        cross_product = unit_vector1[0] * unit_vector2[1] - unit_vector1[1] * unit_vector2[0]
        if isinstance(cross_product, Expr):  # which way round, by `where`
            start_point = _choose(cross_product < 0, tangent_point1, tangent_point2)
            end_point = _choose(cross_product < 0, tangent_point2, tangent_point1)
        elif cross_product < 0:
            start_point, end_point = tangent_point1, tangent_point2
        else:
            start_point, end_point = tangent_point2, tangent_point1
        if varies(start_point) or varies(end_point):
            # ArcBetweenPoints' angle from the radius, which it takes only with ends that
            # are numbers: the tangent points are at most twice the radius apart, so the
            # square root is of a number that is not below 0 but by rounding (held at 0).
            r, sign = abs(radius), (-2 if radius < 0 else 2)
            halfdist = norm(as_point(start_point) - as_point(end_point)) / 2
            if r == 0:  # Manim's angle is 0 / 0 (its points not finite): a point at the tangent point,
                angle = halfdist * 0.0  # an angle of 0 that varies with the ends, so the arc keeps its curves
            else:
                arc_height = r - np.sqrt(np.maximum(r**2 - halfdist**2, 0.0))
                angle = np.arccos((r - arc_height) / r) * sign
            super().__init__(start=start_point, end=end_point, angle=angle, **kwargs)
            self.radius = r
            return
        super().__init__(start=start_point, end=end_point, radius=radius, **kwargs)


class CurvedArrow(ArcBetweenPoints):
    """An arc from `start_point` to `end_point` with a tip at the end. `angle=` is how far it turns, a
    quarter turn by default: from left to right a positive one hangs down, a negative one bows up."""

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
        self.width = np.sqrt(mobject.width**2 + mobject.length_over_dim(1)**2)
        return self.scale(buffer_factor)

    def point_at_angle(self, angle: float):
        proportion = angle / TAU
        proportion -= np.floor(proportion)
        return self.point_from_proportion(proportion)

    @staticmethod
    def from_three_points(p1, p2, p3, **kwargs) -> Circle:
        p1, p2, p3 = map(as_point, (p1, p2, p3))
        center = line_intersection(perpendicular_bisector([p1, p2]), perpendicular_bisector([p2, p3]))
        radius = float(np.linalg.norm(p1 - center))
        return Circle(radius=radius, **kwargs).shift(center)


class Dot(Circle):
    @classified(expression=("point", "radius"), inert=("stroke_width", "fill_opacity", "color"))
    def __init__(self, point=ORIGIN, radius: float = DEFAULT_DOT_RADIUS, stroke_width: float = 0,
                 fill_opacity: float = 1.0, color=None, **kwargs) -> None:
        if isinstance(point, (int, float, Expr)):
            as_middle(point, type(self).__name__)
        super().__init__(arc_center=point, radius=radius, stroke_width=stroke_width, fill_opacity=fill_opacity,
                         color=color, **kwargs)
        self._at_plot_point(point)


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
            w, h = rendered_label.width, rendered_label.length_over_dim(1)
            if varies(w) or varies(h):  # a label whose size varies: its half diagonal as an expression
                radius = buff + norm([w, h]) / 2
            else:
                radius = buff + float(np.linalg.norm([w, h]) / 2)
        super().__init__(radius=radius, **kwargs)
        rendered_label.move_to(self.get_center())
        self.add(rendered_label)


class Ellipse(Circle):
    @classified(expression=("width", "height"))
    def __init__(self, width: float = 2, height: float = 1, **kwargs) -> None:
        super().__init__(**kwargs)
        if not self._size_at_once(width, height):
            self.stretch_to_fit_width(width)
            self.stretch_to_fit_height(height)


class AnnularSector(Arc):
    @classified(
        expression=("inner_radius", "outer_radius", "angle", "start_angle"),
        inert=("fill_opacity", "stroke_width", "color"),
    )
    def __init__(self, inner_radius: float = 1, outer_radius: float = 2, angle: float = TAU / 4,
                 start_angle: float = 0, fill_opacity: float = 1, stroke_width: float = 0, color=None,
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
                 stroke_width: float = 0, color=None, mark_paths_closed: bool = False, **kwargs) -> None:
        self.mark_paths_closed = mark_paths_closed  # here for Manim's signature
        self.inner_radius = inner_radius
        self.outer_radius = outer_radius
        super().__init__(fill_opacity=fill_opacity, stroke_width=stroke_width, color=color, **kwargs)

    def generate_points(self) -> None:
        self.radius = self.outer_radius
        outer_circle = Circle(radius=self.outer_radius)
        inner_circle = Circle(radius=self.inner_radius)
        inner_circle.reverse_points()
        if self.expression_points:  # each circle's own path, which knows its seam closes
            self.append_vectorized_mobject(outer_circle)
            self.append_vectorized_mobject(inner_circle)
        else:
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
        for arc, (start, end) in zip(arcs, point_pairs, strict=True):
            points = arc.points
            if self.expression_points:
                # Manim's arcs end within rounding of their vertices, which its subpaths
                # read as one point; here each arc's ends are drawn at its vertices
                # themselves, so the arcs join in one subpath where a vertex is an expression.
                points = np.array(points, dtype=object)
                points[0], points[-1] = as_point(start), as_point(end)
                points = points.view(Vector)
            self._append_points(points)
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

"""Coordinate systems: `Axes` and `PolarPlane` on their common base (C3 AD12; V7, M1).

Ported from `manim/mobject/graphing/coordinate_systems.py` of Manim CE 0.20.1 (MIT: the
licences of 3Blue1Brown and of the Manim Community developers, MANIM-LICENSE.txt and
MANIM-LICENSE.community.txt beside this file; NOTICE.md), operation for operation:
`CoordinateSystem`'s conversions, labels and coordinates, `Axes` (each axis a
`NumberLine` shifted so the other crosses it at zero, or at the end of a range without
zero, then the whole centred on the middle of its ranges) and `PolarPlane` (axes for the
radius, with circles and rays behind them and labels around them).

**Structure.** The axes are a grouping owner (V3's `Owner` with `RIGID = False`): its
node holds its members' nodes and scopes their identities, and every edit passes to
the members, as Manim's `VGroup` passes it. So a conversion reads the axes where they
now are: `c2p` follows a shift, a turn or a scale of the axes.

**Values** (C3 AD3). A conversion of an expression is an expression:
`axes.c2p(tracker.value, 0)` is a point that follows the tracker, and `p2c` of a point
that varies with time gives coordinates that do, never numbers.

**Identity (Z4).** A keyed coordinate system keys what it makes by role under its
node: `x_axis` and `y_axis` (whose own parts are keyed from those keys, `number_line.py`),
a polar plane's rays `ray<i>`, circles `ring<i>` and azimuth labels `azimuth<i>`.

Graphs, areas and the rest of the plotting family are `graphing.py`'s (M2).
"""

from __future__ import annotations

import fractions as fr
import numbers

import numpy as np

from palladion import expr as X
from palladion.core import Group
from palladion.expr import Expr
from palladion.geometry.arc import Circle
from palladion.geometry.line import Arrow, Line
from palladion.mobject import Mobject, VGroup
from palladion.mobject.owner import Owner
from palladion.mobject.values import Vector, as_point, fold
from palladion.mobject.values import point as make_point
from palladion.theme.colors import BLUE_D, PURE_YELLOW
from palladion.theme.constants import (DEFAULT_MOBJECT_TO_EDGE_BUFFER, DEGREES, DL, DOWN, LEFT, MED_SMALL_BUFF, RIGHT,
                                       SMALL_BUFF, TAU, UP, UR)
from palladion.theme.default import current_theme

from ._values import contains_expr, difference, expr_batch, has_expr, merge_dicts_recursively, update_dict_recursively
from .functions import ParametricFunction
from .graphing import GraphMethods, plot_line_graph
from .number_line import NumberLine
from .scale import LinearBase, LogBase

def _bind_coordinates(coords: tuple, keywords: tuple) -> tuple:
    """`coords` with the keywords `x`, `y`, `z` bound as Python binds parameters: each
    names its axis; one given also by position, or one after a coordinate not given,
    is a TypeError."""
    names = ("x", "y", "z")
    given = {i: v for i, v in enumerate(keywords) if v is not None}
    if not given:
        return coords
    slots = list(coords) + [None] * (max(given) + 1 - len(coords))
    for i, v in given.items():
        if i < len(coords):
            raise TypeError(f"coords_to_point() got multiple values for argument '{names[i]}'")
        slots[i] = v
    missing = [names[i] for i, v in enumerate(slots) if v is None]
    if missing:
        raise TypeError(f"coords_to_point() is missing coordinate {', '.join(repr(m) for m in missing)}")
    return tuple(slots)


def _shift_onto_screen(mob, **kwargs):
    """Manim's `Mobject.shift_onto_screen`, against the current theme's frame.

    With numbers it is Manim's branch and arithmetic. Where the edge is an expression
    (a label of axes an expression moves) the branch is a value: past the margin by `d`,
    the shift is `minimum(0, max_val - d)` along the direction, which is what `to_edge`
    shifts by there and nothing short of it; so the label follows the axes while it is
    on screen and holds at the margin when they carry it past. The four directions are
    taken in Manim's order, each reading the label where the last left it."""
    theme = current_theme()
    space_lengths = [theme.frame_x_radius, theme.frame_y_radius]
    for vect in UP, DOWN, LEFT, RIGHT:
        dim = np.argmax(np.abs(vect))
        buff = kwargs.get("buff", DEFAULT_MOBJECT_TO_EDGE_BUFFER)
        max_val = space_lengths[dim] - buff
        edge_center = mob.get_edge_center(vect)
        dotted = fold(edge_center[dim] * vect[dim])
        if isinstance(dotted, Expr):
            step = X.minimum(0.0, max_val - dotted)
            mob.shift(make_point([step * c if c else 0.0 for c in vect]))
        elif dotted > max_val:
            mob.to_edge(vect, **kwargs)
    return mob


def _placed(mob, shift, *axes):
    """`mob.shift(shift)`, where the shift moves `axes` made bare (`NumberLine._dresses_late`)
    before their ticks and numbers are made. The admission of that order: a shift of three
    finite floats. Any other shift is taken after they are made, in Manim's order."""
    if not (isinstance(shift, np.ndarray) and shift.dtype == np.float64 and shift.shape == (3,)
            and bool(np.isfinite(shift).all())):
        for axis in axes:
            if isinstance(axis, NumberLine):
                axis._dress()
    mob.shift(shift)
    return mob


class CoordinateSystem(GraphMethods):
    """What every coordinate system has: conversions, its axes, labels and coordinates."""

    def __init__(self, x_range=None, y_range=None, x_length: float | None = None, y_length: float | None = None,
                 dimension: int = 2):
        self.dimension = dimension
        default_step = 1
        theme = current_theme()
        if x_range is None:
            x_range = [round(-theme.frame_x_radius), round(theme.frame_x_radius), default_step]
        elif len(x_range) == 2:
            x_range = [*x_range, default_step]
        if y_range is None:
            y_range = [round(-theme.frame_y_radius), round(theme.frame_y_radius), default_step]
        elif len(y_range) == 2:
            y_range = [*y_range, default_step]
        self.x_range = x_range
        self.y_range = y_range
        self.x_length = x_length
        self.y_length = y_length

    def _role_key(self, role: str) -> str | None:
        """A part's key under this system's node: its role, when the system is keyed."""
        return None if self.key is None else role

    def coords_to_point(self, *coords):
        raise NotImplementedError()

    def point_to_coords(self, point):
        raise NotImplementedError()

    def polar_to_point(self, radius: float, azimuth: float):
        return self.coords_to_point(radius * np.cos(azimuth), radius * np.sin(azimuth))

    def point_to_polar(self, point):
        x, y = self.point_to_coords(point)
        return np.sqrt(x**2 + y**2), np.arctan2(y, x)

    def c2p(self, *coords, **xyz):
        return self.coords_to_point(*coords, **xyz)

    def p2c(self, point):
        return self.point_to_coords(point)

    def pr2pt(self, radius: float, azimuth: float):
        return self.polar_to_point(radius, azimuth)

    def pt2pr(self, point):
        return self.point_to_polar(point)

    def get_axes(self) -> VGroup:
        raise NotImplementedError()

    def get_axis(self, index: int) -> NumberLine:
        return self.get_axes()[index]

    def get_origin(self):
        for axis in self.get_axes():
            if isinstance(axis.scaling, LogBase):
                raise ValueError("get_origin: the origin is where each coordinate is 0, and the number 0 has no place "
                                 "on a logarithmic axis (it is 10 to the power of minus infinity): name a point by "
                                 "coordinates the axis holds, as c2p(x, 1)")
        return self.coords_to_point(0, 0)

    def get_x_axis(self) -> NumberLine:
        return self.get_axis(0)

    def get_y_axis(self) -> NumberLine:
        return self.get_axis(1)

    def get_z_axis(self) -> NumberLine:
        return self.get_axis(2)

    def get_x_unit_size(self) -> float:
        return self.get_x_axis().get_unit_size()

    def get_y_unit_size(self) -> float:
        return self.get_y_axis().get_unit_size()

    def get_x_axis_label(self, label, edge=UR, direction=UR, buff: float = SMALL_BUFF, **kwargs):
        """The label of the x-axis (a `MathTex` of a string or number) beside its `edge`."""
        return self._get_axis_label(label, self.get_x_axis(), edge, direction, buff=buff, **kwargs)

    def get_y_axis_label(self, label, edge=UR, direction=UP * 0.5 + RIGHT, buff: float = SMALL_BUFF, **kwargs):
        return self._get_axis_label(label, self.get_y_axis(), edge, direction, buff=buff, **kwargs)

    def _get_axis_label(self, label, axis, edge, direction, buff: float = SMALL_BUFF):
        label_mobject = self.x_axis._create_label_tex(label)
        label_mobject.next_to(axis.get_edge_center(edge), direction=direction, buff=buff)
        _shift_onto_screen(label_mobject, buff=MED_SMALL_BUFF)
        return label_mobject

    def get_axis_labels(self):
        raise NotImplementedError()

    def add_coordinates(self, *axes_numbers, **kwargs):
        """Adds numbers to the axes (`None` for an axis's default ones, a list of values,
        or a dict of labels by value), as `self.coordinate_labels`."""
        self.coordinate_labels = VGroup()
        if not axes_numbers:
            axes_numbers = [None for _ in range(self.dimension)]
        for axis, values in zip(self.axes, axes_numbers, strict=False):
            if isinstance(values, dict):
                axis.add_labels(values, **kwargs)
                labels = axis.labels
            elif values is None and axis.scaling.custom_labels:
                tick_range = axis.get_tick_range()
                axis.add_labels(dict(zip(tick_range, axis._custom_labels(tick_range), strict=True)))
                labels = axis.labels
            else:
                axis.add_numbers(values, **kwargs)
                labels = axis.numbers
            self.coordinate_labels.add(labels)
        return self

    def __matmul__(self, coord):
        if isinstance(coord, Mobject):
            coord = coord.get_center()
        return self.coords_to_point(*coord)

    def __rmatmul__(self, point):
        return self.point_to_coords(point)

    @staticmethod
    def _origin_shift(axis_range) -> float:
        """Where an axis meets the others: at zero, or at the end of a range without it."""
        if axis_range[0] > 0:
            return axis_range[0]
        if axis_range[1] < 0:
            return axis_range[1]
        return 0


class Axes(Owner, CoordinateSystem):
    """Two number lines and the map between axis coordinates and the scene (Manim's `Axes`)."""

    RIGID = False

    def __init__(self, x_range=(-7, 7, 1), y_range=(-4, 4, 1), *, x_length: float | None = 12.0,
                 y_length: float | None = 6.0, tips: bool = True, axis_config: dict | None = None,
                 x_axis_config: dict | None = None, y_axis_config: dict | None = None, key: str | None = None):
        Owner.__init__(self, Group(key=key, type_name=type(self).__name__))
        CoordinateSystem.__init__(self, x_range, y_range, x_length, y_length)
        self.axis_config = {"include_tip": tips, "numbers_to_exclude": [0]}
        self.x_axis_config: dict = {}
        self.y_axis_config: dict = {"rotation": 90 * DEGREES, "label_direction": LEFT}
        self._update_default_configs((self.axis_config, self.x_axis_config, self.y_axis_config),
                                     (axis_config, x_axis_config, y_axis_config))
        self.x_axis_config = merge_dicts_recursively(self.axis_config, self.x_axis_config)
        self.y_axis_config = merge_dicts_recursively(self.axis_config, self.y_axis_config)
        # Excluding the origin tick removes the tick where the other axis crosses; on a
        # scaled axis zero is not that point, so its tick stays.
        for config in (self.x_axis_config, self.y_axis_config):
            config["exclude_origin_tick"] = (config.get("scaling") is None
                                             or isinstance(config.get("scaling"), LinearBase))
        self.x_axis = self._create_axis(self.x_range, self.x_axis_config, self.x_length, "x_axis")
        self.y_axis = self._create_axis(self.y_range, self.y_axis_config, self.y_length, "y_axis")
        self.axes = VGroup(self.x_axis, self.y_axis)
        self.add(*self.axes)
        lines_center_point = [axis.scaling.function((axis.x_range[1] + axis.x_range[0]) / 2) for axis in self.axes]
        _placed(self, -self.coords_to_point(*lines_center_point), *self.axes)
        # The axes made bare (`_create_axis`) are placed: their ticks and numbers are made
        # now, where they stand, so neither shift moved them (Manim makes them first and
        # shifts them twice with their axis; the points differ in their last bits).
        for axis in self.axes:
            if isinstance(axis, NumberLine):
                axis._dress()

    @staticmethod
    def _update_default_configs(default_configs, passed_configs) -> None:
        for default_config, passed_config in zip(default_configs, passed_configs, strict=False):
            if passed_config is not None:
                update_dict_recursively(default_config, passed_config)

    def _create_axis(self, range_terms, axis_config: dict, length, role: str) -> NumberLine:
        axis_config["length"] = length
        axis = NumberLine(range_terms, **{"key": self._role_key(role), **axis_config}, _bare=True)
        return _placed(axis, -axis.number_to_point(self._origin_shift([axis.x_min, axis.x_max])), axis)

    def coords_to_point(self, *coords, x=None, y=None, z=None):
        """The scene point of axis coordinates, wherever the axes now are: `c2p(x, y)`,
        also by keyword (AD12), or Manim's forms for many points (lists of coordinates
        by axis give a column per point, a list of points a row per point). An
        expression among the coordinates, or axes an expression moved, give points that
        follow it."""
        coords = _bind_coordinates(coords, (x, y, z))
        if contains_expr(coords) or self._moved_by_expr():
            return self._coords_to_point_expr(coords)
        coords = np.asarray(coords)
        origin = self.x_axis.number_to_point(self._origin_shift([self.x_axis.x_min, self.x_axis.x_max]))
        are_coordinates_transposed = False
        if coords.ndim == 3:
            coords = coords[0]
            if coords.shape[0] == 1:
                coords = coords[0]
            else:
                coords = coords.T
                are_coordinates_transposed = True
        elif coords.ndim == 2 and coords.shape[0] == 1:
            coords = coords[0]
        points = self.x_axis.number_to_point(coords[0])
        other_axes = self.axes.submobjects[1:]
        for axis, nums in zip(other_axes, coords[1:], strict=False):
            points += axis.number_to_point(nums) - origin
        if are_coordinates_transposed or points.ndim == 1:
            return points
        return points.T

    def _moved_by_expr(self) -> bool:
        """Whether an expression moved an end of any axis (the line or its tip alone)."""
        return any(has_expr(axis.get_start()) or has_expr(axis.get_end()) for axis in self.axes)

    def _held_map(self):
        """`coords_to_point` for many (x, y) numbers at once, the axes read once, where they
        are now: `points(xs, ys)` gives an (n, 3) array whose rows are `c2p(x, y)` bit for
        bit (the same IEEE operations in the same order, a row at a time). None where the
        conversion is not this class's two-axis one, or an expression moved an axis. Valid
        while the axes do not move (a plot's construction: `graphing.py` `_plot`)."""
        if (type(self).coords_to_point is not Axes.coords_to_point or len(self.axes) != 2
                or any(type(a).number_to_point is not NumberLine.number_to_point for a in self.axes)
                or self._moved_by_expr()):
            return None
        xa = self.x_axis
        origin = xa.number_to_point(self._origin_shift([xa.x_min, xa.x_max]))
        lines = [(a.get_start(), a.get_end(), a.scaling, a.x_range[0], a.x_range[1]) for a in self.axes]
        if any(type(v) is not np.ndarray or v.dtype != np.float64 for v in (origin, *(e for s in lines for e in s[:2]))):
            return None

        def on_line(nums: np.ndarray, line) -> np.ndarray:  # NumberLine.number_to_point, a row per number
            start, end, scaling, lo, hi = line
            if type(scaling) is LinearBase:
                inv = scaling.inverse_function(nums)
            else:  # a transcendental inverse is taken a number at a time, as a single conversion takes it
                inv = np.array([scaling.inverse_function(np.asarray(n)) for n in nums], dtype=np.float64)
            alphas = ((inv - lo) / (hi - lo))[:, None]
            return (1 - alphas) * start + alphas * end

        def points(xs, ys) -> np.ndarray:
            return on_line(np.asarray(xs, dtype=np.float64), lines[0]) + (
                on_line(np.asarray(ys, dtype=np.float64), lines[1]) - origin)

        return points

    def _coords_to_point_expr(self, coords):
        """`coords_to_point` with expressions: Manim's shapes, each point converted
        alone, so no component is coerced to a number."""
        arr = np.empty(len(coords), dtype=object)
        arr[:] = [c if isinstance(c, Expr) or np.ndim(c) == 0 else np.asarray(c, dtype=object) for c in coords]
        arr = np.array(arr.tolist(), dtype=object)
        transposed = False
        if arr.ndim == 3:
            arr = arr[0]
            if arr.shape[0] == 1:
                arr = arr[0]
            else:
                arr, transposed = arr.T, True
        elif arr.ndim == 2 and arr.shape[0] == 1:
            arr = arr[0]
        if arr.ndim == 1:
            return self._point_expr(arr)
        out = expr_batch([list(self._point_expr(arr[:, i])) for i in range(arr.shape[1])])
        return out if transposed else out.T

    def _point_expr(self, coords):
        origin = self.x_axis.number_to_point(self._origin_shift([self.x_axis.x_min, self.x_axis.x_max]))
        points = self.x_axis.number_to_point(coords[0])
        for axis, nums in zip(self.axes.submobjects[1:], coords[1:], strict=False):
            points = points + difference(axis.number_to_point(nums), origin)
        return points

    def point_to_coords(self, point):
        """The axis coordinates of a scene point (2 or 3 components), or a row of them for
        each of a list of points. A point holding an expression, or axes an expression
        moved, give coordinates as expressions (a `Vector` for one point)."""
        if contains_expr(point) or self._moved_by_expr():
            if np.ndim(point) == 2 and not isinstance(point, Vector):
                return expr_batch([list(self._coords_of(row)) for row in point])
            return self._coords_of(point)
        point = np.asarray(point, dtype=float)
        if point.ndim == 1:
            point = as_point(point)
        elif point.ndim == 2 and point.shape[1] == 2:  # points of two components, as one point may be
            point = np.column_stack([point, np.zeros(len(point))])
        result = np.asarray([axis.point_to_number(point) for axis in self.get_axes()])
        if point.ndim == 2:
            return result.T
        return result

    def _coords_of(self, point_):
        p = as_point(point_, "p2c")
        return make_point([axis.point_to_number(p) for axis in self.get_axes()])

    def get_axes(self) -> VGroup:
        return self.axes

    def get_axis_labels(self, x_label="x", y_label="y") -> VGroup:
        """The labels of both axes, at Manim's places (`get_x_axis_label`, `get_y_axis_label`)."""
        self.axis_labels = VGroup(self.get_x_axis_label(x_label), self.get_y_axis_label(y_label))
        return self.axis_labels

    def plot(self, fn, x_range=None, *, samples: int | None = None, key: str | None = None,
             use_vectorized: bool = False, colorscale=None, colorscale_axis: int = 1, **kwargs) -> ParametricFunction:
        """The graph of y = fn(x) over `x_range` (the axes' by default), where the axes are
        when it is made (as in Manim, a plot is not part of the axes): Manim's `plot`.
        `fn` is traced to a curve the engine samples, or, with `samples=n` or when it
        cannot be traced, sampled at build (`functions.py`)."""
        return self._plot(fn, x_range, use_vectorized=use_vectorized, colorscale=colorscale,
                          colorscale_axis=colorscale_axis, samples=samples, key=key, **kwargs)

    def plot_line_graph(self, x_values, y_values, z_values=None, line_color=PURE_YELLOW, add_vertex_dots: bool = True,
                        vertex_dot_radius: float | None = None, vertex_dot_style: dict | None = None, **kwargs):
        return plot_line_graph(self, x_values, y_values, z_values, line_color, add_vertex_dots, vertex_dot_radius,
                               vertex_dot_style, **kwargs)


class PolarPlane(Axes):
    """Axes for the radius, with circles and rays behind them (Manim's `PolarPlane`)."""

    _AZIMUTH_STEPS = {"PI radians": 20, "TAU radians": 20, "degrees": 36, "gradians": 40, None: 1}

    def __init__(self, radius_max: float | None = None, size: float | None = None, radius_step: float = 1,
                 azimuth_step: float | None = None, azimuth_units: str | None = "PI radians",
                 azimuth_compact_fraction: bool = True, azimuth_offset: float = 0, azimuth_direction: str = "CCW",
                 azimuth_label_buff: float = SMALL_BUFF, azimuth_label_font_size: float = 24,
                 radius_config: dict | None = None, background_line_style: dict | None = None,
                 faded_line_style: dict | None = None, faded_line_ratio: int = 1,
                 make_smooth_after_applying_functions: bool = True, **kwargs):
        if radius_max is None:
            radius_max = current_theme().frame_y_radius
        if azimuth_units in self._AZIMUTH_STEPS:
            self.azimuth_units = azimuth_units
        else:
            raise ValueError("Invalid azimuth units. Expected one of: PI radians, TAU radians, degrees, gradians or "
                             "None.")
        if azimuth_direction in ["CW", "CCW"]:
            self.azimuth_direction = azimuth_direction
        else:
            raise ValueError("Invalid azimuth units. Expected one of: CW, CCW.")
        self.radius_config = {"stroke_width": 2, "include_ticks": False, "include_tip": False,
                              "line_to_number_buff": SMALL_BUFF, "label_direction": DL, "font_size": 24}
        self.background_line_style = {"stroke_color": BLUE_D, "stroke_width": 2, "stroke_opacity": 1}
        self.azimuth_step = self._AZIMUTH_STEPS[azimuth_units] if azimuth_step is None else azimuth_step
        self._update_default_configs((self.radius_config, self.background_line_style),
                                     (radius_config, background_line_style))
        self.faded_line_style = faded_line_style
        self.faded_line_ratio = faded_line_ratio
        self.make_smooth_after_applying_functions = make_smooth_after_applying_functions
        self.azimuth_offset = azimuth_offset
        self.azimuth_label_buff = azimuth_label_buff
        self.azimuth_label_font_size = azimuth_label_font_size
        self.azimuth_compact_fraction = azimuth_compact_fraction
        super().__init__(x_range=np.array((-radius_max, radius_max, radius_step)),
                         y_range=np.array((-radius_max, radius_max, radius_step)), x_length=size, y_length=size,
                         axis_config=self.radius_config, **kwargs)
        self._init_background_lines()

    def _init_background_lines(self) -> None:
        if self.faded_line_style is None:
            style = dict(self.background_line_style)
            # Halve what is a number (the width and the opacity).
            for key in style:
                if isinstance(style[key], numbers.Number):
                    style[key] *= 0.5
            self.faded_line_style = style
        self.background_lines, self.faded_lines = self._get_lines()
        self.background_lines.set_style(**self.background_line_style)
        self.faded_lines.set_style(**self.faded_line_style)
        self.add_to_back(self.faded_lines, self.background_lines)

    def _get_lines(self) -> tuple[VGroup, VGroup]:
        center = self.get_origin()
        ratio_faded_lines = self.faded_line_ratio
        offset = self.azimuth_offset
        if ratio_faded_lines == 0:  # no faded lines
            ratio_faded_lines = 1
        rstep = (1 / ratio_faded_lines) * self.x_axis.x_range[2]
        astep = (1 / ratio_faded_lines) * (TAU * (1 / self.azimuth_step))
        rlines1, rlines2, alines1, alines2 = VGroup(), VGroup(), VGroup(), VGroup()
        rinput = np.arange(0, self.x_axis.x_range[1] + rstep, rstep)
        ainput = np.arange(0, TAU, astep)
        unit_vector = self.x_axis.get_unit_vector()[0]
        for k, x in enumerate(rinput):
            new_circle = Circle(radius=x * unit_vector, key=self._role_key(f"ring{k}"))
            if k % ratio_faded_lines == 0:
                alines1.add(new_circle)
            else:
                alines2.add(new_circle)
        line = Line(center, self.get_x_axis().get_end())
        for k, x in enumerate(ainput):
            new_line = line.copy()
            new_line.node.key = self._role_key(f"ray{k}")
            new_line.rotate(x + offset, about_point=center)
            if k % ratio_faded_lines == 0:
                rlines1.add(new_line)
            else:
                rlines2.add(new_line)
        return VGroup(*rlines1, *alines1), VGroup(*rlines2, *alines2)

    def get_axes(self) -> VGroup:
        return self.axes

    def get_vector(self, coords, **kwargs) -> Arrow:
        kwargs["buff"] = 0
        return Arrow(self.coords_to_point(0, 0), self.coords_to_point(*coords), **kwargs)

    def prepare_for_nonlinear_transform(self, num_inserted_curves: int = 50) -> PolarPlane:
        """Gives each path of the plane at least `num_inserted_curves` curves. A typeset
        label is left as it is: its outlines are the typesetter's, and inserted curves
        change no shape."""
        for mob in self.family_members_with_points():
            if not hasattr(mob, "get_num_curves"):
                continue
            num_curves = mob.get_num_curves()
            if num_inserted_curves > num_curves:
                mob.insert_n_curves(num_inserted_curves - num_curves)
        return self

    def get_coordinate_labels(self, r_values=None, a_values=None, **kwargs) -> VGroup:
        """The radius numbers (added to the radius axis) and the azimuth labels around
        the plane, in the plane's units."""
        if r_values is None:
            r_values = [r for r in self.get_x_axis().get_tick_range() if r >= 0]
        if a_values is None:
            a_values = np.arange(0, 1, 1 / self.azimuth_step)
        r_mobs = self.get_x_axis().add_numbers(r_values)
        if self.azimuth_direction == "CCW":
            d = 1
        elif self.azimuth_direction == "CW":
            d = -1
        else:
            raise ValueError("Invalid azimuth direction. Expected one of: CW, CCW")
        right = self.get_right()[0]
        a_points = [{"label": i, "point": np.array([right * np.cos(d * (i * TAU) + self.azimuth_offset),
                                                    right * np.sin(d * (i * TAU) + self.azimuth_offset), 0])}
                    for i in a_values]
        from palladion.tex import MathTex

        a_tex = []
        for n, i in enumerate(a_points):
            key = self._role_key(f"azimuth{self._azimuth_made + n}")
            if self.azimuth_units in ("PI radians", "TAU radians"):
                label = self.get_radian_label(i["label"], font_size=self.azimuth_label_font_size, key=key)
            elif self.azimuth_units == "degrees":
                label = MathTex(f"{360 * i['label']:g}" + r"^{\circ}", font_size=self.azimuth_label_font_size,
                                key=key)
            elif self.azimuth_units == "gradians":
                label = MathTex(f"{400 * i['label']:g}" + r"^{g}", font_size=self.azimuth_label_font_size, key=key)
            else:
                label = MathTex(f"{i['label']:g}", font_size=self.azimuth_label_font_size, key=key)
            a_tex.append(label.next_to(i["point"], direction=i["point"], aligned_edge=i["point"],
                                       buff=self.azimuth_label_buff))
        self._azimuth_made += len(a_points)
        a_mobs = VGroup(*a_tex)
        self.coordinate_labels = VGroup(r_mobs, a_mobs)
        return self.coordinate_labels

    _azimuth_made = 0

    def add_coordinates(self, r_values=None, a_values=None) -> PolarPlane:
        self.add(self.get_coordinate_labels(r_values, a_values))
        return self

    def get_radian_label(self, number: float, font_size: float = 24, **kwargs):
        """The azimuth `number` (a fraction of a turn) as a fraction of π or τ."""
        from palladion.tex import MathTex

        constant_label = {"PI radians": r"\pi", "TAU radians": r"\tau"}[self.azimuth_units]
        division = number * {"PI radians": 2, "TAU radians": 1}[self.azimuth_units]
        frac = fr.Fraction(division).limit_denominator(max_denominator=100)
        if frac.numerator == 0 & frac.denominator == 0:  # Manim's test, as written: the numerator is 0
            string = r"0"
        elif frac.numerator == 1 and frac.denominator == 1:
            string = constant_label
        elif frac.numerator == 1:
            if self.azimuth_compact_fraction:
                string = r"\tfrac{" + constant_label + r"}{" + str(frac.denominator) + "}"
            else:
                string = r"\tfrac{1}{" + str(frac.denominator) + "}" + constant_label
        elif frac.denominator == 1:
            string = str(frac.numerator) + constant_label
        elif self.azimuth_compact_fraction:
            string = r"\tfrac{" + str(frac.numerator) + constant_label + r"}{" + str(frac.denominator) + r"}"
        else:
            string = r"\tfrac{" + str(frac.numerator) + r"}{" + str(frac.denominator) + r"}" + constant_label
        return MathTex(string, font_size=font_size, **kwargs)


__all__ = ["Axes", "PolarPlane"]

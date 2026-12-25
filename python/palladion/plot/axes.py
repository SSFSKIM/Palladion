"""Coordinate systems: `Axes` and `PolarPlane` on their common base (C3 AD12; V7, M1).

Ported from `manim/mobject/graphing/coordinate_systems.py` of Manim CE 0.20.1 (MIT: the
licences of 3Blue1Brown and of the Manim Community developers, MANIM-LICENSE.txt and
MANIM-LICENSE.community.txt beside this file; NOTICE.md), operation for operation:
`CoordinateSystem`'s conversions, labels and coordinates, `Axes` (each axis a
`NumberLine` shifted so the other crosses it at zero, or at the end of a range without
zero, or where `cross_at=` says, then the whole centred on the middle of its ranges)
and `PolarPlane` (axes for the radius, with circles and rays behind them and labels
around them).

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
from collections.abc import Mapping
from types import MappingProxyType

import numpy as np

from palladion import expr as X
from palladion.core import Group
from palladion.expr import Expr
from palladion.geometry.arc import Circle
from palladion.geometry.line import Arrow, Line
from palladion.mobject import Mobject, VGroup, plain_reads
from palladion.mobject.in_frame import keeping, keeps_with_it
from palladion.mobject.owner import Owner
from palladion.mobject.values import Vector, as_point, fold
from palladion.mobject.values import point as make_point
from palladion.theme.colors import BLUE, BLUE_D, PURE_YELLOW
from palladion.theme.constants import (DEFAULT_MOBJECT_TO_EDGE_BUFFER, DEGREES, DL, DOWN, LEFT, MED_SMALL_BUFF, RIGHT,
                                       SMALL_BUFF, TAU, UP, UR)
from palladion.theme.default import current_theme

from . import _fit
from ._ranges import BarRange
from ._values import contains_expr, difference, expr_batch, has_expr, merge_dicts_recursively, update_dict_recursively
from .bars import Bars
from .functions import ParametricFunction
from .graphing import GraphMethods, plot_line_graph
from .live_range import LiveRange
from .number_line import NumberLine
from .scale import LinearBase, LogBase

# Manim's defaults, each an object of its own: one that arrives is a default left alone.
_X_RANGE, _Y_RANGE, _X_LENGTH, _Y_LENGTH = tuple([-7, 7, 1]), tuple([-4, 4, 1]), float("12"), float("6")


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


@keeps_with_it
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
        self._refuse_late("get_axis_labels", 'names=("x", "y")')
        label_mobject = self.x_axis._create_label_tex(label)
        label_mobject.next_to(axis.get_edge_center(edge), direction=direction, buff=buff)
        _shift_onto_screen(label_mobject, buff=MED_SMALL_BUFF)
        return label_mobject

    def get_axis_labels(self):
        raise NotImplementedError()

    _fitted = False  # made `within=` an area
    _UNITS = "", ""  # written after the numbers of each axis

    def _refuse_late(self, what: str, form: str) -> None:
        if self._fitted:
            raise ValueError(f"{what}: these axes were sized to their area with the labels they were made with, and "
                             f"have no room for more: ask for them there, {type(self).__name__}(within=..., {form})")

    def add_coordinates(self, *axes_numbers, **kwargs):
        """Adds numbers to the axes (`None` for an axis's default ones, a list of values,
        or a dict of labels by value), as `self.coordinate_labels`."""
        self._refuse_late("add_coordinates", "numbers=True")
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


@keeps_with_it
class Axes(Owner, CoordinateSystem):
    """Two number lines and the map between axis coordinates and the scene (Manim's `Axes`).

    Beyond Manim, axes can take their size from an area of the frame, and their labels in
    the constructor:

        page = P.Grid(width=13.2, height=7, columns=(5.4, "1fr"), areas=["math plot"])
        ax = P.Axes(x_range=(0, 1), y_range=P.data_range(grams, zero=True),
                    within=page.area("plot"), names=("year", "grams"), numbers=True)

    - `within=area` makes the axes as large as the area holds with their tips, ticks,
      numbers and names, in place of `x_length` and `y_length`. The lines run on a little
      past the ranges to carry the tips, so the last number shows. What needs room is asked
      for here: such axes refuse `add_coordinates` and `get_axis_labels`.
    - `equal_units=True`, with `within=`, draws one unit of x as long as one of y: a throw's
      path in metres, a circle, a slope that must look as steep as it is. The axis with room
      to spare is drawn shorter.
    - `names=("year", "grams")` names the axes: words, a string with a `$` for TeX, an
      object, or None. The names are members, `ax.x_name` and `ax.y_name`.
    - `numbers=True` numbers both axes; `numbers=(xs, ys)` says it for each: True, False,
      the values to number, or labels by value, `{1: "1 year", 2: "2 years"}`. They are
      `ax.x_axis.numbers` (labels by value: `ax.x_axis.labels`). `axis_config` still styles
      them: `font_size`, `label_direction`, `decimal_number_config={"color": ...}`. A label by
      value may also be an object, `{1: P.Text("1 year", color=P.BLUE)}`, drawn as it is.
      The number where the axes cross, left out by `True`, shows where it is listed,
      `numbers=([-1, 0, 1], True)`: beside the other axis's line, once where both ask for it.
      `decimal_number_config={"include_background_rectangle": True}` backs each number, over a
      curve too once the axes are over it, `ax.set_z_index(1)`.
    - `numbers=(lambda v: f"{100 * v:g}%", True)` writes each number the axis shows; the axis
      still chooses which.
    - `font="fonts/Recoleta.otf"`, as `P.Text` takes it, sets the names and the numbers in one face.
      Without it the names have the theme's and the numbers an equation's, or the theme's `number_font`.

    Each axis crosses the other at 0, or at the end nearest 0 of a range without it.
    `cross_at=(x, y)` says otherwise: the x where the vertical axis stands and the y where the
    horizontal one lies, each a value, `"low"` or `"high"` for an end of the range, or None.
    `cross_at=("low", None)` keeps the vertical axis at the left of a range that runs a little
    below 0. Numbers, names and `c2p` follow, and areas and bars still start from 0. With a
    `bar_range` across, the vertical axis stands at the left, clear of the first bar, and where
    bars go below 0 the horizontal one lies along the bottom and a line (`ax.zero_line`) marks 0.

    `P.aligned_axes` makes several plots whose edges line up.

    Either range can be a `LiveRange` of declared (low, high) pairs. The axes
    keep their first crossing and lengths while the values, ticks, marks and
    numbers follow the moving window. Give a traceable function to `plot`. Bars need fixed ranges.

    With `within=` or `numbers=`, a range of two numbers, or `data_range`'s, has its step
    chosen: round, and with numbers that keep apart at the size they are drawn. A step given
    as a third number is kept, and refused where it makes numbers touch each other or a name.

    `ax.c2p(x, y)` is the one map from the data to the frame, for numbers and for values
    that move, in any expression: `(1 - u) * ax.c2p(t, f) + u * line.n2p(f)` flies a mark
    from the plot to a number line."""

    x_name = y_name = None  # the objects `names=` made
    _room = None

    RIGID = False
    # Manim's Axes is a VGroup (`class Axes(VGroup, CoordinateSystem)`, coordinate_systems.py
    # of 0.20.1), and so is every coordinate system built on it: a VGroup holds one.
    _VECTOR = True

    def __init__(self, x_range=_X_RANGE, y_range=_Y_RANGE, *, x_length: float | None = _X_LENGTH,
                 y_length: float | None = _Y_LENGTH, tips: bool = True, axis_config: dict | None = None,
                 x_axis_config: dict | None = None, y_axis_config: dict | None = None, key: str | None = None,
                 within=None, names=None, numbers=None, equal_units: bool = False, cross_at=None, font=None,
                 _share=None):
        Owner.__init__(self, Group(key=key, type_name=type(self).__name__))
        views = [r if isinstance(r, LiveRange) else None for r in (x_range, y_range)]
        x_range, y_range = (v.stops[0] if v else r for v, r in zip(views, (x_range, y_range)))
        fit = None
        CoordinateSystem.__init__(self, x_range, y_range, x_length, y_length)
        self.axis_config = {"include_tip": tips, "numbers_to_exclude": [0], **({} if font is None else {"font": font})}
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
        if any(views):
            if type(self) is not Axes:
                raise ValueError(f"{type(self).__name__}: LiveRange is for linear Axes, not a plane; give fixed ranges")
            if equal_units:
                raise ValueError("Axes: equal_units cannot hold as a LiveRange changes scale. Leave out equal_units")
            for config in (self.x_axis_config, self.y_axis_config):
                LiveRange._check(config.get("scaling"))
        if isinstance(x_range, BarRange):
            self._trimmed, self._bar_places, self._bar_sets = x_range.trim, x_range.places, x_range.sets
        if isinstance(numbers, (tuple, list)) and numbers and isinstance(numbers[0], Mapping):
            self._labelled = {text: float(v) for v, text in numbers[0].items() if isinstance(text, str)}
        cross = self._settle_cross(cross_at, (x_range, y_range), (axis_config, x_axis_config, y_axis_config))
        if (within is not None or names is not None or numbers is not None or equal_units or any(views)
                or cross != (None, None)):
            fit = self._settle_fit(within, names, numbers, (x_range, y_range), (axis_config, x_axis_config, y_axis_config),
                                   equal_units, views, cross, _share)
            if _share is not None and _share.measuring:
                return
        self.x_axis = self._create_axis(self.x_range, self.x_axis_config, self.x_length, "x_axis")
        self.y_axis = self._create_axis(self.y_range, self.y_axis_config, self.y_length, "y_axis")
        self.axes = VGroup(self.x_axis, self.y_axis)
        self.add(*self.axes)
        lines_center_point = [axis.scaling.function((axis.x_range[1] + axis.x_range[0]) / 2) for axis in self.axes]
        self.shift(-self.coords_to_point(*lines_center_point))
        if fit is not None:
            self._finish_fit(fit, within is not None)
        if within is not None:  # the area, and where the axes' ends were in it, for what else goes in it
            self._room = within, self._corners()
        ground = (isinstance(x_range, BarRange) and self.y_axis.x_min < 0 < self.y_axis.x_max
                  and self._cross[1] not in (None, 0))
        if any(views):
            self._live_ranges = self._fitted = True
            for name, line, view, plan in zip("xy", self.axes, views, fit.plans):
                if view:
                    line._follow(plan, fit)
                    setattr(self, f"{name}_range", line.x_range)

        if ground:
            x = self.x_axis
            self.zero_line = Line(self.c2p(x.x_min, 0), self.c2p(x.x_max, 0), color=x.get_color(),
                                  stroke_width=x.get_stroke_width(), key=self._role_key("zero_line"))
            self.add(self.zero_line)

    def _corners(self) -> np.ndarray:
        """Where the ends of the x axis and the far end of the y axis are drawn, plays aside."""
        with plain_reads.Off():
            return np.array([p[:2] for p in (self.x_axis.get_start(), self.x_axis.get_end(), self.y_axis.get_end())],
                            dtype=float)

    _live_ranges = False
    _trimmed = 0.0  # what a `bar_range` left out (`Bars._in_range`)
    _bar_sets: tuple = ()  # the places and the spacing of each set of bars it was given (`bars._spacing`)
    _bar_places: dict[str, float] | None = None  # where the bar of each name stands (`bars._places_of`)
    _labelled: Mapping[str, float] = MappingProxyType({})  # the labels by value of the x axis, as given
    _cross = None, None  # the value of each axis the other crosses at, where it is not `_origin_shift`'s
    _CROSSES = True  # takes `cross_at=`

    def _settle_cross(self, cross_at, ranges, configs) -> tuple:
        """`cross_at=` for each axis, with the low end where it is not given for a range of bars."""
        name = type(self).__name__
        if cross_at is not None and not self._CROSSES:
            raise TypeError(f"{name}(cross_at=...): the lines of a plane cross at its origin; cross_at= is for Axes")
        if cross_at is None:
            cross_at = None, None
        elif not isinstance(cross_at, (tuple, list)) or len(cross_at) != 2:
            raise TypeError(f"{name}: cross_at={cross_at!r} is not (x, y), the x where the vertical axis stands and the y "
                            'where the horizontal one lies: write cross_at=("low", None)')
        cross = tuple(cross_at)
        if self._CROSSES and isinstance(ranges[0], BarRange):
            # Bars below 0 would cover the numbers of an axis lying at 0: it lies along the bottom
            # then, and a line marks 0 (or along the top, where there is nothing above 0).
            low, high = self.y_range[:2]
            level = None if not low < 0 else "low" if high > 0 else "high"
            cross = tuple(own if at is None else at for at, own in zip(cross, ("low", level)))
        # An axis at the far end has its labels outside the plot, unless told where to put them.
        for at, config, own, outside in zip(cross[::-1], (self.x_axis_config, self.y_axis_config), configs[1:], (UP, RIGHT)):
            if isinstance(at, str) and at == "high" and not any(c and "label_direction" in c for c in (own, configs[0])):
                config["label_direction"] = outside
        return cross

    def _crosses_at(self, i: int, axis) -> float:
        """The value of axis `i` that the other axis stands at."""
        at = self._cross[i]
        return self._origin_shift([axis.x_min, axis.x_max]) if at is None else at

    def _settle_fit(self, within, names, numbers_, ranges, configs, equal: bool = False, views=(None, None),
                    cross=(None, None), share=None) -> _fit.AxesFit:
        """Has the fit (`_fit.py`) settle the ranges, lengths and labels, and gives them to
        the parts about to be made."""
        given = [r is not None and r is not default for r, default in zip(ranges, (_X_RANGE, _Y_RANGE))]
        if within is not None:  # a range left alone has no step the author chose
            ranges = [r if g else own[:2] for r, g, own in zip(ranges, given, (self.x_range, self.y_range))]
            lengths = [None if v is default else v for v, default in ((self.x_length, _X_LENGTH),
                                                                      (self.y_length, _Y_LENGTH))]
            for config in (self.x_axis_config, self.y_axis_config):
                config.setdefault("tip_width", _fit.TIP)
                config.setdefault("tip_height", _fit.TIP)
        else:
            ranges = [r if g else own for r, g, own in zip(ranges, given, (self.x_range, self.y_range))]
            lengths = [self.x_length, self.y_length]
        # Manim leaves the number 0 out of both axes; a fit leaves out the one a line covers.
        excluded = [next((c["numbers_to_exclude"] for c in (own, configs[0]) if c and "numbers_to_exclude" in c), ())
                    for own in configs[1:]]
        fit = _fit.of_axes(f"{type(self).__name__}(within=...)" if within is not None else type(self).__name__,
                           ranges, lengths, (self.x_axis_config, self.y_axis_config), excluded, within, names, numbers_, self._UNITS,
                           equal, views, cross, *(() if share is None else (share.places, share.least)))
        self._cross = tuple(p.cross for p in fit.plans)
        if share is not None:
            share.plans = fit.plans
        for plan, name, view in zip(fit.plans, "xy", views):
            if within is not None or plan.numbers is not False or view or cross != (None, None):
                setattr(self, f"{name}_range", plan.terms)
                setattr(self, f"{name}_axis_config", {**getattr(self, f"{name}_axis_config"), "_plan": plan})
            if within is not None:
                setattr(self, f"{name}_length", plan.length)
        return fit

    def _finish_fit(self, fit: _fit.AxesFit, within: bool) -> None:
        """Adds the names, and puts axes made for an area in their place there."""
        crossing = self.x_axis.number_to_point(self._crosses_at(0, self.x_axis))
        for i, (axis, name) in enumerate(zip("xy", fit.names)):
            if name is not None:
                if name.key is None:
                    name.node.key = self._role_key(f"{axis}_name")
                name.move_to(crossing + fit.name_center(i))
                setattr(self, f"{axis}_name", name)
                self.add(name)
        made = [m for a in self.axes for m in (getattr(a, "numbers", None), getattr(a, "labels", None)) if m is not None]
        if made:
            self.coordinate_labels = VGroup(*made)
        for config in (self.x_axis_config, self.y_axis_config):
            config.pop("_plan", None)
        if within:
            self.shift(fit.corner() - crossing)
            self._fitted = True
            for axis in self.axes:
                axis._fitted = "Axes(within=..., numbers=True), or numbers=(xs, ys) with the values or labels of each axis"

    @staticmethod
    def _update_default_configs(default_configs, passed_configs) -> None:
        for default_config, passed_config in zip(default_configs, passed_configs, strict=False):
            if passed_config is not None:
                update_dict_recursively(default_config, passed_config)

    def _create_axis(self, range_terms, axis_config: dict, length, role: str) -> NumberLine:
        axis_config["length"] = length
        axis = NumberLine(range_terms, **{"key": self._role_key(role), **axis_config})
        axis.shift(-axis.number_to_point(self._crosses_at("xy".index(role[0]), axis)))
        return axis

    def coords_to_point(self, *coords, x=None, y=None, z=None):
        """The scene point of axis coordinates, wherever the axes now are: `c2p(x, y)`,
        also by keyword (AD12), or Manim's forms for many points (lists of coordinates
        by axis give a column per point, a list of points a row per point). An
        expression among the coordinates, or axes an expression moved, give points that
        follow it."""
        coords = _bind_coordinates(coords, (x, y, z))
        ends = None if self._live_ranges else {id(a): a._ends_of_numbers() for a in self.axes if isinstance(a, NumberLine)}
        still = ends is not None and len(ends) == len(self.axes) and None not in ends.values()
        if contains_expr(coords) or not still and self._moved_by_expr():
            return self._coords_to_point_expr(coords)

        def on(axis, number):
            if still and (between := ends.get(id(axis))) is not None:
                return axis._point_between(number, *between)
            return axis.number_to_point(number)

        coords = np.asarray(coords)
        origin = on(self.x_axis, self._crosses_at(0, self.x_axis))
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
        points = on(self.x_axis, coords[0])
        other_axes = self.axes.submobjects[1:]
        for axis, nums in zip(other_axes, coords[1:], strict=False):
            points += on(axis, nums) - origin
        if are_coordinates_transposed or points.ndim == 1:
            return points
        return points.T

    def _moved_by_expr(self) -> bool:
        """Whether an expression moved an end of any axis (the line or its tip alone)."""
        return self._live_ranges or any(has_expr(axis.get_start()) or has_expr(axis.get_end()) for axis in self.axes)

    def _held_map(self):
        """`coords_to_point` for many (x, y) numbers at once, the axes read once, where they
        are now: `points(xs, ys)` gives an (n, 3) array whose rows are `c2p(x, y)` bit for
        bit (the same IEEE operations in the same order, a row at a time), and with a mask of rows
        `traced`, there `c2p(x, y)` of a y that was a constant expression, on a linear axis. None where the
        conversion is not this class's two-axis one, or an expression moved an axis. Valid
        while the axes do not move (a plot's construction: `graphing.py` `_plot`)."""
        if (type(self).coords_to_point is not Axes.coords_to_point or len(self.axes) != 2
                or any(type(a).number_to_point is not NumberLine.number_to_point for a in self.axes)
                or self._moved_by_expr()):
            return None
        xa = self.x_axis
        origin = xa.number_to_point(self._crosses_at(0, xa))
        lines = [(a.get_start(), a.get_end(), a.scaling, a.x_range[0], a.x_range[1] - a.x_range[0] + a._over)
                 for a in self.axes]
        if any(type(v) is not np.ndarray or v.dtype != np.float64 for v in (origin, *(e for s in lines for e in s[:2]))):
            return None

        def on_line(nums: np.ndarray, line) -> np.ndarray:  # NumberLine.number_to_point, a row per number
            start, end, scaling, lo, size = line
            if type(scaling) is LinearBase:
                inv = scaling.inverse_function(nums)
            else:  # a transcendental inverse is taken a number at a time, as a single conversion takes it
                inv = np.array([scaling.inverse_function(np.asarray(n)) for n in nums], dtype=np.float64)
            alphas = ((inv - lo) / size)[:, None]
            return (1 - alphas) * start + alphas * end

        def points(xs, ys, traced=None) -> np.ndarray:
            up = on_line(np.asarray(ys, dtype=np.float64), lines[1])
            if traced is not None:  # `interpolate` of an expression goes along the line from its start
                start, end, scaling, lo, size = lines[1]
                alphas = (scaling.inverse_function(np.asarray(ys, dtype=np.float64)[traced]) - lo) / size
                up[traced] = start + alphas[:, None] * (end - start)
            return on_line(np.asarray(xs, dtype=np.float64), lines[0]) + (up - origin)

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
        x = self.x_axis
        origin = (x._live_crossing() if x._range_view is not None
                  else x.number_to_point(self._crosses_at(0, x)))
        points = x.number_to_point(coords[0])
        opacity = getattr(points, "_plot_opacity", 1.)
        for axis, nums in zip(self.axes.submobjects[1:], coords[1:], strict=False):
            q = axis.number_to_point(nums)
            opacity *= getattr(q, "_plot_opacity", 1.)
            points = points + difference(q, origin)
        if isinstance(opacity, Expr):
            points._plot_opacity = opacity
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
        """The points of two lists joined by straight lines: a `VDict` with `"line_graph"` and, unless
        `add_vertex_dots=False`, `"vertex_dots"`."""
        return self._drew(plot_line_graph(self, x_values, y_values, z_values, line_color, add_vertex_dots,
                                          vertex_dot_radius, vertex_dot_style, **kwargs))

    def plot_bars(self, values, at=None, *, width: float = .85, color=BLUE, fill_opacity: float = 1.,
                  stroke_width: float = 0., stroke_color=None, baseline: float | None = None,
                  key: str | None = None) -> Bars:
        """Bars on these axes, one for each value (a `Bars`: `bars[3]`, `bars.select(...)`).

            chances = {k: math.comb(10, k) / 2**10 for k in range(11)}
            ax = P.Axes(x_range=P.bar_range(chances), y_range=P.data_range(chances, zero=True),
                        within=page.area("plot"), numbers=True)
            bars = ax.plot_bars(chances)

        - `values` is a dict, `{3: .2}` by place or `{"red": 5}` by name; a list, with the places
          in `at` (0, 1, 2, ... without it); or a function with `at=range(11)`. A value may be an
          expression of trackers, and its bar follows it.
        - `width` is a bar's share of the distance between two (the least distance, where they are
          uneven). Bins of a histogram: their centres, and `width=1`.
        - `color` is one colour, a function of the key, a dict by key, or a list for a gradient.
        - The bars stand on 0; `baseline=` says otherwise.

        Give the axes `x_range=P.bar_range(values)`, which has room for the whole first and last
        bar. Bars given by name stand over their names there, in whatever order the dict has them,
        and a name the axes were not made with is refused. Bars finer than their gaps can show are
        drawn as one outline."""
        return self._drew(Bars(self, values, at, width=width, color=color, fill_opacity=fill_opacity,
                               stroke_width=stroke_width, stroke_color=stroke_color, baseline=baseline, key=key))


@keeps_with_it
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
        for name in ("within", "names", "numbers"):
            if kwargs.get(name) is not None:
                raise TypeError(f"PolarPlane({name}=...): a polar plane takes size= and add_coordinates(); {name}= is "
                                "for Axes and NumberPlane")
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

    @keeping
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

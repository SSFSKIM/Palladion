"""`ThreeDAxes`: three axes in space, their ticks, names and numbers, and the map between their coordinates and the
scene (C5). Manim's name, ranges and lengths; the lines are round rods, and words always face the camera."""

from __future__ import annotations

import math

import numpy as np

from palladion import expr as X
from palladion.core import Group
from palladion.expr import call_site
from palladion.mobject import Mobject
from palladion.mobject.frame import Hull, add, mul
from palladion.mobject.owner import Owner
from palladion.mobject.tracker import ValueTracker
from palladion.mobject.values import fold, is_expr, point
from palladion.plot import _fit
from palladion.plot.scale import LinearBase
from palladion.theme import constants as C
from palladion.theme.colors import WHITE

from . import shapes
from .curve import Curve3D
from .camera import Camera
from .facing import Eye, Facing, beside, seen_way, starts, turned_side
from .solids import Solids, _ACROSS, _Rod, _standing_rod, _standing_tip, _Tip, _turned_round
from .roundness import remeshed, rounded
from .surface import ParametricSurface

_X, _Y, _Z = (-6, 6, 1), (-5, 5, 1), (-4, 4, 1)
_LENGTHS = 10.5, 10.5, 6.5
_LINE, _TIP, _TICK = 0.014, (0.07, 0.22), (0.055, 0.018)  # radii and heights
_NEAREST_TICKS = 0.8  # between two ticks of an axis that chooses its own
_NAME_BUFF, _NUMBER_BUFF = 0.12, 0.08
_CONFIG = {"include_ticks", "include_tip", "color", "font_size", "scaling", "numbers_to_exclude", "decimal_number_config",
           "label_constructor", "label_direction"}
_PROBE = np.vstack([np.zeros(3), np.identity(3)])


def _refuse(message: str):
    from palladion.ir.diagnostics import DiagnosticError

    file, line = call_site()
    raise DiagnosticError("SOLID_INVALID", message, file, line)


class _Ticks(_Rod):
    """Flat round marks about an axis: seen from any side but its end, each is a stroke across it."""

    _GROWS = (True, True, False)


class Axis3D(Solids):
    """One axis of `ThreeDAxes`: `axis.line`, `axis.ticks`, `axis.tip`, and `axis.numbers` where there are any."""

    ticks = tip = numbers = None

    def __init__(self, plan, length: float, crossing: float, turn, *, color, ticks: bool, key: str | None):
        self.x_range, self.scaling, self.length = [plan.low, plan.high, plan.step], plan.scaling, length
        self._zero = plan.fraction(crossing) * length  # of its line, where the others cross it
        self.x_min, self.x_max = plan.shown
        parts = [_Rod(shapes.standing(shapes.cylinder, shapes.sides_for(_LINE)), size=(_LINE, _LINE, length + plan.over - plan.tip),
                      color=color, casts_shadows=False, key="line")]
        self.line = parts[0]
        _turned_round(self.line, _standing_rod, _LINE, None, _ACROSS)
        places = tuple(z for v in plan.ticks if abs((z := plan.fraction(float(plan.scaling.function(v))) * length) - self._zero) > 1e-9)
        if ticks and places:
            self.ticks = _Ticks(shapes.rings(places, *_TICK, shapes.sides_for(_TICK[0])), color=color, casts_shadows=False,
                                key="ticks")
            self.ticks._HULL = Hull(((min(places) - _TICK[1] / 2, _TICK[0], 0.0), (max(places) + _TICK[1] / 2, _TICK[0], 0.0)))
            rounded(self.ticks.node, _TICK[0], _TICK[0], remeshed(lambda k: shapes.rings(places, *_TICK, shapes.sides_for(_TICK[0], k))), _ACROSS)
            parts.append(self.ticks)
        if plan.tip:
            self.tip = _Tip(shapes.standing(shapes.cone, shapes.sides_for(_TIP[0])), place=(0.0, 0.0, length + plan.over - plan.tip),
                            size=(_TIP[0], _TIP[0], plan.tip), color=color, casts_shadows=False, key="tip")
            _turned_round(self.tip, _standing_tip, _TIP[0], None, _ACROSS)
            parts.append(self.tip)
        self._reach = length + plan.over
        super().__init__(Group(key=key, type_name="Axis3D"), *parts)
        self.node.rotation = tuple(turn)
        self.node.translation = tuple(float(c) for c in self._matrix()[0] @ (0.0, 0.0, -self._zero))

    # -- where it stands -----------------------------------------------------------------
    def _matrix(self) -> tuple:
        """`(M, place)` from its own coordinates, its line along z, to the scene's."""
        from palladion.mobject.membership import to_scene

        (a, off), = to_scene(self, self._member_groups(None, [(_PROBE.copy(), (None, None, None))]))
        return (a[1:] - a[0]).T, [a[0][i] if off[i] is None else add(off[i], a[0][i]) for i in range(3)]

    def _on(self, z) -> object:
        """The point of the scene `z` along its line."""
        M, place = self._matrix()
        return point([add(place[i], mul(M[i, 2], z)) for i in range(3)])

    def _live_on(self, z) -> list:
        """The same, as it is at each moment."""
        cell = lambda row, col: self.node.read_world(4 * col + row)  # noqa: E731
        return [add(cell(i, 3), mul(cell(i, 2), z)) for i in range(3)]

    def _live_scale(self):
        """How many times its made size it is at each moment."""
        cell = [self.node.read_world(8 + i) for i in range(3)]
        return X.sqrt(cell[0] * cell[0] + cell[1] * cell[1] + cell[2] * cell[2])

    def _along(self, number):
        """How far along its line a number stands."""
        low, high = self.x_range[:2]
        return (self.scaling.inverse_function(number) - low) * (self.length / (high - low))

    # -- Manim's names ----------------------------------------------------------------------
    def number_to_point(self, number):
        """The point of the scene where a number of the axis stands."""
        return self._on(fold(self._along(number)))

    def point_to_number(self, of):
        """The number a point of the scene stands at, square to the axis."""
        M, place = self._matrix()
        d = M[:, 2].astype(float)
        z = 0.0
        for i in range(3):
            z = add(z, mul(d[i] / float(d @ d), add(of[i], mul(-1.0, place[i]))))
        low, high = self.x_range[:2]
        return self.scaling.function(low + z * ((high - low) / self.length))

    n2p, p2n = number_to_point, point_to_number

    def get_start(self):
        return self._on(0.0)

    def get_end(self):
        return self._on(self._reach)

    def get_start_and_end(self):
        return self.get_start(), self.get_end()

    def get_unit_size(self) -> float:
        """How long one is on it."""
        M, _ = self._matrix()
        return float(np.linalg.norm(M[:, 2].astype(float))) * self.length / (self.x_range[1] - self.x_range[0])

    def get_tick_range(self) -> np.ndarray:
        return np.array([v for v in self._plan.ticks])


def _three(given, what: str) -> tuple:
    """`names=` or `numbers=` as one for each axis."""
    if given is None or isinstance(given, bool):
        return given, given, given
    if isinstance(given, (tuple, list)) and len(given) == 3:
        return tuple(given)
    form = ('names=("x", "y", "z")' if what == "names" else
            "numbers=True, or one for each axis: True, False, the values to number, labels by value, or how to write a value, "
            'as numbers=(True, False, {1: "1 m", 2: "2 m"})')
    _refuse(f"ThreeDAxes({what}={given!r}) is not {what} for the three axes: write {form}")


class ThreeDAxes(Owner):
    """Three axes in space, and the map between their coordinates and the scene, `ax.c2p(x, y, z)`.

        ax = P.ThreeDAxes(x_range=(0, 4), y_range=(-2, 2), z_range=(0, 3), names=("x", "y", "z"), numbers=True)
        curve = ax.plot_parametric_curve(lambda t: (t, 0, P.expr.sqrt(t)), t_range=(0, 4))
        hill = ax.plot_surface(lambda x, y: P.expr.exp(-x*x - y*y))

    The axes cross at 0, or at the end nearest 0 of a range without it; the x and y ranges have their middle at the
    origin, and the xy plane lies at height 0, as in Manim. A range of two numbers has its step chosen. `x_length`,
    `y_length` and `z_length` are how long the ranges are drawn; the lines run on a little past them to carry their
    tips. `equal_units=True` draws one unit as long on all three, none longer than its length: a ball stays round.

    `names=("x", "y", "z")` names the axes: words, a string with a `$` for TeX, an object, or None. `numbers=True`
    numbers them; `numbers=(xs, ys, zs)` says it for each: True, False, the values to number, labels by value, or a
    function that writes a value. Names (`ax.x_name`) and numbers (`ax.x_axis.numbers`) stay upright, at one size and
    beside their axis while the camera moves round or the axes turn. The side the numbers stand on is the lower one as the
    scene starts (`x_axis_config={"label_direction": P.UP}` asks for another), and they keep it.

    `axis_config` and `x_axis_config`, `y_axis_config`, `z_axis_config` take `color`, `font_size`, `include_ticks`,
    `include_tip`, `scaling`, `numbers_to_exclude`, `decimal_number_config` and `label_direction`. What is plotted is an
    object of its own, as in Manim: put both in a `Group` to move them together."""

    RIGID = False
    x_name = y_name = z_name = None

    def __init__(self, x_range=_X, y_range=_Y, z_range=_Z, x_length: float = _LENGTHS[0], y_length: float = _LENGTHS[1],
                 z_length: float = _LENGTHS[2], *, names=None, numbers=None, tips: bool = True, equal_units: bool = False,
                 axis_config: dict | None = None, x_axis_config: dict | None = None, y_axis_config: dict | None = None,
                 z_axis_config: dict | None = None, key: str | None = None):
        says = type(self).__name__
        names, numbers = _three(names, "names"), _three(numbers, "numbers")
        self._eye = Eye()
        ranges, lengths = [], []
        for axis, r, n in zip("xyz", (x_range, y_range, z_range), (x_length, y_length, z_length)):
            try:
                r = [float(v) for v in r] if len(r) in (2, 3) and not isinstance(r, _fit.DataRange) else r
                n = float(n)
            except TypeError:
                _refuse(f"{says}({axis}_range={r!r}): (low, high) or (low, high, step), as numbers, and its length a number")
            if len(r) not in (2, 3) or not n > 0:
                _refuse(f"{says}({axis}_range={r!r}): (low, high) or (low, high, step), and a length above 0")
            ranges.append(r)
            lengths.append(n)
        if equal_units:
            unit = min(n / (r[1] - r[0]) for r, n in zip(ranges, lengths))
            lengths = [unit * (r[1] - r[0]) for r in ranges]
        self.axes, self._plans, configs = [], [], []
        turns = (0.5, 0.5, 0.5, 0.5), (-0.5, -0.5, -0.5, 0.5), (0.0, 0.0, 0.0, 1.0)  # z to x, z to y
        for i, (axis, own) in enumerate(zip("xyz", (x_axis_config, y_axis_config, z_axis_config))):
            config = {"color": WHITE, "font_size": 26, "include_tip": tips, "numbers_to_exclude": [0],
                      "label_direction": C.LEFT if i == 2 else C.DOWN, **(axis_config or {}), **(own or {})}
            if unknown := sorted(set(config) - _CONFIG):
                _refuse(f"{says}({axis}_axis_config=...): {', '.join(map(repr, unknown))} is not of an axis in space, which "
                        f"takes {', '.join(sorted(_CONFIG))}")
            plan = _fit.Plan(says, f"{axis}_range", int(i == 2), self._terms(ranges[i]), {**config, "tip_height": _TIP[1]},
                             False if numbers[i] is None else numbers[i], exclude=config["numbers_to_exclude"],
                             choose=_fit.chooses(ranges[i]))
            while plan.chosen and plan.step / (plan.high - plan.low) * lengths[i] < _NEAREST_TICKS and plan.coarser():
                pass
            low, high = plan.shown
            crossing = min(max(0.0, low), high) if type(plan.scaling) is LinearBase else low
            made = Axis3D(plan, lengths[i], crossing, turns[i], color=config["color"], ticks=config.get("include_ticks", True),
                          key=self._role(key, f"{axis}_axis"))
            made._plan = plan
            setattr(self, f"{axis}_axis", made)
            setattr(self, f"{axis}_range", made.x_range)
            self.axes.append(made)
            self._plans.append(plan)
            configs.append(config)
        middle = [0.5 * a.length - a._zero for a in self.axes[:2]]
        for a in self.axes:
            a.node.translation = tuple(add(c, -m) for c, m in zip(a.node.current("translation"), (*middle, 0.0)))
        Owner.__init__(self, Group(key=key, type_name=says), *self.axes)
        self._sides = [ValueTracker(1) for _ in self.axes]
        self._toward = [np.asarray(c["label_direction"], float) for c in configs]
        self._name(names, configs)
        self._number()
        self._choose_sides(self._eye.camera)

    @staticmethod
    def _role(key, role: str):
        return None if key is None else role

    @staticmethod
    def _terms(r):
        return r if isinstance(r, _fit.DataRange) or len(r) == 3 else [r[0], r[1]]

    # -- words -----------------------------------------------------------------------------
    def _name(self, names, configs) -> None:
        made = []
        for axis, name, config in zip("xyz", names, configs):
            if name is not None:
                words = _fit.words(name, 1.3 * config["font_size"], color=config["color"])
                if words.key is None:
                    words.node.key = self._role(self.key, f"{axis}_name")
                setattr(self, f"{axis}_name", words)
                made.append((self.axes["xyz".index(axis)], words))
        for axis, words in made:
            self._at_the_end(axis, words)
        self.add(*(words for _, words in made))

    def _at_the_end(self, axis, words) -> None:
        end, half = axis._live_on(axis._reach), axis._live_on(0.5 * axis._reach)
        beside(words, self._eye, end, seen_way(self._eye, half, end), _NAME_BUFF)

    def _number(self) -> None:
        for axis, plan, side in zip(self.axes, self._plans, self._sides):
            plan.make_labels(lambda label: False)
            if not plan.labels:
                continue
            along = seen_way(self._eye, axis._live_on(0.0), axis._live_on(axis._reach))
            across = mul(-1.0, side.value * along[1]), side.value * along[0]
            thick = _TICK[0] * axis._live_scale()
            for i, label in enumerate(plan.labels):
                if label.mob.key is None:
                    label.mob.node.key = self._role(self.key, f"{'xyz'[self.axes.index(axis)]}_number{i}")
                beside(label.mob, self._eye, axis._live_on(label.at * axis.length), across, _NUMBER_BUFF, thick)
            axis.numbers = Facing(*(label.mob for label in plan.labels))
            axis.numbers._eye = self._eye
            self.add(axis.numbers)

    def _choose_sides(self, camera) -> None:
        """The side of each axis its numbers stand on, by how it is seen as the scene starts: from the camera's angles
        alone where it looks at a thing that Python cannot place."""
        angles = starts([*(camera._values[n].base for n in ("azimuth", "elevation")), camera._rolled()])
        stands = starts([camera._values["distance"].base, *(t.base for t in camera._target)])
        for axis, side, toward in zip(self.axes, self._sides, self._toward):
            ends = starts([c for z in (0.0, axis._reach) for c in axis._on(z)])
            if angles is None or ends is None:
                continue  # as they were made
            seen = [_project(p, angles, stands) for p in (ends[:3], ends[3:])]
            side.node.value = turned_side(np.subtract(seen[1], seen[0]), toward), 0.0

    def _seen_by(self, camera) -> None:
        self._eye.takes(camera)
        self._choose_sides(camera or Camera())

    def _geometry_children(self) -> list:
        """The axes alone: its words are placed by the camera, and take no edit and no room."""
        return list(self.axes)

    _moves_by = _geometry_children

    # -- the map -----------------------------------------------------------------------------
    def coords_to_point(self, *coords, x=None, y=None, z=None):
        """The point of the scene at axis coordinates `(x, y, z)`; one not given is 0. A value among them gives a point
        that follows it. For many points at once, an array of n rows of three gives n rows."""
        given = [*coords, *[None] * (3 - len(coords))]
        for i, v in enumerate((x, y, z)):
            if v is not None:
                if given[i] is not None:
                    raise TypeError(f"c2p() got multiple values for {'xyz'[i]!r}")
                given[i] = v
        if len(coords) == 1 and np.ndim(coords[0]) == 2:
            rows = np.asarray(coords[0])
            return self._map()(*rows.T).T
        return point([fold(c) for c in self._map()(*(0.0 if v is None else v for v in given))])

    def _map(self):
        """`f(x, y, z)`, the three components of `c2p` (each a number, an array or an expression), the axes read once."""
        frames = [a._matrix() for a in self.axes]
        zeros = [[add(p[i], mul(M[i, 2], a._zero)) for i in range(3)] for a, (M, p) in zip(self.axes, frames)]

        def at(*coords):
            out = list(zeros[0])
            for k, (a, v) in enumerate(zip(self.axes, coords, strict=True)):
                far = a._along(v) - a._zero
                for i in range(3):
                    way = frames[k][0][i, 2]
                    if is_expr(way) or abs(way) > 1e-12 * a.length:
                        out[i] = out[i] + way * far
            return np.stack(np.broadcast_arrays(*out)) if any(isinstance(v, np.ndarray) and v.ndim for v in coords) else out

        return at

    def point_to_coords(self, of):
        """The axis coordinates of a point of the scene."""
        frames = [a._matrix() for a in self.axes]
        M = np.column_stack([m[:, 2].astype(float) for m, _ in frames])
        back = np.linalg.inv(M)
        zero = [add(frames[0][1][i], mul(frames[0][0][i, 2], self.axes[0]._zero)) for i in range(3)]
        d = [add(of[i], mul(-1.0, zero[i])) for i in range(3)]
        out = []
        for k, a in enumerate(self.axes):
            z = a._zero
            for i in range(3):
                z = add(z, mul(float(back[k, i]), d[i]))
            low, high = a.x_range[:2]
            out.append(fold(a.scaling.function(low + z * ((high - low) / a.length))))
        return point(out)

    c2p, p2c = coords_to_point, point_to_coords

    def get_origin(self):
        """Where the axes cross."""
        return self.x_axis._on(self.x_axis._zero)

    def get_axes(self) -> list:
        return list(self.axes)

    def get_x_axis(self) -> Axis3D:
        return self.x_axis

    def get_y_axis(self) -> Axis3D:
        return self.y_axis

    def get_z_axis(self) -> Axis3D:
        return self.z_axis

    def _label(self, axis, label) -> Mobject:
        from palladion.tex import MathTex

        words = MathTex(label) if isinstance(label, str) else _fit.words(label, 1.0)  # a string as Manim takes it
        self._at_the_end(axis, words)
        return words

    def _labels(self, *made) -> Facing:
        out = Facing(*(self._label(axis, label) for axis, label in made))
        out._eye = self._eye
        return out

    def get_x_axis_label(self, label) -> Facing:
        """The name of the x axis at its end, facing the camera, as an object of its own; `names=` makes them with the
        axes."""
        return self._labels((self.x_axis, label))

    def get_y_axis_label(self, label) -> Facing:
        return self._labels((self.y_axis, label))

    def get_z_axis_label(self, label) -> Facing:
        return self._labels((self.z_axis, label))

    def get_axis_labels(self, x_label="x", y_label="y", z_label="z") -> Facing:
        """The names of the three axes, as objects of their own (Manim's); `names=` makes them with the axes."""
        return self._labels((self.x_axis, x_label), (self.y_axis, y_label), (self.z_axis, z_label))

    # -- what is drawn over them ----------------------------------------------------------------
    def plot(self, fn, x_range=None, **kwargs) -> Curve3D:
        """The graph of y = fn(x) in the plane of x and y. A curve anywhere is `plot_parametric_curve`."""
        x, span = self.x_axis.scaling, self._span(self.x_axis, x_range)
        return self.plot_parametric_curve(lambda t: (x.function(t), fn(x.function(t)), 0), span, **kwargs)

    @staticmethod
    def _span(axis, given) -> tuple:
        """What is drawn of an axis, in the even steps of its line: on a logarithmic one the powers."""
        return tuple(axis.x_range[:2]) if given is None else tuple(axis.scaling.inverse_function(v) for v in tuple(given)[:2])

    def plot_parametric_curve(self, fn, t_range=(0, 1), **kwargs) -> Curve3D:
        """The curve `fn(t) -> (x, y, z)` in the axes' coordinates, a `Curve3D` with its keywords."""
        at = self._map()

        def curve(t):
            p = tuple(fn(t))
            return at(*p, *[0.0] * (3 - len(p)))

        return Curve3D(curve, t_range, **kwargs)

    def plot_surface(self, fn, u_range=None, v_range=None, **kwargs) -> ParametricSurface:
        """The surface of heights z = fn(x, y) over the x and y ranges, or those given, a `ParametricSurface` with its
        keywords."""
        at = self._map()
        x, y = self.x_axis.scaling, self.y_axis.scaling

        def surface(u, v):
            u, v = x.function(u), y.function(v)
            return tuple(at(u, v, fn(u, v)))

        return ParametricSurface(surface, u_range=self._span(self.x_axis, u_range), v_range=self._span(self.y_axis, v_range),
                                 **kwargs)


def _project(p, angles, stands) -> tuple:
    """Where a point is seen, up to a size; from far away where the camera's place is not known."""
    ca, sa, ce, se = math.cos(angles[0]), math.sin(angles[0]), math.cos(angles[1]), math.sin(angles[1])
    v = np.asarray(p, float) - (0.0 if stands is None else stands[1:])
    deep = 1.0 if stands is None else max(stands[0] - v @ (ce * ca, ce * sa, se), 1e-3)
    x, y = v @ (-sa, ca, 0.0) / deep, v @ (-se * ca, -se * sa, ce) / deep
    if not angles[2]:
        return x, y
    c, s = math.cos(angles[2]), math.sin(angles[2])
    return c * x - s * y, s * x + c * y


__all__ = ["ThreeDAxes"]

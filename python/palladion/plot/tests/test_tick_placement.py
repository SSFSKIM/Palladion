"""The tick placement differential (C3 V7): number lines, axes and planes built by this
tree against the placement before it (trunk's, kept here as a reference copy: Manim's order,
a tick made upright, turned and moved, the line turned after its ticks, an axis shifted with
its ticks), one pass at a time. The passes:

- `1`, the tick body: a tick made directly at its final ends (`number_line._made_at_ends` admits it);
- `2`, the turn: a line turned before its ticks, and not by 0 (`NumberLine._turns_bare` admits it);
- `3`, the placing: an axis shifted before its ticks and numbers are made (`NumberLine._dresses_late` and `axes._placed_bare` admit it).

Each pass takes its new order only where its admission states the case positively as safe,
and keeps the old order, byte for byte, everywhere else (the design session's ruling,
2026-12-12: only float bytes may move, the picture and Manim parity may not; `test_goldens.py`
holds parity within 1e-9). So for every case and every pass, against the state before it:

- a case the pass admits differs only in the last bits of its floats: the same members, the
  same counts, the same keys and provenance in the wire, and every float within 1e-12;
- a case the pass does not admit (named in the case's `held`) is the same byte for byte, its
  wire included.

A state before a pass is this tree with the later passes' methods put back as trunk had them.
The cases cover ranges and tick counts, tips, elongated ticks, logarithmic and custom
scalings, lines and axes turned, shifted and scaled before ticks or numbers are added, numbers
at construction and after, planes, random configurations, and each edge the review of the
first head found: a tick range past the line's span (descending, tiny), expression sizes, a
custom scaling and a logarithmic one at underflow, coincident ends, a tick remade by
`set_path_arc`, and the sheen.
"""

from __future__ import annotations

import contextlib
import math
import random

import flatbuffers
import numpy as np
import pytest
from flatbuffers import number_types

from palladion.geometry.line import Line
from palladion.mobject import RecordedBoxes, ValueTracker, VGroup, using_measure_provider
from palladion.mobject.vmobject import VMobject
from palladion.plot import Axes, LogBase, NumberLine, NumberPlane, UnitInterval
from palladion.plot import axes as axes_module
from palladion.plot import number_line, plane
from palladion.plot.scale import _ScaleBase
from palladion.timeline import Scene

BOXES = RecordedBoxes(default=(-0.3, -0.35, 0.3, 0.35))
TOL = 1e-12  # absolute and relative: an ulp of a point a few units out is about 1e-15


# The placement before, as trunk had it -----------------------------------------------------
# Each compiled under its library file's name, in its module's names: the wire records the
# author's line (the first frame outside the library, `expr.call_site`), which must be the
# case's own either way.
_NUMBER_LINE = '''
def __init__(self, x_range=None, length: float | None = None, unit_size: float = 1, include_ticks: bool = True,
             tick_size: float = 0.1, numbers_with_elongated_ticks=None, longer_tick_multiple: int = 2,
             exclude_origin_tick: bool = False, rotation: float = 0, stroke_width: float = 2.0,
             include_tip: bool = False, tip_width: float = DEFAULT_ARROW_TIP_LENGTH,
             tip_height: float = DEFAULT_ARROW_TIP_LENGTH, tip_shape=None, include_numbers: bool = False,
             font_size: float = 36, label_direction=DOWN, label_constructor=None, scaling=None,
             line_to_number_buff: float = MED_SMALL_BUFF, decimal_number_config: dict | None = None,
             numbers_to_exclude=None, numbers_to_include=None, **kwargs):
    if numbers_to_exclude is None:
        numbers_to_exclude = []
    if numbers_with_elongated_ticks is None:
        numbers_with_elongated_ticks = []
    if label_constructor is None:
        label_constructor = _math_tex()
    if scaling is None:
        scaling = LinearBase()
    if x_range is None:
        r = current_theme().frame_x_radius
        x_range = [round(-r), round(r), 1]
    elif len(x_range) == 2:
        x_range = [*x_range, 1]
    if decimal_number_config is None:
        decimal_number_config = {"num_decimal_places": self._decimal_places_from_step(x_range[2])}

    self.x_range = np.array(x_range, dtype=float)
    self.x_min, self.x_max, self.x_step = scaling.function(self.x_range)
    self.length = length
    self.unit_size = unit_size
    self.include_ticks = include_ticks
    self.tick_size = tick_size
    self.numbers_with_elongated_ticks = numbers_with_elongated_ticks
    self.longer_tick_multiple = longer_tick_multiple
    self.exclude_origin_tick = exclude_origin_tick
    self.rotation = rotation
    self.include_tip = include_tip
    self.tip_width = tip_width
    self.tip_height = tip_height
    self.font_size = font_size
    self.include_numbers = include_numbers
    self.label_direction = label_direction
    self.label_constructor = label_constructor
    self.line_to_number_buff = line_to_number_buff
    self.decimal_number_config = decimal_number_config
    self.numbers_to_exclude = numbers_to_exclude
    self.numbers_to_include = numbers_to_include
    self.scaling = scaling
    self._made: dict[str, int] = {}
    super(NumberLine, self).__init__(self.x_range[0] * RIGHT, self.x_range[1] * RIGHT, stroke_width=stroke_width, **kwargs)

    if self.length:
        self.set_length(self.length)
        self.unit_size = self.get_unit_size()
    else:
        self.scale(self.unit_size)
    self.center()

    if self.include_tip:
        self.add_tip(tip_length=self.tip_height, tip_width=self.tip_width, tip_shape=tip_shape)
        self.tip.set_stroke(self.stroke_color, self.stroke_width)

    if self.include_ticks:
        self.add_ticks()

    self.rotate(self.rotation)
    if self.include_numbers or self.numbers_to_include is not None:
        if self.scaling.custom_labels:
            tick_range = self.get_tick_range()
            custom_labels = self._custom_labels(
                tick_range, unit_decimal_places=decimal_number_config["num_decimal_places"])
            self.add_labels(dict(zip(tick_range, custom_labels, strict=True)))
        else:
            self.add_numbers(x_values=self.numbers_to_include, excluding=self.numbers_to_exclude,
                             font_size=self.font_size)


def add_ticks(self) -> None:
    """Adds the ticks, as `self.ticks`."""
    made = []
    elongated_tick_size = self.tick_size * self.longer_tick_multiple
    elongated_tick_offsets = np.array(self.numbers_with_elongated_ticks) - self.x_min
    angle = self.get_angle()  # the line does not turn while its ticks are made
    for x in self.get_tick_range():
        size = self.tick_size
        if np.any(np.isclose(x - self.x_min, elongated_tick_offsets)):
            size = elongated_tick_size
        made.append(self._tick(x, size, self._part_key("tick"), angle))
    ticks = VGroup(*made)  # one membership change, not one per tick
    self.add(ticks)
    self.ticks = ticks


def _tick(self, x, size, key, angle=None) -> Line:
    if size is None:
        size = self.tick_size
    result = Line(size * DOWN, size * UP, key=key)
    if angle is None:
        angle = self.get_angle()
    point = self.number_to_point(x)
    if (isinstance(size, (int, float, np.integer, np.floating)) and size > 0 and type(point) is np.ndarray
            and point.dtype == np.float64):
        # Made about the origin, the tick's centre is +0 before and after the turn (its
        # ends are opposite), so Manim's turn about that centre and `move_to` are this
        # turn about the origin and shift by the point, bit for bit, without the two
        # reads of the centre.
        result.rotate(angle, about_point=ORIGIN).shift(point)
    else:
        result.rotate(angle)
        result.move_to(point)
    result.match_style(self)
    return result
'''
_AXES = '''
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
    self.shift(-self.coords_to_point(*lines_center_point))


def _create_axis(self, range_terms, axis_config: dict, length, role: str) -> NumberLine:
    axis_config["length"] = length
    axis = NumberLine(range_terms, **{"key": self._role_key(role), **axis_config})
    axis.shift(-axis.number_to_point(self._origin_shift([axis.x_min, axis.x_max])))
    return axis
'''
_PLANE = '''
def _create_axis(self, range_terms, axis_config: dict, length, role: str) -> NumberLine:
    axis_config["length"] = length
    axis = _PlaneAxis(range_terms, **{"key": self._role_key(role), **axis_config})
    axis.shift(-axis.number_to_point(self._origin_shift([axis.x_min, axis.x_max])))
    return axis
'''


def _compiled(source: str, module) -> dict:
    space = dict(vars(module))
    exec(compile(source, module.__file__, "exec"), space)
    return space


_OLD_NL = _compiled(_NUMBER_LINE, number_line)
_OLD_AXES = _compiled(_AXES, axes_module)
_OLD_PLANE = _compiled(_PLANE, plane)
_TRUNK_NL = [(NumberLine, n, _OLD_NL[n]) for n in ("__init__", "add_ticks", "_tick")]
_TRUNK_AXES = [(Axes, n, _OLD_AXES[n]) for n in ("__init__", "_create_axis")] + [
    (NumberPlane, "_create_axis", _OLD_PLANE["_create_axis"])]
STATES = [("trunk", _TRUNK_NL + _TRUNK_AXES), ("1", _TRUNK_NL[:1] + _TRUNK_AXES), ("2", _TRUNK_AXES), ("3", [])]


@contextlib.contextmanager
def _patched(swaps):
    saved = [(cls, name, cls.__dict__[name]) for cls, name, _ in swaps]
    for cls, name, f in swaps:
        setattr(cls, name, f)
    try:
        yield
    finally:
        for cls, name, f in saved:
            setattr(cls, name, f)


# Comparison -------------------------------------------------------------------------------
@contextlib.contextmanager
def _floats_apart(sink: list):
    """Every float the wire's builders write goes to `sink` and is written as 0: the wire
    left is its structure (members, counts, keys, provenance, verbs, expressions)."""
    place, vector = flatbuffers.Builder.Place, flatbuffers.Builder.CreateNumpyVector
    floats = (number_types.Float64Flags, number_types.Float32Flags)

    def placed(self, x, flags):
        if flags in floats:
            sink.append(float(x))
            x = 0.0
        return place(self, x, flags)

    def vectored(self, x):
        if x.dtype.kind == "f":
            sink.extend(np.asarray(x, dtype=np.float64).reshape(-1).tolist())
            x = np.zeros_like(x)
        return vector(self, x)

    flatbuffers.Builder.Place, flatbuffers.Builder.CreateNumpyVector = placed, vectored
    try:
        yield
    finally:
        flatbuffers.Builder.Place, flatbuffers.Builder.CreateNumpyVector = place, vector


def _value(v):
    """Numbers as float64; anything holding an expression as its shape alone (the wire
    holds the expression)."""
    if v is None:
        return None
    a = np.asarray(v)
    return a.astype(np.float64) if a.dtype.kind in "fiu" else ("expression", a.shape)


def _fingerprint(build):
    """What `build()` makes, in family order: each member's type, points, construction ends
    (`start`, `end`: what `set_path_arc` remakes a line from) and sheen direction; the wire
    of a scene holding it with its floats apart, and those floats. A build that raises is
    its exception's class."""
    try:
        mob = build()
    except Exception as e:  # noqa: BLE001 - the class is compared
        return ("raises", type(e).__name__)
    members = [(type(m).__name__,) + tuple(_value(x) for x in (
        m.points if isinstance(m, VMobject) else None, m.__dict__.get("start"), m.__dict__.get("end"),
        m.__dict__.get("sheen_direction"))) for m in mob.get_family()]
    s = Scene()
    s.add(mob)
    floats: list = []
    with _floats_apart(floats):
        wire = s.to_wire()
    return members, wire, np.array(floats, dtype=np.float64)


def _close(a, b, exact: bool) -> bool:
    if isinstance(a, np.ndarray) and isinstance(b, np.ndarray):
        if exact:
            return a.shape == b.shape and a.tobytes() == b.tobytes()
        return a.shape == b.shape and bool(np.all(np.abs(a - b) <= TOL * (1 + np.abs(a))))
    return type(a) is type(b) and a == b


def _differences(old, new, exact: bool) -> list[str]:
    """What tells two builds apart: anything but the last bits of their floats, or with
    `exact` any bit at all."""
    if old[0] == "raises" or new[0] == "raises":
        what = [f if f[0] == "raises" else "built" for f in (old, new)]
        return [] if old == new else [f"one raised: {what[0]} against {what[1]}"]
    if [m[0] for m in old[0]] != [m[0] for m in new[0]]:
        return [f"the members differ: {len(old[0])} against {len(new[0])}"]
    out = []
    far = [i for i, (a, b) in enumerate(zip(old[0], new[0], strict=True))
           if not all(_close(x, y, exact) for x, y in zip(a[1:], b[1:], strict=True))]
    if far:
        out.append(f"{len(far)} members differ (points, construction ends or sheen), first at {far[0]}")
    if old[1] != new[1]:
        out.append("the wire differs beyond its floats")
    if not _close(old[2], new[2], exact):
        out.append(f"the wire's floats differ ({len(old[2])} against {len(new[2])})")
    return out


def _states(build) -> list:
    out = []
    with using_measure_provider(BOXES):
        for _, swaps in STATES:
            with _patched(swaps):
                out.append(_fingerprint(build))
    return out


def _check(build, held: str = "") -> None:
    """Each pass against the state before it: byte for byte where the pass holds the case
    (`held`), within the float bound elsewhere."""
    states = _states(build)
    for k in range(1, len(STATES)):
        name = STATES[k][0]
        found = _differences(states[k - 1], states[k], exact=name in held)
        assert not found, f"pass {name} ({'held' if name in held else 'admitted'}): {found}"


# Cases ------------------------------------------------------------------------------------
def _moved_line(op):
    def build():
        line = NumberLine(x_range=[-4, 6, 0.5], length=9.3, include_tip=True)
        op(line)
        line.add_ticks()  # ticks made on the moved line: a turned tick, a moved point
        line.add(VGroup(line.get_tick(1.25), line.get_tick(-3, 0.3)))
        return line
    return build


class Cube(_ScaleBase):
    """A custom scaling whose inverse takes numbers alone (`math.cbrt`)."""

    def function(self, value):
        return value**3

    def inverse_function(self, value):
        return math.cbrt(value)


def _remade(**kw):
    def build():
        line = NumberLine(x_range=[0, 4, 1], **kw)
        line.ticks[-1].set_path_arc(1)  # remade from its construction ends
        return line
    return build


NUMBER_LINES = {
    "default": lambda: NumberLine(),
    "0..10": lambda: NumberLine(x_range=[0, 10, 1]),
    "0..1000 length 12": lambda: NumberLine(x_range=[0, 1000, 1], length=12),
    "-3.3..17.1 by 0.7": lambda: NumberLine(x_range=[-3.3, 17.1, 0.7], length=9.1),
    "negative range": lambda: NumberLine(x_range=[-9, -2, 0.5], unit_size=0.6),
    "tip": lambda: NumberLine(x_range=[0, 10, 1], include_tip=True),
    "tip, elongated, large ticks": lambda: NumberLine(
        x_range=[-5, 3, 0.5], include_tip=True, unit_size=0.37, tick_size=0.6, tip_width=1.0,
        numbers_with_elongated_ticks=[-5, 0, 3], longer_tick_multiple=3),
    "exclude origin tick": lambda: NumberLine(x_range=[-6, 6, 1], exclude_origin_tick=True),
    "rotation 90": lambda: NumberLine(x_range=[-4, 4, 1], rotation=np.pi / 2),
    "rotation 0.7 with tip": lambda: NumberLine(x_range=[0, 8, 0.5], rotation=0.7, include_tip=True),
    "rotation -2.1": lambda: NumberLine(x_range=[-2, 12, 1], rotation=-2.1, length=7),
    "rotation -0.0": lambda: NumberLine(x_range=[0, 5, 1], rotation=-0.0),
    "logarithmic": lambda: NumberLine(x_range=[0, 4, 1], scaling=LogBase()),
    "logarithmic fractional": lambda: NumberLine(x_range=[-1, 3, 0.25], scaling=LogBase(base=2), length=10),
    "logarithmic turned": lambda: NumberLine(x_range=[0, 4, 1], scaling=LogBase(), rotation=0.4),
    "numbers at construction": lambda: NumberLine(x_range=[-3, 3, 1], include_numbers=True),
    "numbers at construction, turned": lambda: NumberLine(x_range=[-3, 3, 1], include_numbers=True, rotation=1.1),
    "numbers after": lambda: NumberLine(x_range=[-3, 5, 1], include_tip=True).add_numbers(),
    "no ticks": lambda: NumberLine(x_range=[0, 5, 1], include_ticks=False),
    "no ticks, turned": lambda: NumberLine(x_range=[0, 5, 1], include_ticks=False, rotation=0.8),
    "unit interval": lambda: UnitInterval(),
    "turned after build": _moved_line(lambda m: m.rotate(0.7)),
    "turned a half turn": _moved_line(lambda m: m.rotate(np.pi)),
    "shifted after build": _moved_line(lambda m: m.shift(np.array([0.3, -1.7, 0.0]))),
    "scaled after build": _moved_line(lambda m: m.scale(1.37)),
    "all three": _moved_line(lambda m: m.scale(0.8).rotate(-1.1).shift(np.array([-2.0, 0.4, 0.0]))),
    # The review's edges: a tick range past the line's span, which moves the centre a turn takes
    "descending": lambda: NumberLine(x_range=[-2, -6, -1]),
    "descending, turned": lambda: NumberLine(x_range=[-2, -6, -1], rotation=np.pi / 2),
    "tiny": lambda: NumberLine(x_range=[1e-6, 3e-6, 5e-7], length=4),
    "tiny, turned": lambda: NumberLine(x_range=[1e-6, 3e-6, 5e-7], length=4, rotation=0.9),
    "tiny, turned, tip": lambda: NumberLine(x_range=[1e-6, 3e-6, 5e-7], length=4, rotation=0.9, include_tip=True),
    # expression sizes
    "expression size": lambda: NumberLine(x_range=[0, 1, 1], tick_size=ValueTracker(0.1).value),
    "expression size, turned": lambda: NumberLine(x_range=[0, 3, 1], tick_size=ValueTracker(0.1).value,
                                                  rotation=0.6),
    "expression elongated size": lambda: NumberLine(x_range=[0, 4, 1], numbers_with_elongated_ticks=[0, 4],
                                                    longer_tick_multiple=ValueTracker(2.0).value),
    # a custom scaling, and a logarithmic one at underflow
    "custom scaling": lambda: NumberLine(x_range=[0, 2, 0.5], scaling=Cube()),
    "custom scaling, turned": lambda: NumberLine(x_range=[0, 2, 0.5], scaling=Cube(), rotation=0.5),
    "logarithmic at underflow": lambda: NumberLine(x_range=[-324, -321, 1], scaling=LogBase()),
    "logarithmic near underflow": lambda: NumberLine(x_range=[-300, -297, 1], scaling=LogBase()),
    "logarithmic near underflow, turned": lambda: NumberLine(x_range=[-300, -297, 1], scaling=LogBase(),
                                                             rotation=0.3),
    # coincident ends
    "coincident ends": lambda: NumberLine(x_range=[0, 4, 1], unit_size=0),
    "coincident ends, turned": lambda: NumberLine(x_range=[0, 4, 1], unit_size=0, rotation=np.pi / 2),
    "a buff that takes the line, turned": lambda: NumberLine(x_range=[0, 4, 1], buff=2, rotation=np.pi / 2),
    # a tick remade from its construction ends
    "tick remade": _remade(),
    "tick remade, turned": _remade(rotation=0.5),
}

# The passes that must hold each case's bytes (the rest admit it).
NUMBER_LINES_HELD = {
    "descending, turned": "2",
    "tiny, turned": "2",
    "expression size": "12",
    "expression size, turned": "12",
    "expression elongated size": "2",
    "custom scaling": "2",
    "custom scaling, turned": "2",
    "logarithmic at underflow": "12",
    "coincident ends": "2",
    "coincident ends, turned": "2",
    "a buff that takes the line, turned": "2",
}


def _axes_then(op):
    def build():
        a = Axes(x_range=(-3, 9, 1), y_range=(-2, 5, 0.5))
        op(a)
        return a
    return build


AXES = {
    "default": lambda: Axes(),
    "0..2000": lambda: Axes(x_range=(0, 2000, 1)),
    "asymmetric": lambda: Axes(x_range=(2, 11, 1), y_range=(-7, -1, 0.5), x_length=9, y_length=5),
    "no tips": lambda: Axes(x_range=(-5, 5, 1), y_range=(-3, 3, 1), tips=False),
    "logarithmic y": lambda: Axes(x_range=(0, 10, 1), y_range=(-2, 6, 1), y_axis_config={"scaling": LogBase()}),
    "logarithmic, numbers": lambda: Axes(x_range=(0, 3, 1), y_range=(-2, 3, 1),
                                         axis_config={"scaling": LogBase(), "include_numbers": True}),
    "numbers at construction": lambda: Axes(x_range=(-4, 4, 1), y_range=(-2, 3, 1),
                                            axis_config={"include_numbers": True}),
    "coordinates after": _axes_then(lambda a: a.add_coordinates()),
    "turned, then ticks": _axes_then(lambda a: (a.rotate(0.4), a.x_axis.add_ticks())),
    "shifted and scaled, then numbers": _axes_then(
        lambda a: (a.shift(np.array([1.0, -0.5, 0.0])), a.scale(0.7), a.y_axis.add_numbers())),
    "expression size": lambda: Axes(x_range=(-3, 3, 1), y_range=(-2, 2, 1),
                                    axis_config={"tick_size": ValueTracker(0.1).value}),
    "expression size on y": lambda: Axes(x_range=(-3, 3, 1), y_range=(-2, 2, 1),
                                         y_axis_config={"tick_size": ValueTracker(0.1).value}),
    "plane": lambda: NumberPlane(lines="manim"),
    "plane, lattice": lambda: NumberPlane(),
    "plane with ticks and numbers": lambda: NumberPlane(x_range=(-5, 5, 1), y_range=(-3, 4, 0.5), x_length=10,
                                                        axis_config={"include_ticks": True, "include_numbers": True}),
}

AXES_HELD = {
    "logarithmic, numbers": "3",
    "expression size": "123",
}


@pytest.mark.parametrize("name", NUMBER_LINES)
def test_a_number_line(name: str) -> None:
    _check(NUMBER_LINES[name], NUMBER_LINES_HELD.get(name, ""))


@pytest.mark.parametrize("name", AXES)
def test_axes(name: str) -> None:
    _check(AXES[name], AXES_HELD.get(name, ""))


def _random_line(rng: random.Random):
    lo = rng.choice([0, -1, -7, -3.3, 0.5, 2, -100, 1e-3, -0.37])
    hi = lo + rng.choice([1, 2.5, 10, 14, 7.7, 33, 0.3])
    kw = dict(x_range=[lo, hi, (hi - lo) / rng.choice([3, 5, 7, 10, 13])], include_tip=rng.random() < 0.6,
              tick_size=rng.choice([0.1, 0.13, 0.3, 0.6, 1.3]), tip_width=rng.choice([0.35, 0.6, 1.0, 1.7]),
              tip_height=rng.choice([0.35, 0.5, 0.9]), numbers_with_elongated_ticks=[lo, hi],
              longer_tick_multiple=rng.choice([2, 3]), rotation=rng.choice([0, 0, 0, np.pi / 2, 0.3, -1.9]))
    if rng.random() < 0.5:
        kw["length"] = rng.choice([12, 9.1, 7.3, 3.33, 15.7])
    else:
        kw["unit_size"] = rng.choice([1, 0.37, 1.9, 0.11])
    return kw


@pytest.mark.parametrize("seed", range(4))
def test_random_number_lines(seed: int) -> None:
    """Admitted or held, each is within the bound (the held ones are named above)."""
    rng = random.Random(seed)
    for _ in range(25):
        kw = _random_line(rng)
        _check(lambda kw=kw: NumberLine(**kw))


@pytest.mark.parametrize("seed", range(2))
def test_random_axes(seed: int) -> None:
    rng = random.Random(100 + seed)
    for _ in range(8):
        lo, hi = sorted(rng.sample([-9, -4, -1, 0, 1, 3, 7, 12], 2))
        ylo, yhi = sorted(rng.sample([-5, -2, 0, 2, 4, 6], 2))
        kw = dict(x_range=(lo, hi, rng.choice([0.5, 1])), y_range=(ylo, yhi, 1), tips=rng.random() < 0.5,
                  x_length=rng.choice([12, 7.5, None]), y_length=rng.choice([6, 4.2, None]))
        _check(lambda kw=kw: Axes(**kw))


# The comparison has teeth ------------------------------------------------------------------
def _line_turned():
    line = NumberLine(x_range=[0, 50, 1], length=12, include_ticks=False)
    line.rotate(0.7)
    line.add_ticks()
    return line


def _against_trunk(build, swaps, exact: bool = False) -> list[str]:
    out = []
    with using_measure_provider(BOXES):
        for s in (STATES[0][1], swaps):
            with _patched(s):
                out.append(_fingerprint(build))
    return _differences(*out, exact=exact)


def test_the_floats_move_and_a_held_comparison_sees_it() -> None:
    """On a turned line the tick body's ticks are not trunk's bit for bit, and within the
    bound: the bound is not vacuous, and a byte-for-byte comparison sees one bit."""
    assert _against_trunk(_line_turned, STATES[1][1], exact=True)
    assert not _against_trunk(_line_turned, STATES[1][1])


def test_the_differential_sees_a_tick_moved_by_a_nanometre() -> None:
    nudge = np.array([1e-9, 0.0, 0.0])

    def moved(self, x, size, key, angle=None):
        return _OLD_NL["_tick"](self, x, size, key, angle).shift(nudge)

    found = _against_trunk(_line_turned, [(NumberLine, "_tick", moved)] + STATES[0][1][:2])
    assert any("members differ" in f for f in found) and any("floats differ" in f for f in found)


def test_the_differential_sees_a_change_of_structure() -> None:
    """A tick fewer, or a tick keyed otherwise, is not float bytes."""
    def one_fewer(self):
        _OLD_NL["add_ticks"](self)
        self.ticks.remove(self.ticks[-1])

    assert _against_trunk(_line_turned, [(NumberLine, "add_ticks", one_fewer)])

    def rekeyed(self, x, size, key, angle=None):
        return _OLD_NL["_tick"](self, x, size, None if key is None else key + "x", angle)

    found = _against_trunk(lambda: NumberLine(x_range=[0, 5, 1], key="n"),
                           [(NumberLine, "_tick", rekeyed)] + STATES[0][1][:2])
    assert found == ["the wire differs beyond its floats"]


def test_the_differential_sees_construction_ends_and_sheen() -> None:
    tick = NumberLine.__dict__["_tick"]

    def bare(self, x, size, key, angle=None, point=None):
        t = tick(self, x, size, key, angle, point)
        t.sheen_direction = np.array((-1.0, 1.0, 0.0))
        return t

    found = _against_trunk(_line_turned, [(NumberLine, "_tick", bare)])
    assert any("members differ" in f for f in found)


def test_a_linear_lines_ticks_are_read_at_once_as_one_by_one() -> None:
    """The one conversion of a linear line's tick points is each tick's own, bit for bit."""
    for kw in (dict(), dict(x_range=[-3.3, 17.1, 0.7], length=9.1), dict(x_range=[0, 1000, 1], length=12),
               dict(x_range=[-9, -2, 0.5], unit_size=0.6, rotation=0.7), dict(x_range=[-2, -6, -1])):
        line = NumberLine(**kw)
        r = line.get_tick_range()
        assert [p.tobytes() for p in line._tick_points(r)] == [line.number_to_point(x).tobytes() for x in r]


def test_a_tick_is_made_at_its_ends() -> None:
    """No tick is turned or moved, and the line's angle is read once."""
    from palladion.mobject.placement import Placement

    calls = {"move_to": 0, "get_angle": 0, "rotate": 0}
    move_to, get_angle, rotate = Placement.move_to, NumberLine.get_angle, Placement.rotate

    def counted_move_to(self, *a, **k):
        calls["move_to"] += 1
        return move_to(self, *a, **k)

    def counted_angle(self):
        calls["get_angle"] += 1
        return get_angle(self)

    def counted_rotate(self, *a, **k):
        calls["rotate"] += isinstance(self, Line) and not isinstance(self, NumberLine)
        return rotate(self, *a, **k)

    Placement.move_to, NumberLine.get_angle, Placement.rotate = counted_move_to, counted_angle, counted_rotate
    try:
        NumberLine(x_range=[0, 40, 1], rotation=0.3)
    finally:
        Placement.move_to, NumberLine.get_angle, Placement.rotate = move_to, get_angle, rotate
    assert calls["move_to"] == 0 and calls["rotate"] == 0


# No pass moves a tick after it is made ---------------------------------------------------
def _at_final_ends(line) -> list[int]:
    """The ticks of `line` that are not, bit for bit, the tick its `add_ticks` makes on the
    line where it stands now: a pass over the family after the ticks were made moves them."""
    xs = line.get_tick_range()
    a = line.get_angle()
    u = np.array([-np.sin(a), np.cos(a), 0.0])
    elongated = np.array(line.numbers_with_elongated_ticks) - line.x_min
    off = []
    for i, (x, tick) in enumerate(zip(xs, line.ticks, strict=True)):
        p = line.number_to_point(x)
        size = line.tick_size * (line.longer_tick_multiple if np.any(np.isclose(x - line.x_min, elongated)) else 1)
        if Line(p - size * u, p + size * u).points.tobytes() != tick.points.tobytes():
            off.append(i)
    return off


TICKED_LINES = ("default", "0..1000 length 12", "tip, elongated, large ticks", "rotation 90", "rotation 0.7 with tip",
                "rotation -2.1", "logarithmic", "logarithmic turned", "numbers at construction",
                "numbers at construction, turned", "unit interval", "descending", "tiny")


@pytest.mark.parametrize("name", TICKED_LINES)
def test_a_number_line_is_not_moved_after_its_ticks(name: str) -> None:
    """The turn admits these: their ticks are made where the line stands."""
    with using_measure_provider(BOXES):
        line = NUMBER_LINES[name]()
    assert not _at_final_ends(line)


def test_a_line_turned_by_zero_is_not_turned() -> None:
    from palladion.mobject.placement import Placement

    turns = []
    rotate = Placement.rotate

    def counted(self, angle, *a, **k):
        turns.append((type(self).__name__, angle))
        return rotate(self, angle, *a, **k)

    Placement.rotate = counted
    try:
        NumberLine(x_range=[0, 10, 1])
        NumberLine(x_range=[0, 10, 1], rotation=-0.0)
        NumberLine(x_range=[0, 10, 1], rotation=0.3)
    finally:
        Placement.rotate = rotate
    assert turns == [("NumberLine", 0.3)]


TICKED_AXES = ("default", "0..2000", "asymmetric", "logarithmic y", "numbers at construction",
               "plane with ticks and numbers")


@pytest.mark.parametrize("name", TICKED_AXES)
def test_axes_are_not_shifted_after_their_ticks(name: str) -> None:
    """The placing admits these: each axis's ticks are made where it stands."""
    with using_measure_provider(BOXES):
        a = AXES[name]()
    assert [_at_final_ends(axis) for axis in a.axes] == [[], []]

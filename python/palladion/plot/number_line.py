"""`NumberLine` and `UnitInterval` (C3 V7, M1; the `coords` family).

Ported from `manim/mobject/graphing/number_line.py` of Manim CE 0.20.1 (MIT: the
licences of 3Blue1Brown and of the Manim Community developers, MANIM-LICENSE.txt and
MANIM-LICENSE.community.txt beside this file; NOTICE.md), operation for operation: a
number line is a `Line` (V4's port) drawn over its range, scaled to its length or unit
size, centred, given a tip, ticks and numbers, and turned; its ticks are `Line`s, its
numbers typeset nodes placed by Manim's arithmetic from their boxes.

**Values.** A conversion of an expression is an expression (C3 AD3):
`number_to_point(tracker.value)` is a point that follows the tracker, and
`point_to_number` of a point that varies with time is never a number. The line's own
geometry is constant (V3 refuses an expression in a linear edit), so only the value
converted, or a translation an expression gave the line, brings an expression in.

**Numbers** are made by `plot.numbers.decimal_number`, Manim's `DecimalNumber`
formatter and parameters on one typeset node, until V6's class takes its place. A
negative number under a line labelled straight below or above is shifted by half its
minus sign's width, as Manim aligns it: read as the first character's width when the
number has parts, else as the width of that character typeset alone at the number's
size.

**Identity (Z4).** The parts a number line makes are keyed from its key: its tip
`child_key("tip")` (V4's `add_tip`), each tick `"tick<i>"`, each number `"number<i>"`
and each label `"label<i>"`, counted over the line's life so a second `add_numbers`
takes new keys. A label the author passes in keeps its own key.

**Placed ends, cached.** Every conversion reads the line's placed ends (`get_start`,
`get_end`), and V3's reads recompute them from the points and the chain of owners each
time. A line keeps the last ends it read while they are numbers, with what they are a
function of (`_placement_state`): the line, its tips and their nodes, each node's
authored transform and parent, the points' bytes, and the owners up the chain with
their nodes' transforms. Objects are held by weak reference and match only while alive
(a collected one is a miss, whatever takes its id); a node's authored values are held
whole and match by identity (every write stores a new object); the points match by
bytes (an edit may change them in place). A read whose state is the same takes the kept
ends; anything else reads afresh. The refusals an uncached read makes
(`_refuse_point_reads`) change only with a family's members, which V3's count of
membership changes (`handle.MEMBERSHIP`) follows, so the state holds it. A view
(`.animate`, `.live`) never takes them. `ends_cache(False)` turns the cache off (the
differential test, `tests/test_ends_cache.py`).
"""

from __future__ import annotations

import contextlib
import weakref
from decimal import Decimal

import numpy as np

from palladion.expr import Expr
from palladion.geometry.arc import TipableVMobject
from palladion.geometry.line import Line
from palladion.mobject import Mobject, Typeset, VGroup, as_point
from palladion.mobject.handle import MEMBERSHIP, is_view
from palladion.mobject.in_frame import keeps_with_it
from palladion.mobject.membership import owner_of
from palladion.mobject import stepping as _stepping
from palladion.mobject.stepping import CALL
from palladion.mobject.owner import Owner
from palladion.mobject.placement import Placement
from palladion.mobject.plain_reads import HOOK
from palladion.mobject.vmobject import VMobject
from palladion.theme.constants import DEFAULT_ARROW_TIP_LENGTH, DOWN, LEFT, MED_SMALL_BUFF, ORIGIN, OUT, RIGHT, UP
from palladion.theme.default import current_theme

from . import _fit
from ._values import (contains_expr, difference, dot, expr_batch, has_expr, interpolate, merge_dicts_recursively,
                      normalize)
from .live_range import LiveRange
from .numbers import InWords, beside, decimal_number, resize
from .scale import LinearBase, LogBase

_IN_CALL = False  # this module's hint that a stepped bake's call is active (`stepping.register`)
_stepping.register(globals())


def _math_tex():
    from palladion.tex import MathTex

    return MathTex


_ON = [True]
HITS = [0]  # reads the cache served (the differential test asks that it served)
_ENDS: weakref.WeakKeyDictionary = weakref.WeakKeyDictionary()  # line -> [state, start, end]
_TRANSFORM = ("translation", "rotation", "angle", "scale")  # read through `Node.stored`: the object each write replaces
ref = weakref.ref


@contextlib.contextmanager
def ends_cache(on: bool):
    """Turns the cache of number lines' placed ends on or off inside the block."""
    was, _ON[0] = _ON[0], on
    try:
        yield
    finally:
        _ON[0] = was


def _defining(cls, name: str):
    for k in cls.__mro__:
        if name in k.__dict__:
            return k
    return None


# What a placed end is read through: a class that reaches any of these through other
# code than the line's or a plain path's reads ends the cache can't follow.
_READS = ("_refuse_point_reads", "throw_error_if_no_points", "has_points", "has_no_points", "get_num_points",
          "_scene_groups", "_point_groups", "_view", "_points", "_T", "_carries", "_geometry_children", "_base_box",
          "_refuses_point_reads", "_owns_members", "__iter__", "split", "submobjects", "_submobjects", "__contains__",
          "__eq__")
_PLAIN: dict = {}


def _plain(cls, line: bool) -> bool:
    got = _PLAIN.get((cls, line))
    if got is None:
        if line:  # and its tips are the instance's own attributes, as the state reads them
            names = _READS + ("get_start", "get_end", "has_tip", "has_start_tip", "tip", "start_tip")
            got = all(_defining(cls, n) is _defining(NumberLine, n) for n in names)
        else:
            got = (issubclass(cls, VMobject) and _defining(cls, "get_start") is Placement
                   and all(_defining(cls, n) is _defining(VMobject, n) for n in _READS))
        _PLAIN[(cls, line)] = got
    return got


def _plain_owner(cls) -> bool:
    got = _PLAIN.get((cls, "owner"))
    if got is None:
        got = _PLAIN[(cls, "owner")] = (_defining(cls, "_member_groups") is Owner
                                         and _defining(cls, "_member_read") is Owner)
    return got


def _handle_state(h, out: list, line: bool) -> bool:
    """Appends what `h`'s own placed points are a function of (V3's `_scene_groups` of a
    plain path, through `member_read` and `to_scene`): the handle, its node, its points'
    bytes, the node's authored transform (each object the node stores, which every write
    replaces: `frame.authored`), and up the chain each parent node and owner, with a
    rigid owner's transform. False where that is not followed."""
    d = h.__dict__
    if not _plain(type(h), line) or "_equation" in d or d.get("_lazy"):
        return False
    node, pts = h.node, d.get("_pts")
    if node is None or not isinstance(pts, np.ndarray) or pts.dtype != np.float64:
        return False
    st = node.stored
    out += (ref(h), ref(node), pts.tobytes(), *map(st, _TRANSFORM))
    while True:
        parent = node.parent
        o = None if parent is None else owner_of(h)
        if o is None:
            out += (None if parent is None else ref(parent), None)
            return True
        if not _plain_owner(type(o)):
            return False
        out += (ref(parent), ref(o), o.RIGID)
        h, node = o, o.node
        if o.RIGID:
            out += tuple(map(node.stored, _TRANSFORM))


def _placement_state(line) -> list | None:
    """What `line`'s placed ends are a function of, or None when it is not one the cache
    follows: the count of membership changes (`handle.MEMBERSHIP`: a refusal a read makes
    changes only with the family), its tips as `has_tip` reads them (the attributes and the
    members), then the line and each tip by `_handle_state`."""
    d = line.__dict__
    tip, start_tip = d.get("tip"), d.get("start_tip")
    out = [MEMBERSHIP[0], None if tip is None else ref(tip), None if start_tip is None else ref(start_tip),
           *map(ref, d.get("_submobjects", ())), None]
    if not _handle_state(line, out, True):
        return None
    for t in (tip, start_tip):
        if t is not None and not _handle_state(t, out, False):
            return None
    return out


def _holds_no_expr(state: list) -> bool:
    """Whether a state holds no expression (an authored value of a tip the read did not
    use may: one that reads another node would keep its owners alive in the cache)."""
    return not any(type(v) is tuple and any(isinstance(c, Expr) for c in v) for v in state)


def _same_state(a: list, b: list) -> bool:
    """Two states are one: the same objects (a weak reference to a live one), the same
    bytes, the same count."""
    if len(a) != len(b) or a[0] != b[0]:
        return False
    for i in range(1, len(a)):
        x, y = a[i], b[i]
        if x is not y and not (type(x) is ref and type(y) is ref and x() is y() and x() is not None
                               or type(x) is bytes and x == y):
            return False
    return True


@keeps_with_it
class NumberLine(Line):
    """A number line with ticks, an optional tip and numbers (Manim's `NumberLine`).

    `within=area` (an area of a `Grid`) lays it along the middle of the area, as long as its
    numbers and tip let it be, in place of `length`; given a range of two numbers it then
    chooses a round step whose numbers do not touch:

        P.NumberLine((0, .3679), within=page.area("line"), include_numbers=True)

    `font=`, as `P.Text` takes it, sets the numbers in a text's face; they are an equation's without.

    Give a LiveRange in place of the pair to zoom without enlarging the numbers.
    Its n2p(value) follows the range; a Dot there fades as it leaves the line."""

    # What a fit (`_fit.py`) sets: the values ticked in place of every step, how far the line
    # runs on past the end of its range (in the range's units), and, for a line fitted to an
    # area, the form that asks for numbers.
    _ticked = None
    _over = 0.0
    _fitted = None

    def __init__(self, x_range=None, length: float | None = None, unit_size: float = 1, include_ticks: bool = True,
                 tick_size: float = 0.1, numbers_with_elongated_ticks=None, longer_tick_multiple: int = 2,
                 exclude_origin_tick: bool = False, rotation: float = 0, stroke_width: float = 2.0,
                 include_tip: bool = False, tip_width: float = DEFAULT_ARROW_TIP_LENGTH,
                 tip_height: float = DEFAULT_ARROW_TIP_LENGTH, tip_shape=None, include_numbers: bool = False,
                 font_size: float = 36, label_direction=DOWN, label_constructor=None, scaling=None,
                 line_to_number_buff: float = MED_SMALL_BUFF, decimal_number_config: dict | None = None,
                 numbers_to_exclude=None, numbers_to_include=None, *, within=None, font=None, _plan=None, **kwargs):
        if numbers_to_exclude is None:
            numbers_to_exclude = []
        if numbers_with_elongated_ticks is None:
            numbers_with_elongated_ticks = []
        self.font = font
        if label_constructor is None:
            face = current_theme().number_font if font is None else font
            label_constructor = _math_tex() if face is None else InWords(face, by_theme=font is None)
        if scaling is None:
            scaling = LinearBase()
        fit = None
        view = x_range if isinstance(x_range, LiveRange) else None
        if view:
            view._check(scaling)
            x_range = view.stops[0]
        if within is not None or view:
            config = dict(
                scaling=scaling, include_ticks=include_ticks, tick_size=tick_size,
                numbers_with_elongated_ticks=numbers_with_elongated_ticks, longer_tick_multiple=longer_tick_multiple,
                rotation=rotation, stroke_width=stroke_width, include_tip=include_tip, tip_width=tip_width,
                tip_height=tip_height, include_numbers=include_numbers, font_size=font_size,
                label_direction=label_direction, label_constructor=label_constructor,
                line_to_number_buff=line_to_number_buff, decimal_number_config=decimal_number_config,
                numbers_to_include=numbers_to_include, font=self.font)
            if within is not None:
                fit = self._fit_within(within, x_range, length, rotation, numbers_to_exclude, config, view)
                _plan, = fit.plans
            else:
                length = length or (x_range[1] - x_range[0]) * unit_size
                _plan = view._plan("NumberLine", "x_range", int(bool(rotation)), x_range, config,
                                   include_numbers if numbers_to_include is None else numbers_to_include,
                                   exclude=numbers_to_exclude, length=length)
        if _plan is not None:
            x_range, length = _plan.terms, _plan.length + _plan.over
            self._over = _plan.over * (x_range[1] - x_range[0]) / _plan.length
            self._ticked = _plan.ticked
        if x_range is None:
            r = current_theme().frame_x_radius
            x_range = [round(-r), round(r), 1]
        elif len(x_range) == 2:
            x_range = [*x_range, 1]
        self._own_decimals = "num_decimal_places" not in (decimal_number_config or {})  # its author gave none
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
        if _plan is not None:  # at the scene's size from the start: floats lose it in large data
            super().__init__(self.length * LEFT / 2, self.length * RIGHT / 2, stroke_width=stroke_width, **kwargs)
            self.unit_size = self.get_unit_size()
        else:
            super().__init__(self.x_range[0] * RIGHT, self.x_range[1] * RIGHT, stroke_width=stroke_width, **kwargs)
            self._size_to_length()

        if self.include_tip:
            self.add_tip(tip_length=self.tip_height, tip_width=self.tip_width, tip_shape=tip_shape)
            self.tip.set_stroke(self.stroke_color, self.stroke_width)

        if self.include_ticks:
            self.add_ticks()

        self.rotate(self.rotation)
        if _plan is not None:
            self._add_planned(_plan)
        elif self.include_numbers or self.numbers_to_include is not None:
            if self.scaling.custom_labels:
                tick_range = self.get_tick_range()
                custom_labels = self._custom_labels(tick_range, unit_decimal_places=decimal_number_config.get(
                    "num_decimal_places", self._decimal_places_from_step(self.x_range[2])))
                self.add_labels(dict(zip(tick_range, custom_labels, strict=True)))
            else:
                self.add_numbers(x_values=self.numbers_to_include, excluding=self.numbers_to_exclude,
                                 font_size=self.font_size)
        if fit is not None:
            self.shift(fit.start() - self.get_start())
            self._fitted = "NumberLine(within=..., include_numbers=True), or numbers_to_include=[...]"

        if view:
            self._follow(_plan, fit)

    @staticmethod
    def _fit_within(area, x_range, length, rotation, exclude, config: dict, view=None) -> _fit.LineFit:
        """The fit of a line `within=` an area: see `_fit.py`."""
        says = "NumberLine(within=...)"
        _fit.check_area(area, says)
        if length is not None:
            raise TypeError(f"{says}: the area gives the line its length, and length={length!r} was given too: "
                            "leave one out")
        up = abs(rotation - np.pi / 2) < 1e-9
        if rotation and not up:
            raise ValueError(f"{says}: a line fitted to an area runs across it or up it (rotation=90 * DEGREES), not "
                             f"at rotation={rotation!r}: give it a length, and turn and place it")
        if x_range is None:
            r = current_theme().frame_x_radius
            x_range = [round(-r), round(r)]
        listed, wanted = config["numbers_to_include"], config["include_numbers"]
        wanted = wanted if callable(wanted) else bool(wanted)
        plan = _fit.Plan if view is None else view._plan
        return _fit.LineFit(says, [plan(
            says, "x_range", int(up), x_range, config, wanted if listed is None else list(listed),
            exclude=exclude, choose=_fit.chooses(x_range), smaller="font_size=...")], area)

    def _size_to_length(self) -> None:
        if self.length:
            self.set_length(self.length)
            self.unit_size = self.get_unit_size()
        else:
            self.scale(self.unit_size)
        self.center()

    def _add_planned(self, plan) -> None:
        """Adds the numbers a fit made and measured, as `self.numbers` (or `self.labels`)."""
        if plan.numbers is False:
            return
        role = "label" if plan.named or plan.write is not None or self.scaling.custom_labels else "number"
        for label in plan.labels:
            if label.mob.key is None:
                label.mob.node.key = self._part_key(role)
            label.mob.shift(self.number_to_point(label.value) - label.point)
        made = VGroup(*(label.mob for label in plan.labels))
        self.add(made)
        setattr(self, f"{role}s", made)

    def _refuse_late(self, what: str) -> None:
        if self._fitted is not None:
            raise ValueError(f"{what}: this axis was sized to its area with the labels it was made with, and has no "
                             f"room for more: ask for them there, {self._fitted}")

    def _scaled(self, values, **kwargs) -> list:
        """The scaling's own labels for `values`, in the line's font where it has one."""
        if isinstance(self.scaling, LogBase) and isinstance(self.label_constructor, InWords):
            kwargs["mob_class"] = self.label_constructor
        return list(self.scaling.get_custom_labels(values, **kwargs))

    def _custom_labels(self, tick_range, **kwargs) -> list:
        """The scaling's own labels for `tick_range`, each keyed as this line's next label."""
        labels = self._scaled(tick_range, **kwargs)
        for label in labels:
            label.node.key = self._part_key("label")
            self._dressed(label, True)
        return labels

    def _dressed(self, label, coloured: bool = False):
        """`label`, which stands for a number, with the look `decimal_number_config` gives the numbers: its background
        and its paint order, and with `coloured` its colour."""
        given = self.decimal_number_config
        if coloured and given.get("color") is not None:
            label.set_color(given["color"])
        if given.get("z_index") is not None:
            label.z_index = given["z_index"]
        if given.get("include_background_rectangle") and getattr(label, "background_rectangle", None) is None:
            label.add_background_rectangle()
            label.background_rectangle.z_index = label.z_index
        return label

    def _part_key(self, role: str) -> str | None:
        """The key of the next part in `role` this line makes: `<key>.<role><i>`."""
        i = self._made.get(role, 0)
        self._made[role] = i + 1
        return self.child_key(f"{role}{i}")

    # -- turning ------------------------------------------------------------------------
    def rotate_about_zero(self, angle: float, axis=OUT, **kwargs) -> NumberLine:
        return self.rotate_about_number(0, angle, axis, **kwargs)

    def rotate_about_number(self, number: float, angle: float, axis=OUT, **kwargs) -> NumberLine:
        return self.rotate(angle, axis, about_point=self.n2p(number), **kwargs)

    # -- ticks --------------------------------------------------------------------------
    def add_ticks(self) -> None:
        """Adds the ticks, as `self.ticks`."""
        made = []
        elongated_tick_size = self.tick_size * self.longer_tick_multiple
        elongated_tick_offsets = np.array(self.numbers_with_elongated_ticks) - self.x_min
        angle = self.get_angle()  # the line does not turn while its ticks are made
        near = min(1e-8, 1e-3 * abs(self.x_step))  # numpy's, which is many steps of a fine range
        for x in self.get_tick_range():
            size = self.tick_size
            if np.any(np.isclose(x - self.x_min, elongated_tick_offsets, atol=near)):
                size = elongated_tick_size
            made.append(self._tick(x, size, self._part_key("tick"), angle))
        ticks = VGroup(*made)  # one membership change, not one per tick
        self.add(ticks)
        self.ticks = ticks

    def get_tick(self, x: float, size: float | None = None) -> Line:
        """A tick at `x`, of half-length `size` (the line's `tick_size` by default)."""
        return self._tick(x, size, None)

    def _tick(self, x, size, key, angle=None, *, point=None) -> Line:
        if size is None:
            size = self.tick_size
        result = Line(size * DOWN, size * UP, key=key)
        if angle is None:
            angle = self.get_angle()
        if point is None:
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

    def get_tick_marks(self) -> VGroup:
        return self.ticks

    def get_tick_range(self) -> np.ndarray:
        """The values the ticks (and by default the numbers) stand at: from zero outward
        when the range holds zero, else from its lower end, by its step."""
        if self._range_view is not None:
            raise ValueError("NumberLine.get_tick_range: the ticks of a LiveRange change on screen. "
                             "Place marks with n2p(value), or read the range's low and high as expressions")
        if self._ticked is not None:
            return self.scaling.function(np.array(self._ticked, dtype=float))
        x_min, x_max, x_step = self.x_range
        slack = min(1e-6, 1e-3 * x_step)  # Manim's, which is many steps of a fine range
        if not self.include_tip:
            x_max = max(x_max + slack, np.nextafter(x_max, np.inf))
        if x_min < x_max < 0 or x_max > x_min > 0:
            tick_range = np.arange(x_min, x_max, x_step)
        else:
            start_point = 0
            if self.exclude_origin_tick:
                start_point += x_step
            x_min_segment = np.arange(start_point, np.abs(x_min) + slack, x_step) * -1
            x_max_segment = np.arange(start_point, x_max, x_step)
            tick_range = np.sort(np.concatenate((x_min_segment, x_max_segment)))  # np.unique, which loads numpy.ma
            tick_range = tick_range[np.concatenate(([True], tick_range[1:] != tick_range[:-1]))[:tick_range.size]]
        return self.scaling.function(tick_range)

    # -- placed ends (cached: the module's docstring) -------------------------------------
    def get_start(self):
        return self._end(1)

    def get_end(self):
        return self._end(2)

    def _end(self, i: int):
        """The placed start (`i` 1) or end (2), as `TipableVMobject` reads it, kept for the
        line's state while it is a number."""
        read = TipableVMobject.get_end if i == 2 else TipableVMobject.get_start
        # a baked call's ends are the frame's: never kept
        if not _ON[0] or is_view(self) or _IN_CALL and CALL.get() is not None:
            return read(self)
        state = _placement_state(self)
        if state is None:
            return read(self)
        kept = _ENDS.get(self)
        if kept is not None and not _same_state(kept[0], state):
            kept = None
        if kept is not None and kept[i] is not None:
            HITS[0] += 1
            return kept[i].copy()
        value = read(self)
        if type(value) is np.ndarray and value.dtype == np.float64 and _holds_no_expr(state):
            after = _placement_state(self)  # a read that changed what it reads keeps nothing
            if after is not None and _same_state(state, after):
                if kept is None:
                    kept = _ENDS[self] = [state, None, None]
                kept[i] = value.copy()
        return value

    def _ends_of_numbers(self):
        """The placed start and end, where both are kept for the line as it stands: one look at it in place of one
        for each read of each. None where they are not, or a read of them is to be answered otherwise."""
        if (not _ON[0] or _IN_CALL or HOOK[0] is not None or "_guard_plain_read" in self.__dict__ or is_view(self)
                or self._range_view is not None or type(self).number_to_point is not NumberLine.number_to_point):
            return None
        kept = _ENDS.get(self)
        if kept is None or kept[1] is None or kept[2] is None:
            return None
        state = _placement_state(self)  # None, too, where its class reads its ends its own way
        if state is None or not _same_state(kept[0], state):
            return None
        HITS[0] += 2
        return kept[1], kept[2]

    _range_view = None

    def _follow(self, plan, fit):
        view = plan.view
        self._range_view = view
        lo, hi, _ = self.x_range
        self._data_fraction = (hi - lo) / (hi - lo + self._over)
        cross = min(max(0., lo), hi) if plan.cross is None else plan.cross
        self._cross_at = (cross - lo) / (hi - lo + self._over)
        self.x_range = (view.low, view.high)
        self.x_step = None
        self.x_min, self.x_max = view.low, view.high
        self.unit_size = self.get_unit_size()
        self._fitted = "LiveRange with include_numbers=True"
        plan.draw(self, fit)

    def _live_crossing(self):
        return interpolate(self.get_start(), self.get_end(), self._cross_at)

    # -- conversions --------------------------------------------------------------------
    def number_to_point(self, number):
        """The scene point of `number` (or a column of points for a list of numbers), on
        the line wherever it now is; an expression gives a point that follows it."""
        if self._range_view is not None and (isinstance(number, Expr) or np.ndim(number) == 0):
            alpha = (number - self.x_min) / (self.x_max - self.x_min)
            point = interpolate(self.get_start(), self.get_end(), alpha * self._data_fraction)
            point._plot_opacity = self._visibility(alpha)
            return point
        if isinstance(number, Expr):
            number = self.scaling.inverse_function(number)
            alpha = (number - self.x_range[0]) / (self.x_range[1] - self.x_range[0] + self._over)
            return interpolate(self.get_start(), self.get_end(), alpha)
        if np.ndim(number) > 0 and (contains_expr(number) or self._moved_by_expr()):
            # Manim's shape, a row per number, each converted alone.
            return expr_batch([list(self.number_to_point(n if isinstance(n, Expr) else float(n)))
                               for n in np.asarray(number, dtype=object).reshape(-1)])
        return self._point_between(number, self.get_start(), self.get_end())

    def _point_between(self, number, start, end):
        """`number_to_point` of numbers, on the line from `start` to `end`."""
        number = np.asarray(number)
        scalar = number.ndim == 0
        number = self.scaling.inverse_function(number)
        alphas = (number - self.x_range[0]) / (self.x_range[1] - self.x_range[0] + self._over)
        alphas = float(alphas) if scalar else np.vstack(alphas)
        return interpolate(start, end, alphas)

    def _visibility(self, alpha):
        # Endpoint marks stay solid; fade over a tenth of a scene unit just beyond.
        outside = np.maximum(0., np.maximum(-alpha, alpha - 1.))
        return np.maximum(0., 1. - outside * (10. * self.get_length() * self._data_fraction))

    def point_to_number(self, point):
        """The number at the projection of `point` on the line; an expression where the
        point holds one."""
        if np.ndim(point) == 2 and (contains_expr(point) or self._moved_by_expr()):
            # Manim's shape, a number per point, each converted alone.
            return expr_batch([self.point_to_number(as_point(row, "p2n")) for row in point])
        if np.shape(point) == (2,):
            point = as_point(point, "p2n")
        if not has_expr(point):
            point = np.asarray(point)
        start, end = self.get_start_and_end()
        along = difference(end, start)
        unit_vect = normalize(along)
        offset = difference(point, start) if has_expr(point) or has_expr(start) else point - start
        proportion = dot(offset, unit_vect) / np.dot(along, unit_vect)
        if self._range_view is not None:
            return self.x_min + (self.x_max - self.x_min) * (proportion / self._data_fraction)
        if isinstance(self.scaling, LinearBase):
            if self._over:
                return self.x_min + proportion * (self.x_max - self.x_min + self.scaling.function(self._over))
            return interpolate(self.x_min, self.x_max, proportion)
        # A scaled axis: the value drawn at that proportion, so p2n inverts n2p. (The
        # pinned Manim interpolates between the scaled ends, which on a logarithmic
        # axis is not the number drawn there.)
        return self.scaling.function(interpolate(self.x_range[0], self.x_range[1] + self._over, proportion))

    def n2p(self, number):
        return self.number_to_point(number)

    def p2n(self, point):
        return self.point_to_number(point)

    def _moved_by_expr(self) -> bool:
        return self._range_view is not None or has_expr(self.get_start()) or has_expr(self.get_end())

    def get_vector(self) -> np.ndarray:
        """End minus start: constant however an expression moved the line."""
        return difference(self.get_end(), self.get_start())

    def get_length(self) -> float:
        start, end = self.get_start_and_end()
        return float(np.linalg.norm(difference(start, end)))

    def get_unit_size(self) -> float:
        if self._range_view is not None:
            return self.get_length() * self._data_fraction / (self.x_max - self.x_min)
        return self.get_length() / (self.x_range[1] - self.x_range[0] + self._over)

    def get_unit_vector(self) -> np.ndarray:
        return super().get_unit_vector() * self.unit_size

    def __matmul__(self, other):
        return self.n2p(other)

    def __rmatmul__(self, other):
        if isinstance(other, Mobject):
            other = other.get_center()
        return self.p2n(other)

    # -- numbers and labels -------------------------------------------------------------
    def get_number_mobject(self, x: float, direction=None, buff: float | None = None, font_size: float | None = None,
                           label_constructor=None, **number_config):
        """The number `x` placed beside the line at `x` (Manim's `DecimalNumber`, as
        `plot.numbers.decimal_number` makes it)."""
        return self._number_mobject(x, direction, buff, font_size, label_constructor, None, **number_config)

    def _number_mobject(self, x, direction, buff, font_size, label_constructor, key, **number_config):
        number_config_merged = merge_dicts_recursively(self.decimal_number_config, self._in_full([x], number_config))
        if direction is None:
            direction = self.label_direction
        if buff is None:
            buff = self.line_to_number_buff
        if font_size is None:
            font_size = self.font_size
        if label_constructor is None:
            label_constructor = self.label_constructor
        face = {k: number_config_merged.pop(k) for k in ("font", "weight", "slant") if k in number_config_merged}
        if face:
            label_constructor = InWords(**{"font": self.font, **face})
        label_constructor = beside(label_constructor, number_config_merged.get("unit"))
        num_mob = decimal_number(x, font_size=font_size, mob_class=label_constructor, key=key,
                                 **number_config_merged)
        num_mob.next_to(self.number_to_point(x), direction=direction, buff=buff)
        if x < 0 and self.label_direction[0] == 0:
            # Align without the minus sign
            num_mob.shift(_leading_width(num_mob, label_constructor, font_size) * LEFT / 2)
        return num_mob

    def _in_full(self, values, given: dict) -> dict:
        """`given` with the decimals `values` need, where the author gave none and the line's own
        are fewer: Manim counts its step's, and writes .5, 1.5 and 2.5 at a step of 1 as 0, 2, 2."""
        if not self._own_decimals or "num_decimal_places" in given or type(self.scaling) is not LinearBase \
                or not all(isinstance(v, (int, float, np.number)) for v in values):
            return given
        near = self.x_step or max((abs(v) for v in values), default=1.0) or 1.0
        places = _fit._places(values, near)
        return {**given, "num_decimal_places": places} if places > self.decimal_number_config.get("num_decimal_places", 2) \
            else given

    def get_number_mobjects(self, *numbers: float, **kwargs) -> VGroup:
        if len(numbers) == 0:
            numbers = self.default_numbers_to_display()
        kwargs = self._in_full(numbers, kwargs)
        return VGroup([self.get_number_mobject(number, **kwargs) for number in numbers])

    def default_numbers_to_display(self) -> list:
        """The numbers shown when none are named: the tick values less `numbers_to_exclude`.
        (The pinned Manim calls this method and defines it nowhere, so its
        `get_number_mobjects()` and `get_labels()` raise AttributeError; this is the
        set `add_numbers` shows by default.)"""
        return [x for x in self.get_tick_range() if x not in self.numbers_to_exclude]

    def get_labels(self) -> VGroup:
        return self.get_number_mobjects()

    def add_numbers(self, x_values=None, excluding=None, font_size: float | None = None, label_constructor=None,
                    **kwargs) -> NumberLine:
        """Adds a number at each of `x_values` (the tick values by default) less
        `excluding`, as `self.numbers`."""
        self._refuse_late("add_numbers")
        if x_values is None:
            x_values = self.get_tick_range()
        if excluding is None:
            excluding = self.numbers_to_exclude
        if font_size is None:
            font_size = self.font_size
        if label_constructor is None:
            label_constructor = self.label_constructor
        x_values = [x for x in x_values if x not in excluding]
        kwargs = dict(self._in_full(x_values, kwargs))
        direction, buff = kwargs.pop("direction", None), kwargs.pop("buff", None)
        made = [self._number_mobject(x, direction, buff, font_size, label_constructor, self._part_key("number"),
                                     **kwargs) for x in x_values]
        numbers = VGroup(*made)
        self.add(numbers)
        self.numbers = numbers
        return self

    def add_labels(self, dict_values: dict, direction=None, buff: float | None = None, font_size: float | None = None,
                   label_constructor=None) -> NumberLine:
        """Adds the label of each value of `dict_values` at its key, as `self.labels`: a
        mobject as it is, else made by `label_constructor` from the value's string."""
        self._refuse_late("add_labels")
        direction = self.label_direction if direction is None else direction
        buff = self.line_to_number_buff if buff is None else buff
        font_size = self.font_size if font_size is None else font_size
        if label_constructor is None:
            label_constructor = self.label_constructor
        labels = VGroup()
        for x, label in dict_values.items():
            if isinstance(label, str) and label_constructor is _math_tex():
                label = _tex(label, self._part_key("label"))
            elif not (isinstance(label, Mobject) and label._VECTOR):
                label = self._create_label_tex(label, label_constructor, key=self._part_key("label"))
            if hasattr(label, "font_size"):
                assert isinstance(label, Typeset), label
                resize(label, font_size)
            else:
                raise AttributeError(f"{label} is not compatible with add_labels.")
            label.next_to(self.number_to_point(x), direction=direction, buff=buff)
            labels.add(label)
        self.labels = labels
        self.add(labels)
        return self

    def _create_label_tex(self, label_tex, label_constructor=None, **kwargs):
        """`label_tex` if it is already a mobject, else `label_constructor` of its string."""
        if isinstance(label_tex, Mobject) and label_tex._VECTOR:
            return label_tex
        if label_constructor is None:
            label_constructor = self.label_constructor
        if isinstance(label_tex, str):
            return label_constructor(label_tex, **kwargs)
        if isinstance(label_tex, Expr):
            # A value's number, never its printed tree: a varying one raises its
            # diagnostic here, as formatting it would (C3 AD3).
            label_tex = float(label_tex)
        return label_constructor(str(label_tex), **kwargs)

    @staticmethod
    def _decimal_places_from_step(step) -> int:
        step_str = str(step)
        if "e-" in step_str:  # 2e-05, where Manim counts no places and shows every number as 0
            return -Decimal(step_str).as_tuple().exponent
        if "." not in step_str:
            return 0
        return len(step_str.split(".")[-1])


def _tex(text: str, key: str | None):
    """Manim's `Tex(text)`, which `add_labels` makes of a string: V6's class."""
    from palladion import vocabulary

    Tex = getattr(vocabulary, "Tex", None)
    if Tex is None:
        raise NotImplementedError("NumberLine.add_labels of a string makes a Tex, which waits for V6: pass a MathTex "
                                  "or Text of it instead")
    return Tex(text, key=key)


def _leading_width(num_mob, mob_class, font_size: float) -> float:
    """The width of a number's first character (its minus sign), as Manim reads
    `num_mob[0].width`.

    A typeset handle (V3's `Typeset`) is never asked for its members: reading them
    (`submobjects`, `len`, `bool`, `[0]`) makes a lazy equation ask the provider for its
    structure and declare its glyphs. Its first character is typeset alone, with the
    same class at the same size, which asks only for an ink box, as any placement of a
    typeset handle does; that width equals the first glyph's (the goldens pin it). The
    first character is read from the string as written: `tex_string` where the handle
    has it (a `Tex` node's source is the composed TeX, whose first character is not the
    sign), else the node's source. Anything else is a group whose members exist: its
    first member's width, as Manim's.

    When V6's `DecimalNumber` is what `plot.numbers.decimal_number` returns, its members
    exist from construction and `num_mob[0].width` is Manim's own read again: this branch
    must then ask whether the handle's members already exist (V6's `glyphs_declared`, or
    what its number class answers) before taking the typeset-alone route; that test may
    be V3's `palladion.mobject.membership.members_now(h)` once it is on this base."""
    if isinstance(num_mob, Typeset):
        written = getattr(num_mob, "tex_string", None) or num_mob.node.source
        return mob_class(written[0], font_size=font_size).width
    return num_mob[0].width


class UnitInterval(NumberLine):
    """The interval from 0 to 1 in tenths, its ends' ticks longer (Manim's `UnitInterval`)."""

    def __init__(self, unit_size: float = 10, numbers_with_elongated_ticks: list | None = None,
                 decimal_number_config: dict | None = None, **kwargs):
        numbers_with_elongated_ticks = [0, 1] if numbers_with_elongated_ticks is None else numbers_with_elongated_ticks
        decimal_number_config = ({"num_decimal_places": 1} if decimal_number_config is None
                                 else decimal_number_config)
        super().__init__(x_range=(0, 1, 0.1), unit_size=unit_size,
                         numbers_with_elongated_ticks=numbers_with_elongated_ticks,
                         decimal_number_config=decimal_number_config, **kwargs)


__all__ = ["NumberLine", "UnitInterval"]

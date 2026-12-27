"""`P.ColorBar`: the key of a `P.ColorScale`, a strip of its colours with ticks and numbers as an axis has, or for a scale of
names a patch with its word for each.

**A range that moves.** The numbers of a bar are typeset as the script runs, so it has to know the ranges its scale comes to:
the scale keeps each range it is given (`ColorScale.range`) and tells its bars, `ranges=` says those that nothing gives (a range
that follows a value). From the second on a bar has every round number of the way between them, each at the place its value has at
every moment and as strong as there is room for its step: the steps hand over to each other as those of a `LiveRange` do,
whose rules these are. All of it is a function of the scale's range as it is at the moment, and of nothing else: a bar made
after its scale has moved is as one made before, and what stands does so however long the range stays there.

A range that is turned round, from (0, 10) to (10, 0), has no width for a moment. Every value then has the middle of the scale,
as `ColorScale` says, and of the numbers only the one that is the whole range stands, if it is a round one.

**Its box** is then a room (`layout.rooms.Room`), as a `Readout`'s is: the strip, what stands over it, and its numbers where the
ranges it comes to rest at have them. No number that comes or goes on the way changes it."""

from __future__ import annotations

import math
import weakref
from typing import NamedTuple

import numpy as np

from palladion import expr as X
from palladion.core import Group as _CoreGroup
from palladion.expr import Expr
from palladion.geometry import Line, Rectangle, RoundedRectangle
from palladion.layout.rooms import Room, corners
from palladion.mobject import VGroup
from palladion.mobject.copying import LATER, SHADOW
from palladion.mobject.frame import frame_of
from palladion.mobject.handle import Mobject, is_taken, settling, take_with
from palladion.mobject.membership import held
from palladion.mobject.owner import Owner
from palladion.paint.gradients import LinearGradient, Stop
from palladion.scale import ColorScale, _refuse
from palladion.text import Text
from palladion.theme.colors import ManimColor
from palladion.theme.constants import DL, DOWN, LEFT, RIGHT, UP, UR

from . import _fit
from .live_range import _graduations, _rise
from .regions import at_base

FEWER = 6  # than so many intervals lie between the numbers of a bar, and less where they would touch
TICK, FINE, POWER = .09, .045, .065  # how far a mark stands out: a number's, one between two numbers, a power of ten that has none
GAP = .09  # between a mark and its number
TITLE = .24  # between the strip and the line of the words over it
APART = .45  # between two names in a row
_BY_RATIO = ((1.,), (1., 2., 5.), (1., 2., 3., 5., 7.), (1., 1.5, 2., 3., 4., 5., 7.),
             (1., 1.2, 1.5, 2., 2.5, 3., 3.5, 4., 5., 6., 7., 8., 9.))  # each has those before it


class _Even:
    """Round numbers of 1, 2 and 5 times powers of ten, over a route of ranges (`live_range`)."""

    def __init__(self, stops):
        ways = [tuple(sorted(s)) for s in stops]
        self.of = {v: (step, k) for v, (_, step, k) in _graduations((*ways, ways[-1])).items()}  # of a turned one, as of one that stays
        self.levels = sorted({step for step, _ in self.of.values()}, key=lambda s: -s[0] * 10. ** s[1])

    def level(self, v):
        return self.of[v][0]

    @staticmethod
    def gap(level) -> float:
        return level[0] * 10. ** level[1]

    @staticmethod
    def span(M, low, high):
        return _size(M, high - low)

    @staticmethod
    def far(M, v, low):
        return v - low

    def strength(self, M, v, on):
        if v not in self.of:  # of an earlier route
            return 0.
        (digit, power), k = self.of[v]
        much = on.get((digit, power), 0.)
        # Halves go before the first fifth comes, so what stands there is evenly spaced at every moment (`live_range._Shown`).
        if digit == 5 and k % 2:
            return much * M.maximum(1 - 2 * on.get((2, power), 0.), on.get((1, power), 0.))
        return M.maximum(0., 2 * much - 1.) if digit == 2 else much


class _ByRatio:
    """Round numbers spaced by ratio: every so many powers of ten, then what lies between two of them."""

    def __init__(self, stops):
        self.sign = math.copysign(1, stops[0][0])
        low, high = (f(abs(v) for s in stops for v in s) for f in (min, max))
        least = min(abs(math.log10(b / a)) for a, b in stops)
        first, last = math.floor(math.log10(low) + 1e-9), math.ceil(math.log10(high) - 1e-9)
        every = [2 ** k for k in range(12, 0, -1) if 2 ** k <= last - first]
        # Powers of ten alone where three of them lie in every range, else the first of which two or more do.
        powers = min(len(self._gaps((1.,), *sorted(map(abs, s)))) for s in stops)
        finest = 0 if powers >= 2 else next((k for k, of in enumerate(_BY_RATIO) if k and 2 * max(self._gaps(of, 1., 10.)) <= least + 1e-9),
                                            len(_BY_RATIO) - 1)
        self.levels = [*((n, 0) for n in every), *((1, k) for k in range(finest + 1))]
        self.of = {}
        for e in range(first, last + 1):
            for m in _BY_RATIO[finest]:
                v = float(f"{m:g}e{e}")
                if low * (1 - 1e-9) <= v <= high * (1 + 1e-9):
                    k = next(k for k, of in enumerate(_BY_RATIO) if m in of)
                    self.of[self.sign * v] = (next((n for n in every if e % n == 0), 1) if m == 1 else 1, k)
        self.gaps = {(1, k): min(self._gaps(of, low, high), default=1.) for k, of in enumerate(_BY_RATIO)}

    @staticmethod
    def _gaps(of, low: float, high: float) -> list:
        """How far each of these, of any power of ten, lies from the next, among those from `low` to `high`."""
        at = [v for e in range(math.floor(math.log10(low)), math.ceil(math.log10(high)) + 1) for m in of
              if low * (1 - 1e-9) <= (v := m * 10. ** e) <= high * (1 + 1e-9)]
        return [math.log10(b / a) for a, b in zip(at, at[1:])]

    def level(self, v):
        return self.of[v]

    def gap(self, level) -> float:
        return float(level[0]) if level[1] == 0 else self.gaps[level]

    @staticmethod
    def span(M, low, high):
        return _size(M, M.log(high / low) / math.log(10))

    @staticmethod
    def far(M, v, low):
        return M.log(v / low)

    def strength(self, M, v, on):
        return on.get(self.of.get(v), 0.)


def _size(M, v):
    """How large a number is, and never 0."""
    return M.maximum(M.maximum(v, -v), 1e-300)


def _around(boxes) -> np.ndarray:
    a = np.array(boxes, float)
    return np.array([*a[:, :2].min(axis=0), *a[:, 2:].max(axis=0)])


class _Mark(NamedTuple):
    """A number and its tick, or (`form` None) one of the marks between numbers, as they stand at the strip's low end."""

    value: float
    form: object
    tick: Line | None = None
    number: Mobject | None = None
    rests: tuple = ()  # the translations of both there
    box: tuple = ()  # about its value's place

    @classmethod
    def made(cls, v, form, tick, number, low_end) -> _Mark:
        parts = [p for p in (tick, number) if p is not None]
        box = _around([(*p.get_corner(DL)[:2], *p.get_corner(UR)[:2]) for p in parts]) - [*low_end, *low_end]
        return cls(v, form, tick, number, tuple(tuple(p.node.base("translation")) for p in parts), tuple(box))

    @property
    def parts(self) -> list:
        return list(zip([p for p in (self.tick, self.number) if p is not None], self.rests, strict=True))


class _Shown:
    """The scale a bar shows, which is no part of it: a copy of the bar shows the same one."""

    def __init__(self, scale):
        self.scale = scale


class ColorBar(Owner):
    """The key of a color scale: its colours, with the values they stand for::

        heat = P.ColorScale("inferno", (0, 40))
        key = P.ColorBar(heat, unit="°C")                                # upright, its numbers on the right
        key = P.ColorBar(heat, "temperature", unit="°C", direction=P.RIGHT, within=page.area("key"))
        key = P.ColorBar(P.ColorScale({"ill": P.RED, "well": P.BLUE}))   # a patch with its word for each name

    It chooses round numbers as axes do, and follows its scale: `scene.play(heat.animate.set(range=(0, 60)))` moves its numbers
    along as it recolours what wears the scale. A range that follows a value has nothing to choose them by, so say what it
    comes to, `ranges=[(0, 40), (0, 90)]`.

    `label` and `unit` stand over it. `direction` is where its values rise, `P.UP` or `P.RIGHT`, and `side` where its numbers
    stand. `length` and `thickness` are the strip's; `within=` an area makes it as long as that has room. `numbers=`: True,
    False, the values to number, or labels by value, `{0: "ice", 100: "steam"}`. `missing="no data"` adds a patch of the scale's
    colour for what has no value. A scale of names lies in a row, or in a column with `direction=P.DOWN`.

    Its parts are objects: `key.strip`, `key.ticks`, `key.numbers`, `key.title`; `key["ill"]` is a name's patch with its word.
    `key.n2p(value)` is the point of the strip where a value stands, for a pointer that goes along it."""

    _VECTOR = True

    def __init__(self, scale: ColorScale, label=None, *, unit: str | None = None, numbers=True, direction=None, side=None,
                 length: float | None = None, thickness: float | None = None, ranges=(), missing: str | None = None,
                 font_size: float = 28, font=None, color=None, within=None, key: str | None = None):
        if not isinstance(scale, ColorScale):
            _refuse(f"P.ColorBar shows a scale, not {scale!r}: `heat = P.ColorScale(\"inferno\", (0, 40))`, then `P.ColorBar(heat)`, "
                    "and `palette=heat` for the surface that wears it")
        self._shown, self._ink = _Shown(scale), color
        self._size, self._font, self._live, self._marks = float(font_size), font, False, []
        self._named = {}
        self.title = self.ticks = self.numbers = None
        self._room = Room()
        self._room._parents[id(self)] = weakref.ref(self)
        if missing is not None and scale.missing is None:
            _refuse(f"{scale!r} has no colour for what has no value, which missing={missing!r} would show: "
                    "`P.ColorScale(..., missing=P.GRAY)`")
        given = [_side(v, name) for v, name in ((direction, "direction"), (side, "side"))]
        if within is not None:
            _fit.check_area(within, "P.ColorBar(within=...)")
            if length is not None:
                _refuse(f"P.ColorBar: the area gives the bar its length, and length={length!r} was given too: leave one out")
        parts = self._of_names(scale, label, unit, numbers, given, length, thickness, ranges, missing, within) if scale.names else \
            self._of_values(scale, label, unit, numbers, given, length, thickness, ranges, missing, within)
        super().__init__(_CoreGroup(key=key, type_name="ColorBar"), *parts)
        self._middle(parts, within)
        scale._shown_by(self)

    @property
    def color_scale(self) -> ColorScale:
        """The scale it shows."""
        return self._shown.scale

    # -- a scale of values -----------------------------------------------------------------------------------------------------
    def _of_values(self, scale, label, unit, numbers, given, length, thickness, ranges, missing, within) -> list:
        up = given[0] in (None, (0, 1))
        if given[0] not in (None, (0, 1), (1, 0)):
            _refuse("P.ColorBar: its values rise upwards or to the right: direction=P.UP or P.RIGHT")
        out = given[1] or ((1, 0) if up else (0, -1))
        if abs(out[0]) != up:
            _refuse(f"P.ColorBar: the numbers of {'an upright' if up else 'a lying'} bar stand on its "
                    f"{'right or left: side=P.RIGHT or P.LEFT' if up else 'lower or upper side: side=P.DOWN or P.UP'}")
        self._along, self._out = (np.array([0., 1.]) if up else np.array([1., 0.])), np.array(out, float)
        self._route = self._told(scale, ranges)
        self._thick = float(.2 if thickness is None else thickness)
        self._listed = None if isinstance(numbers, bool) else dict(numbers) if hasattr(numbers, "items") else {float(v): None for v in numbers}
        self._numbered = numbers is not False
        self.title = self._words(label, unit)
        self._length = 4. if within is None and length is None else float(length) if within is None else \
            (within.height if up else within.width)
        if not self._length > 0 or not self._thick > 0:
            _refuse(f"P.ColorBar: length={self._length:g} and thickness={self._thick:g} are above 0")
        none = None if missing is None else self._patch_of_none(scale, missing)
        self.ticks, self.numbers = VGroup(), VGroup()
        self._writes()
        self._made(self._stops)
        if within is not None:  # its numbers reach over its ends, and what stands over and beside it takes room
            for _ in range(4):
                a, b = self._lay_out(up, none)[1::2] if up else self._lay_out(up, none)[::2]
                over = b - a - (within.height if up else within.width)
                if over <= 1e-9:
                    break
                self._length -= over
                if self._length < 1:
                    _refuse(f"P.ColorBar(within=...): the area {within.name!r} is {within.width:.2f} by {within.height:.2f}, too "
                            f"{'low' if up else 'narrow'} for {'an upright' if up else 'a lying'} bar: "
                            f"{'direction=P.RIGHT lays it down' if up else 'direction=P.UP stands it up'}, or give the area more room")
                self._marks.clear()
                self._made(self._stops)
        self._lay_out(up, none)
        size = (self._thick, self._length) if up else (self._length, self._thick)
        ink = {} if self._ink is None else {"stroke_color": self._ink}
        way = LinearGradient("#000000", "#000000", direction=UP if up else RIGHT, mix=scale.node.mix)
        way.stops = tuple(Stop(p, ManimColor(c)) for c, p in scale.node.stops)
        self.strip = Rectangle(width=size[0], height=size[1], stroke_width=0, fill_opacity=1, fill_color=way)
        self.outline = Rectangle(width=size[0], height=size[1], stroke_width=1.5, stroke_opacity=.4, fill_opacity=0, **ink)
        self._hang()
        self._stand(live=len(self._stops) > 1 or None in scale._given)
        # As many parts whatever it shows, so that one bar turns into another part by part.
        return [self.strip, self.outline, self.ticks, self.numbers, *(VGroup(*([] if p is None else [p])) for p in (self.title, none))]

    def _told(self, scale, ranges) -> list:
        """The ranges it has to be ready for: those the scale was given, where they are numbers, and those the author says."""
        ranges = [tuple(map(float, r)) if np.ndim(r) == 1 and len(r) == 2 else _refuse(
            f"P.ColorBar: ranges={ranges!r} is a list of ranges, `[(0, 40), (0, 60)]`") for r in ranges]
        self._said = bool(ranges)
        if None in scale._given and not ranges:
            _refuse("P.ColorBar: the range of its scale follows a value, and its numbers are chosen before that is known: say "
                    "the ranges it comes to, `P.ColorBar(scale, ranges=[(0, 40), (0, 90)])`")
        route = []
        for r in (*(r for r in scale._given if r is not None), *ranges):
            if not route or r != route[-1]:
                route.append(r)
        return route

    @property
    def _stops(self) -> list:
        """The ranges of its route, each once."""
        return list(dict.fromkeys(self._route))

    def _words(self, label, unit):
        if label is None and unit is None:
            return None
        if isinstance(label, Mobject) and unit is None:
            return label
        if label is not None and not isinstance(label, str) or unit is not None and not isinstance(unit, str):
            _refuse(f"P.ColorBar: label= and unit= are words, `P.ColorBar(heat, \"temperature\", unit=\"°C\")`, not {label!r} and {unit!r}")
        text = unit if label is None else label if unit is None else f"{label} ({unit})"
        return _fit.words(text, self._size, self._font, **({} if self._ink is None else {"color": self._ink}))

    def _lay_out(self, up: bool, none) -> tuple:
        """Puts what stands over and beside the strip in its place, and gives the box of all of it, with the numbers where the
        ranges have them."""
        half = np.array([self._thick, self._length] if up else [self._length, self._thick]) / 2
        boxes = [(*-half, *half), *self._where(self._stops)]
        _, y0, x1, y1 = _around(boxes)
        if none is not None:
            if up:
                none.align_to((-half[0], 0, 0), LEFT).align_to((0, y0 - .16, 0), UP)
            else:
                none.align_to((x1 + .4, 0, 0), LEFT).shift((0, -none[0].get_y(), 0))
            boxes.append((*none.get_corner(DL)[:2], *none.get_corner(UR)[:2]))
        if self.title is not None:
            self._over(self.title, -half[0], y1)
            boxes.append((*self.title.get_corner(DL)[:2], *self.title.get_corner(UR)[:2]))
        return _around(boxes)

    @staticmethod
    def _over(title, x: float, y: float) -> None:
        """Puts words over what ends at `y`: their line in one height there, whether or not a letter goes under it."""
        title.align_to((x, 0, 0), LEFT)
        low = float(title.get_corner(DL)[1])
        line = low - float(title.ink_box()[1]) if isinstance(title, Text) else low
        title.shift((0, y + TITLE - line, 0))

    def _where(self, stops) -> list:
        """The boxes of the numbers and marks that stand at each of these ranges, from the middle of the strip."""
        out = []
        for s in stops:
            moment = self._ways.at(np, *s)
            for m in self._marks:
                at, much = moment.of(m)
                if much > .5:
                    x, y = self._along * (float(at) - self._length / 2)
                    out.append((m.box[0] + x, m.box[1] + y, m.box[2] + x, m.box[3] + y))
        return out

    def _patch_of_none(self, scale, words: str) -> VGroup:
        patch = self._patch(scale.missing, self._thick)
        both = self._named[words] = VGroup(patch, self._name(words).next_to(patch, RIGHT, buff=TICK + GAP))
        return both

    # -- its numbers -------------------------------------------------------------------------------------------------------------
    def _writes(self) -> None:
        """How its numbers are written, by the ranges it knows before it is seen: thousands apart, as those of axes are, or
        beside a power of ten where they would be long."""
        ends = [abs(v) for s in self._stops for v in s]
        self._comma, long = max(ends) >= 10000, max(ends) > 1e6 * (1 + 1e-9)
        if not self.color_scale.log:
            long = max(ends) >= 1e7 or self._listed is None and min(abs(b - a) for a, b in self._stops) < 5e-5
        self._powers = long or self.color_scale.log and min(ends) < 1e-3 * (1 - 1e-9)

    def _made(self, stops) -> None:
        """Makes what the bar needs for these ranges: the marks of a route of them, those it has among them."""
        if self._listed is not None:
            for v in self._listed:
                if not any(min(s) <= v <= max(s) for s in stops):
                    _refuse(f"P.ColorBar: numbers= asks for {v:g}, outside the range {stops[0]} of its scale: leave it out, or widen "
                            "the range")
        try:
            ratio = self.color_scale.log and max(max(map(abs, s)) / min(map(abs, s)) for s in stops) > 2  # else as good as even
            self._ways = ways = _Ways(self, stops, None if self._listed is not None else _ByRatio(stops) if ratio else _Even(self._route))
        except ValueError:
            _refuse(f"P.ColorBar: the ranges {stops} lie so far apart that a bar would draw over 256 numbers on the way: go "
                    "there in two moves, or cut to it with run_time=0")
        have = {(m.value, m.form) for m in self._marks}
        self._wanted = ways.wanted()
        self._marks += [ways.drawn(v, form) for v, form in self._wanted if (v, form) not in have]

    def _hang(self) -> None:
        """Puts the marks that were made into the bar."""
        for group, made in ((self.ticks, [m.tick for m in self._marks]), (self.numbers, [m.number for m in self._marks])):
            there = set(map(id, group.submobjects))
            if new := [p for p in made if p is not None and id(p) not in there]:
                group.add(*new)
                if is_taken(self):
                    take_with(self, *new)

    def _stand(self, live: bool) -> None:
        """Every mark at its value's place, and as strong as it is there: by numbers while the range stands still, else by the
        scale's range at each moment."""
        self._live = live
        moment = self._ways.at(X, *self.color_scale.range) if live else self._ways.at(np, *self._stops[0])
        for m in self._marks:
            at, much = moment.of(m)
            for p, rest in m.parts:
                p.node.translation = (rest[0] + self._along[0] * at, rest[1] + self._along[1] * at, rest[2])
                if live:
                    p.node.opacity = much

    def _comes_to(self, ends, fresh: bool) -> None:
        """Its scale is given another range (`ColorScale.range`), None one that follows a value: `fresh`, before any play has
        taken it, in place of the one it had."""
        if self.color_scale.names:
            return
        if ends is None:
            if self._said:
                return
            _refuse(f"{self.color_scale!r} is shown by a P.ColorBar, whose numbers are chosen before a value is known, and this range "
                    "follows one: say what it comes to where the bar is made, `P.ColorBar(scale, ranges=[(0, 40), (0, 90)])`")
        first = fresh and not is_taken(self)
        if ends == self._route[0 if first else -1]:
            return
        self._route = [ends, *self._route[1:]] if first else [*self._route, ends]
        with settling():
            if first:
                self._writes()
            self._made(self._stops)
            if first:  # none has been seen yet: what the range it had needed goes
                gone = [m for m in self._marks if (m.value, m.form) not in self._wanted]
                self._marks = [m for m in self._marks if (m.value, m.form) in self._wanted]
                self.ticks.remove(*(m.tick for m in gone if m.tick is not None))
                self.numbers.remove(*(m.number for m in gone if m.number is not None))
            self._hang()
            self._stand(live=len(self._stops) > 1 or self._live)
            if self._live:
                if self._room.node.parent is None:
                    self._members_changed()
                    if is_taken(self):
                        take_with(self, self._room)
                self._keep()

    def n2p(self, value) -> np.ndarray:
        """The point of the strip where `value` stands, on the side of its numbers, wherever the bar is. It goes along with a value
        that changes and with the scale's range, so it is a point to put things at and no numbers to reckon with."""
        if self.color_scale.names:
            _refuse(f"{self!r} shows names, which have no place on a strip: `key[\"{self.color_scale.names[0]}\"]` is one's patch")
        low, high = self.color_scale.range
        at = self._ways.at(X, low, high).place(value) - self._length / 2
        on = [self._along[k] * at + self._out[k] * self._thick / 2 for k in (0, 1)]
        still = np.array([[0. if isinstance(v, Expr) else float(v) for v in (*on, 0.)]])
        (points, moved), = self._member_groups(self.strip, [(still, tuple(v if isinstance(v, Expr) else None for v in (*on, 0.)))])
        got = [points[0, k] if moved[k] is None else points[0, k] + moved[k] for k in range(3)]
        return np.array(got, dtype=object if any(isinstance(v, Expr) for v in got) else float)

    number_to_point = n2p

    # -- a scale of names ------------------------------------------------------------------------------------------------------
    def _of_names(self, scale, label, unit, numbers, given, length, thickness, ranges, missing, within) -> list:
        for name, had, none in (("unit", unit, None), ("numbers", numbers, True), ("length", length, None), ("ranges", ranges or None, None)):
            if had is not none:
                _refuse(f"P.ColorBar: {name}= is for a scale of values, and {scale!r} has names: leave it out")
        if given[0] not in (None, (1, 0), (0, -1)):
            _refuse("P.ColorBar: names stand in a row, direction=P.RIGHT, or in a column, direction=P.DOWN")
        row = given[0] != (0, -1) if given[0] is not None or within is None else within.width >= within.height
        if given[1] is not None:
            _refuse("P.ColorBar: side= is where the numbers of a strip stand, and names stand beside their patches: leave it out")
        side = float(.3 if thickness is None else thickness) * (1 if thickness is not None else self._size / 28)
        parts, colors = [], [c for c, _ in scale.node.stops[::2]]
        of = [*zip(scale.names, colors), *([(missing, scale.missing)] if missing is not None else [])]
        for name, c in of:
            patch = self._patch(c, side)
            word = self._name(name)
            word.next_to(patch, RIGHT, buff=.4 * side + .03)
            both = self._named[name] = VGroup(patch, word)
            parts.append(both)
        x = y = 0.
        for both in parts:
            patch = both[0]
            both.shift((x + side / 2, y, 0))
            if row:
                x = float(both.get_corner(UR)[0]) + APART * self._size / 28
            else:
                y -= 1.5 * side
        self.title = self._words(label, None)
        if self.title is not None:
            self._over(self.title, 0., side / 2)
            parts.append(self.title)
        return parts

    def _patch(self, color, side: float):
        ink = {} if self._ink is None else {"stroke_color": self._ink}
        return RoundedRectangle(corner_radius=.18 * side, width=side, height=side, stroke_width=1.5, stroke_opacity=.4, fill_opacity=1,
                                fill_color=ManimColor(color), **ink)

    def _name(self, words: str):
        return _fit.words(words, self._size, self._font, **({} if self._ink is None else {"color": self._ink}))

    def __getitem__(self, name):
        if not isinstance(name, str):
            return super().__getitem__(name)
        if name not in self._named:
            _refuse(f"{self!r} has no {name!r}: it has {', '.join(map(repr, self._named)) or 'numbers, `key.numbers`, and no names'}")
        return self._named[name]

    # -- what every object goes through --------------------------------------------------------------------------------------------
    def _middle(self, parts, within) -> None:
        """Its own coordinates begin in the middle of its box, which stands at the scene's middle or in the area's."""
        low, high = self.get_corner(DL), self.get_corner(UR)
        if within is None:
            self.shift(-(low + high) / 2)
            return
        w, h = (high - low)[:2]
        if w > within.width + 1e-6 or h > within.height + 1e-6:
            _refuse(f"P.ColorBar(within=...): it is {w:.2f} by {h:.2f}, and the area {within.name!r} {within.width:.2f} by "
                    f"{within.height:.2f}: give the area more room, or a smaller font_size= than {self._size:g}")
        self.shift(within.get_center() - (low + high) / 2)

    # Its box while its numbers move, as `layout.readout.Readout` has its own: the engine and Python read the same room.
    def _placed_members(self) -> list:
        return [*self._submobjects, *([self._room] if self._live else [])]

    def _taken_with(self) -> list:
        self._keep()
        return [*super()._taken_with(), *([self._room] if self._live else [])]

    def _hand_over(self) -> None:
        super()._hand_over()
        if not is_taken(self):
            self._keep()

    def _keep(self) -> None:
        if self._live:
            with settling():
                self._room.hold(self._needed())

    def _needed(self) -> np.ndarray:
        boxes = list(self._where(self._stops))
        marks = {id(p) for p in (self._room, self.ticks, self.numbers, *self.ticks.submobjects, *self.numbers.submobjects)}  # `_where` has those
        for part in held(self):
            if id(part) in marks:
                continue
            groups = part._drawn_groups(False, placed=True) if part._owns_members() and not part.RIGID else part._placed_local_groups(False)
            boxes += [(*(a.min(axis=0))[:2], *(a.max(axis=0))[:2]) for a, _ in groups if len(a)]
        return _around(boxes)

    def _has_own_points(self) -> bool:
        return False  # what it draws is its parts, each written, morphed and revealed by itself

    def _point_groups(self, anchors: bool) -> list:
        return frame_of(self).map_groups([(corners(*self._needed()), (None, None, None))]) if self._live else super()._point_groups(anchors)

    def _placed_local_groups(self, anchors: bool) -> list:
        return self._point_groups(anchors) if self._live else super()._placed_local_groups(anchors)

    def _base_box(self, which: str):
        if not self._live:
            return super()._base_box(which)
        (at, moving), = self._point_groups(which == "anchor")
        by = np.array([0. if v is None else at_base(v, "P.ColorBar") for v in moving])
        return (at.min(axis=0) + by).tolist(), (at.max(axis=0) + by).tolist()

    def _copied(self) -> None:
        super()._copied()
        self._room._parents[id(self)] = weakref.ref(self)
        if not SHADOW[0]:
            self.color_scale._shown_by(self)
            if LATER and LATER[-1] is not None:
                LATER[-1].append(self)

    def _complete_copy(self, memo: dict) -> None:
        """In a copy an author makes of what has the scale too, the bar shows the copy's own."""
        if (own := memo.get(id(self.color_scale))) is not None:
            self._shown = _Shown(own)
            own._shown_by(self)

    def __repr__(self) -> str:
        return f"ColorBar({self.color_scale!r})"


class _Ways:
    """Where each round number of a bar stands, and how strong, by the range of its scale at a moment; `stops` are the ranges
    it comes to rest at. `rungs` None: the values the author listed."""

    def __init__(self, bar: ColorBar, stops, rungs):
        self.bar, self.stops, self.rungs = bar, stops, rungs
        self.scale, self.length = _ByRatio if bar.color_scale.log else _Even, bar._length  # by which values lie along it
        self.ratio = isinstance(rungs, _ByRatio)
        self._probe = None
        self.powers = bar._powers
        self.pitch, self.rests = {}, {}
        self.resting = [self.at(np, *s) for s in stops]  # for how far past an end each has a number
        if rungs is None or not bar._numbered:
            return
        room = 0.
        for level in rungs.levels:  # what room its numbers need
            wide = max((self._extent(v) for v in rungs.of if rungs.level(v) == level), default=0.)
            room = max(room, wide + (.16 if bar._along[0] else .1))
            uneven = self.ratio and level[1] > 0  # its smallest gap is far below the others
            self.pitch[level] = max(self.length / (1.35 * FEWER if uneven else FEWER), room)
            self.rests[level] = [rungs.gap(level) * self.length / float(rungs.span(np, *s)) - self.pitch[level] for s in stops]

    def _extent(self, v: float) -> float:
        """How long the number `v` is along the bar, near enough before it is typeset."""
        em = self.bar._size * .0104  # the height of a line; a digit is half as wide
        if not self.bar._along[0]:
            return .8 * em
        if self.powers:
            return (1.6 if self.ratio else 3.4) * em
        room = self.length / FEWER + 1e-9  # of the steps that ever have it, the finest says how many decimals there are
        finest = 0 if self.ratio else max((max(0, -p) for d, p in self.rungs.levels
                                           if any(d * 10. ** p * self.length / abs(b - a) > room for a, b in self.stops)), default=0)
        return .54 * em * len(f"{v:,.{max(_digits(v), finest)}f}")

    # -- how they are written ----------------------------------------------------------------------------------------------------
    def _line(self):
        """What makes numbers as those of an axis are."""
        if self._probe is None:
            from .number_line import NumberLine

            bar = self.bar
            self._probe = NumberLine((0, 1), length=1, include_ticks=False, font_size=bar._size, font=bar._font, label_direction=[*bar._out, 0.],
                                     line_to_number_buff=GAP, **({} if bar._ink is None else {"decimal_number_config": {"color": bar._ink}}))
            self._probe._own_decimals = False
        return self._probe

    def drawn(self, v: float, form) -> _Mark:
        """The mark of `v` and its number written as `form` says, as they stand at the strip's low end."""
        bar, ink = self.bar, {} if self.bar._ink is None else {"color": self.bar._ink}
        low = -bar._along * self.length / 2
        edge = low + bar._out * bar._thick / 2
        long = TICK if form is not None else POWER if f"{abs(v):e}".startswith("1.000000e") else FINE
        tick = Line((*edge, 0.), (*edge + bar._out * long, 0.), stroke_width=1.5, stroke_opacity=.7 if form is None else 1, **ink)
        if form is None:
            return _Mark.made(v, form, tick, None, low)
        at, way = (*edge + bar._out * TICK, 0.), np.array([*bar._out, 0.])
        line, given = self._line(), None if bar._listed is None else bar._listed[v]
        if given is not None:
            mob = _fit.words(given, bar._size, bar._font, **ink)
        elif form == "power":
            m, e = f"{abs(v):.9e}".split("e")
            m = "" if self.bar.color_scale.log and float(m) == 1 else rf"{float(m):g}\times "
            mob = line.label_constructor("0" if v == 0 else rf"{'-' if v < 0 else ''}{m}10^{{{int(e)}}}", font_size=bar._size, **ink)
        else:
            mob = line.get_number_mobject(v, num_decimal_places=form, group_with_commas=bar._comma or abs(v) >= 10000)
        mob.next_to(at, direction=way, buff=GAP)
        if v < 0 and not bar._out[0] and given is None:  # under its mark stand its digits, as those of axes do
            from .number_line import _leading_width

            mob.shift((-_leading_width(mob, line.label_constructor, bar._size) / 2, 0., 0.))
        return _Mark.made(v, form, tick, mob, low)

    # -- where they stand ----------------------------------------------------------------------------------------------------------
    def at(self, M, low, high) -> _Moment:
        return _Moment(self, M, low, high)

    def wanted(self) -> list:
        """Each value with each form it is written in, where it stands so in some range of the route. A range is asked by how
        much it shows, and not by when it does: how long it stays there is the easing's to say, or a value's that it follows."""
        if self.rungs is None:
            return list(self._might())
        route = np.array(self._passed(), float)
        with np.errstate(all="ignore"):
            moment = self.at(np, route[:, 0], route[:, 1])
            return [(v, form) for v, form in self._might() if np.any(moment.of(_Mark(v, form))[1] > .5)]

    def _passed(self) -> list:
        """Ranges of the route so close that none shows a sixteenth of its length that those beside it don't."""
        route, ratio = self.bar._route, self.scale is _ByRatio
        out = [route[0]]
        for (a, b), (c, d) in zip(route, route[1:]):
            wide = lambda low, high: abs(math.log(high / low) if ratio else high - low)
            least, t = min(wide(a, b), wide(c, d)) / 50, 0.
            while t < 1:
                low, high = out[-1]
                fast = max(abs((c - a) / low), abs((d - b) / high)) if ratio else max(abs(c - a), abs(d - b))
                t += max(wide(low, high), least) / (16 * fast)
                out.append((a + (c - a) * t, b + (d - b) * t) if t < 1 else (c, d))
        return out

    def _might(self):
        listed = self.bar._listed
        if self.bar._numbered:
            forms = ["power"] if self.powers else [None] if self.ratio or self.rungs is None else \
                sorted({max(0, -p) for _, p in self.rungs.levels})
            for v in sorted(self.rungs.of if listed is None else listed):
                for form in forms:
                    form = _digits(v) if form is None else form
                    if not isinstance(form, int) or _digits(v) <= form:
                        yield v, form
        if self.ratio and self.rungs is not None:
            a = np.abs(self.stops)
            for e in range(math.floor(math.log10(a.min())), math.ceil(math.log10(a.max())) + 1):
                for m in range(1, 10):
                    yield self.rungs.sign * float(f"{m}e{e}"), None


class _Moment:
    """The marks of a bar where its scale's range is from `low` to `high`: expressions to draw with (`M` is `expr`), or numbers."""

    def __init__(self, ways: _Ways, M, low, high):
        self.ways, self.M, self.low = ways, M, low
        self.flat = _size(M, high - low) <= 1e-300  # every value has the middle then, as in the scale itself
        self.wide = M.where(self.flat, 1., ways.scale.far(M, high, low))
        self.span = None if ways.rungs is None else ways.rungs.span(M, low, high)
        self.on = {level: _rise(M, ways.rungs.gap(level) * ways.length / self.span - pitch, ways.rests[level])
                   for level, pitch in ways.pitch.items() if max(ways.rests[level]) > 1e-8}

    def share(self, v):
        return self.M.where(self.flat, .5, self.ways.scale.far(self.M, v, self.low) / self.wide)

    def place(self, v):
        """How far along the strip `v` stands, from its low end; what the range does not hold, at the end it is beyond."""
        return self.ways.length * self.M.minimum(1., self.M.maximum(0., self.share(v)))

    def beyond(self, v):
        """How far past an end of the strip the range has `v`, below 0 where it holds it. One without a width holds one number."""
        M, share = self.M, self.share(v)
        return self.ways.length * M.where(self.flat, M.where(_size(M, v - self.low) <= 1e-300, -1., 1.), M.maximum(-share, share - 1.))

    def of(self, mark) -> tuple:
        """Where a mark stands along the strip, and how strong."""
        w, M, v = self.ways, self.M, mark.value
        much = 1 - _rise(M, self.beyond(v), [float(rest.beyond(v)) for rest in w.resting], .08)
        if mark.form is None:
            much = much * self._between(v)
        elif w.rungs is not None:
            much = much * w.rungs.strength(M, v, self.on) * self._written(mark.form)
        return self.place(v), much

    def _between(self, v):
        """How strong the marks between numbers are: every power of ten, and what lies between two of them where there is room."""
        w, M = self.ways, self.M
        power = f"{abs(v):e}".startswith("1.000000e")
        gap, room = (1., .1) if power else (math.log10(10 / 9), .034)
        much = _rise(M, gap * w.length / self.span - room, [gap * w.length / float(w.rungs.span(np, *s)) - room for s in w.stops])
        return much * (1 - w.rungs.strength(M, v, self.on)) if v in w.rungs.of else much

    def _written(self, form):
        """How far numbers are written in this form: the decimals are those of the finest step that stands."""
        w = self.ways
        if not isinstance(form, int) or w.ratio:
            return 1.

        def has(places):  # the coarsest step with so many decimals
            return next((self.on[s] for s in w.rungs.levels if -s[1] >= places and s in self.on), 0.)

        return (1. if form == 0 else has(form)) * (1 - has(form + 1))


def _digits(v: float) -> int:
    return next((d for d in range(18) if abs(round(v, d) - v) <= 1e-9 * abs(v)), 18)


def _side(v, name: str):
    """A direction as two whole numbers, or None."""
    if v is None:
        return None
    try:
        x, y = (round(float(c)) for c in np.asarray(v, float)[:2])
    except (TypeError, ValueError):
        x = y = 0
    if abs(x) + abs(y) != 1:
        _refuse(f"P.ColorBar: {name}= is P.UP, P.DOWN, P.LEFT or P.RIGHT, not {v!r}")
    return x, y


__all__ = ["ColorBar"]

"""Bars on axes: `bar_range` for the axis they stand along, `Axes.plot_bars`, and the change
from one set of bars to another.

**Cells.** A bar owns the stretch of the axis half a spacing to each side of its value, its
cell, and is drawn `width` of it wide. The spacing is that of the bars the axis was made for
(`bar_range`), where these are some of them, else the least distance between two of them. Where the gaps that leaves are finer than a picture
shows (`FINE`), bars side by side in one colour are one outline, each as wide as its cell. The
members of `Bars` are its bars, or its outlines; `_runs` says which cells each draws, and a
selection inside an outline cuts it there.

**Names.** Axes know where the bar of each name stands (`_places_of`), and every set of bars takes
its places from them, so the order of a dict never moves a bar.

**A change of bars** (`Bars._draw_change`, for `ReplacementTransform` between two `Bars` that do
not match one for one) is a morph by place, not by order. Both sets are cut at the edges of all
their cells. A piece keeps its part of the axis and goes from the height one set has there to the
height the other has; where one has no bar it grows from the baseline or shrinks to it. So 10
bars split into the 40 that stand where they stood, and nothing slides along the axis. Named bars
go by name."""

from __future__ import annotations

import bisect
import math
import numbers
import weakref
from collections.abc import Iterable, Mapping
from dataclasses import dataclass

import numpy as np

from palladion import expr as X
from palladion.animation.growing import GrowFromPoint
from palladion.core import Tracker
from palladion.expr import Expr
from palladion.geometry import Polygon
from palladion.mobject import VGroup
from palladion.mobject import manim_math as mm
from palladion.mobject.handle import is_taken
from palladion.mobject.in_frame import keeps_with_it
from palladion.mobject.placement import OWN_READS_LIVE
from palladion.mobject.values import fold
from palladion.tex.matrix import KeyedGroup
from palladion.theme.colors import BLUE, Color
from palladion.theme.constants import DL, SMALL_BUFF, UP, UR
from palladion.timeline.animation import Change, manim_flags

from ._fit import WORDS
from ._ranges import BarRange, _tidy
from ._values import contains_expr, difference
from .numbers import InWords, decimal_number
from .regions import MovingRegion, at_base

FINE = .015  # a gap narrower than this is not seen: two pixels of a 1080p frame


# -- the data ----------------------------------------------------------------------------
@dataclass
class _Data:
    """Bars in the order they stand: the key and place of each, its value, its name on the axis
    (None where the bars stand at numbers), and the spacing."""

    keys: list
    at: list[float]
    values: list
    names: list[str] | None
    step: float


def _read(values, at, says: str) -> _Data:
    if isinstance(values, Mapping):
        if at is not None:
            raise TypeError(f"{says}: a dict says where its bars stand: leave out at=")
        keys, heights = list(values), list(values.values())
    elif callable(values):
        if at is None:
            raise TypeError(f"{says}: a function needs the places of its bars: at=range(11)")
        keys = list(at)
        heights = [values(k) for k in keys]
    elif isinstance(values, Iterable) and not isinstance(values, (str, bytes)):
        heights = list(values)
        keys = list(range(len(heights))) if at is None else list(at)
        if len(keys) != len(heights):
            raise ValueError(f"{says}: {len(heights)} values and {len(keys)} places in at=: one for each bar")
    else:
        raise TypeError(f"{says}: values are a dict, {{1: .2, 2: .5}} or {{\"red\": 3, \"blue\": 5}}, a list with at=, or a "
                        f"function with at=range(11), not {values!r}")
    if not keys:
        raise ValueError(f"{says}: there are no bars: values is empty")
    heights = [_height(v, k, says) for v, k in zip(heights, keys)]
    named = [isinstance(k, str) for k in keys]
    if all(named):
        _refuse_twice(keys, says)
        return _Data(keys, [float(i) for i in range(len(keys))], heights, keys, 1.0)
    for k in keys:
        if isinstance(k, (str, bool)) or not isinstance(k, numbers.Real) or not math.isfinite(k):
            raise TypeError(f"{says}: a bar stands at a number or has a name, all of them alike, not {k!r}")
    _refuse_twice(keys, says)
    order = sorted(range(len(keys)), key=lambda i: keys[i])
    places = [float(keys[i]) for i in order]
    gaps = [b - a for a, b in zip(places, places[1:])]
    step = min(gaps, default=1.0)
    if not step:
        i = gaps.index(0.)
        raise ValueError(f"{says}: the bars {keys[order[i]]!r} and {keys[order[i + 1]]!r} are too near for an axis to tell "
                         "apart: count from the first of them, or merge them")
    size = places[-1] - places[0]
    if gaps:  # the whole extent says the spacing better than one difference of two floats
        even = size / round(size / step)
        step = _tidy(even, even) if abs(size / step - round(size / step)) < 1e-6 else step
    return _Data([keys[i] for i in order], places, [heights[i] for i in order], None, step)


def _placed(d: _Data, places: Mapping[str, float]) -> _Data:
    """Bars with names, each in the place an axis has for its name, from left to right."""
    order = sorted(range(len(d.keys)), key=lambda i: places[d.keys[i]])
    names, at = [d.keys[i] for i in order], sorted(places.values())
    return _Data(names, [places[n] for n in names], [d.values[i] for i in order], names,
                 min((b - a for a, b in zip(at, at[1:])), default=1.0))


def _places_of(axes, names: list[str], says: str) -> dict[str, float]:
    """Where these axes have the bar of each name: what `bar_range` gave them, their labels by value, or the
    places of the first bars they were given by name."""
    places = axes._bar_places
    if places is None:
        places = axes._labelled if any(n in axes._labelled for n in names) else {n: float(i) for i, n in enumerate(names)}
    for n in names:
        if n not in places:
            raise ValueError(f"{says}: these axes have no place for the bar {n!r}: their bars are {_few(places)}. Keep "
                             "those names, or make the axes with the names of every set of bars, "
                             "x_range=P.bar_range([first, second])")
    return places


def _spacing(axes, d: _Data) -> float:
    """The spacing of bars that stand at numbers: that of the set the axis was made for which they are
    some of, so that every bar is as wide as there, else their own."""
    tiny, found = 1e-6 * d.step, []
    for places, step in axes._bar_sets:
        nearest = [min(abs(places[i] - x) for i in (k - 1, k) if 0 <= i < len(places))
                   for x in d.at for k in [bisect.bisect_left(places, x)]]
        if max(nearest) <= tiny:
            if len(places) == len(d.at):
                return d.step
            found.append(step)
    return max(found, default=d.step)


def _few(keys) -> str:
    keys = list(keys)
    return ", ".join(map(repr, keys[:4])) + (f", ..., {keys[-1]!r}" if len(keys) > 4 else "")


def _height(v, key, says: str):
    if isinstance(v, Expr):
        return fold(v)
    if isinstance(v, bool) or not isinstance(v, numbers.Real):
        raise TypeError(f"{says}: the value of the bar {key!r} is a number, or an expression of trackers, not {v!r}")
    if not math.isfinite(v):
        raise ValueError(f"{says}: the value of the bar {key!r} is {v}, which has no place on an axis: leave it out")
    return float(v)


def _refuse_twice(keys, says: str) -> None:
    if len(set(keys)) < len(keys):
        twice = next(k for i, k in enumerate(keys) if k in keys[:i])
        raise ValueError(f"{says}: the bar {twice!r} is given twice")


def bar_range(values, at=None, *, trim: float = 0.) -> BarRange:
    """The range of an axis for bars: from half a bar before the first to half a bar after the
    last. Give it what `ax.plot_bars` takes, or a list of dicts for plots that share an axis:

        chances = {k: math.comb(10, k) / 2**10 for k in range(11)}
        ax = P.Axes(x_range=P.bar_range(chances), y_range=P.data_range(chances, zero=True),
                    within=page.area("plot"), numbers=True)
        bars = ax.plot_bars(chances)

    The axis ticks at bars, and the vertical axis stands at its left end, clear of the first
    bar (`cross_at=` puts it elsewhere). Bars given by name have their names on the axis, in the
    order they first appear, and each name keeps its place: `ax.plot_bars` puts a bar over its
    name whatever the order of the dict, and leaves the place of a name it has no value for
    empty. Where names come and go, give every set, `P.bar_range([before, after])`.

    `trim=.001` leaves out, at each end, the bars lower than that share of the highest: the
    long tails of a distribution."""
    says = "bar_range"
    if not (isinstance(trim, numbers.Real) and 0 <= trim < 1):
        raise ValueError(f"{says}: trim={trim!r} is a share of the highest bar, as .001")
    if isinstance(values, (list, tuple)) and values and all(isinstance(v, Mapping) for v in values):
        sets = [_read(v, at, says) for v in values]
    else:
        sets = [_read(values, at, says)]
    if len({d.names is None for d in sets}) > 1:
        raise ValueError(f"{says}: some of the bars have names and others stand at numbers: they share no axis")
    places = None
    if sets[0].names is not None:
        places = {n: float(i) for i, n in enumerate(dict.fromkeys(n for d in sets for n in d.names))}
        sets = [_placed(d, places) for d in sets]
    ends = []
    for d in sets:
        at_, half = d.at, d.step / 2
        if trim:
            if any(isinstance(v, Expr) for v in d.values):
                raise ValueError(f"{says}: trim= compares the heights of the bars, and some follow a value: give the "
                                 "bars as they are where they reach farthest, as numbers")
            least = trim * max(map(abs, d.values))
            at_ = [x for x, v in zip(d.at, d.values) if abs(v) > least] or at_
        ends.append((at_[0] - half, at_[-1] + half))
    coarse = max(sets, key=lambda d: d.step)
    low, high = (_tidy(v, coarse.step) for v in (min(a for a, _ in ends), max(b for _, b in ends)))
    out = BarRange(low, high, coarse.step)
    out.at = tuple(sorted({x for d in sets for x in d.at if low < x < high}))
    out.first, out.trim, out.places = coarse.at[0], float(trim), places
    out.sets = () if places is not None else tuple((tuple(d.at), d.step) for d in sets)
    out.names = None if places is None else {x: n for n, x in places.items() if low < x < high}
    return out


# -- the bars ----------------------------------------------------------------------------
@keeps_with_it
class Bars(KeyedGroup):
    """Bars on axes, made by `ax.plot_bars`.

        bars = ax.plot_bars({k: chance(k) for k in range(11)}, color=P.BLUE)
        scene.play(P.GrowBars(bars))
        scene.play(bars[3].animate.set_color(P.YELLOW))                      # the bar at 3
        scene.play(bars.select(lambda k: k > 6).animate.set_opacity(.3))     # a range

    Bars may be given for some of the places the axis has (`P.bar_range`): the others stay empty.

    `bars[key]` is the bar at a value or with a name. `bars.select(...)` takes a test of the key,
    or a list of keys, and gives the group of those bars. `bars.values[key]` is the value it is
    drawn from, `bars.top(key)` the point at the middle of its end, and `bars.keys` lists them
    from left to right. Values written as expressions of trackers move the bars on screen.

    `ReplacementTransform(bars, others)` changes to other values. A change of the number of bars
    splits or joins the bars that stand in the same place. Bars given by name stand over their
    names, in whatever order they are written: one whose name is new grows, and one whose name is
    gone shrinks away.

    Where the gaps between bars would be too fine to see, the bars are one outline, drawn
    without gaps. Bars are still taken by key; ask for them (`bars[3]`, `bars.select`) before
    the first animation of the bars, since a part is cut out of the outline then."""

    def __init__(self, axes, values, at=None, *, width: float = .85, color=BLUE, fill_opacity: float = 1.,
                 stroke_width: float = 0., stroke_color=None, baseline: float | None = None, key: str | None = None):
        super().__init__(key=key)
        says = "plot_bars"
        if axes._live_ranges:
            raise ValueError(f"{says}: bars need fixed axes, not a LiveRange: give ranges that hold every value they "
                             "take, x_range=P.bar_range(values), y_range=P.data_range(values, zero=True)")
        d, places = _read(values, at, says), None
        if d.names is not None:
            places = _places_of(axes, d.names, says)
            d = _placed(d, places)
        else:
            d.step = _spacing(axes, d)
        if not (isinstance(width, numbers.Real) and 0 < width <= 1):
            raise ValueError(f"{says}: width={width!r} is a share of the distance between bars, above 0 and up to 1")
        self.axes, self.keys, self._share = axes, tuple(d.keys), float(width)
        self.values = dict(zip(d.keys, d.values))
        self.names, self._at, self.step = d.names, d.at, d.step
        self.baseline = self._base(baseline, _heights_range(values, at, d.values, baseline), says)
        shown = self._in_range(d, "values" if at is None else "values, at",
                               _heights_range(values, at, d.values, baseline), says)
        colors = _colors(color, d.keys, d.keys if places is None else sorted(places, key=places.get))
        drawn = self._gap(self._share, stroke_width)
        self.outlined = len(shown) > 1 and drawn < FINE
        self._runs: list[tuple[int, int]] = []  # the cells each member draws, [first, past the last)
        self._picked: list = []                 # each selection made: (its group, the cells it holds)
        for i in shown:
            a, b = self._runs[-1] if self._runs else (0, -1)
            if self.outlined and i == b and colors[i] == colors[a] and self._beside(i):
                self._runs[-1] = a, i + 1
            else:
                self._runs.append((i, i + 1))
        for a, b in self._runs:
            corners = [axes.c2p(x, y) for x, y in self._outline(a, b)]
            member = _LiveBar if contains_expr(corners) else Bar
            self.add(member(corners, key=self._bar_key(a), color=colors[a], fill_opacity=fill_opacity,
                            stroke_width=stroke_width, stroke_color=colors[a] if stroke_color is None else stroke_color))
        if places is not None:
            axes._bar_places = places  # the bars of a later call stand where these do

    _digits: int | None = None  # of the places in the bars' keys

    # -- the data ------------------------------------------------------------------------
    def _base(self, given, holds: str, says: str) -> float:
        lo, hi = self.axes.y_axis.x_min, self.axes.y_axis.x_max
        base = 0.0 if given is None else float(given)
        if lo - 1e-9 * abs(lo) <= base <= hi + 1e-9 * abs(hi):
            return base
        if given is None:
            raise ValueError(f"{says}: bars stand on 0, and y_range=({lo:g}, {hi:g}) leaves it out: take it in, "
                             f"{holds}, or say where they stand, baseline=")
        raise ValueError(f"{says}: baseline={base:g} is outside y_range=({lo:g}, {hi:g}): take it in, {holds}")

    def _in_range(self, d: _Data, given: str, holds: str, says: str) -> list[int]:
        """The bars inside the axis's range; what to say of one that is not and would be seen."""
        ax = self.axes
        lo, hi, bottom, top = ax.x_axis.x_min, ax.x_axis.x_max, ax.y_axis.x_min, ax.y_axis.x_max
        half, slack = d.step * self._share / 2, 1e-6 * d.step
        inside = [i for i, x in enumerate(d.at) if lo - slack <= x - half and x + half <= hi + slack]
        out = set(range(len(d.at))) - set(inside)
        # Too low to see, or left out by the range the author trimmed.
        left_out = max(.01 * abs(top - bottom), getattr(ax, "_trimmed", 0.) * max(
            (abs(v) for v in d.values if not isinstance(v, Expr)), default=0.) * (1 + 1e-9))
        seen = [i for i in sorted(out) if isinstance(d.values[i], Expr) or abs(d.values[i] - self.baseline) > left_out]
        if seen or not inside:
            i = (seen or sorted(out))[0]
            raise ValueError(f"{says}: the bar {d.keys[i]!r}, {d.step * self._share:g} wide at {d.at[i]:g}, is not inside "
                             f"x_range=({lo:g}, {hi:g}): x_range=P.bar_range({given}) holds every bar whole")
        for i in inside:
            v = d.values[i]
            if not isinstance(v, Expr) and not bottom - 1e-9 * abs(bottom) <= v <= top + 1e-9 * abs(top):
                raise ValueError(f"{says}: the bar {d.keys[i]!r} ends at {v:g}, outside y_range=({bottom:g}, {top:g}): "
                                 f"{holds} holds them all")
        return inside

    def _beside(self, i: int) -> bool:
        """Whether bar `i` stands right after the one before it."""
        return abs(self._at[i] - self._at[i - 1] - self.step) < 1e-6 * self.step

    def _gap(self, width: float, stroke_width: float) -> float:
        """What shows between two bars, in scene units; strokes keep bars apart until they are thin."""
        x, share = self._at[0], 1 / 3 if stroke_width else 1 - width
        a, b = (self.axes.c2p(v, self.baseline) for v in (x, x + share * self.step))
        return math.inf if contains_expr([*a, *b]) else float(np.linalg.norm(np.subtract(b, a)))

    # -- the shapes ----------------------------------------------------------------------
    def _outline(self, a: int, b: int) -> list:
        """The corners of the bars [a, b) as one shape, in the axes' coordinates: the foot on the
        left, the two upper corners of each bar, the foot on the right."""
        half = self.step * (1. if self.outlined else self._share) / 2
        tops = [(self._at[i] + s * half, self.values[self.keys[i]]) for i in range(a, b) for s in (-1, 1)]
        return [(tops[0][0], self.baseline), *tops, (tops[-1][0], self.baseline)]

    def _bar_key(self, i: int) -> str | None:
        if self.names:
            return self.child_key(f"bar.{self.keys[i]}")
        if self._digits is None:  # as many as tell the places of these bars apart
            self._digits = next(n for n in range(6, 18) if len({f"{v:.{n}g}" for v in self._at}) == len(self._at))
        return self.child_key(f"bar.{self._at[i]:.{self._digits}g}")

    def _cut(self, i: int) -> None:
        """Makes bar `i` the first of its member."""
        n = next(n for n, (a, b) in enumerate(self._runs) if a <= i < b)
        a, b = self._runs[n]
        if a == i:
            return
        old = self.submobjects[n]
        if is_taken(self) or is_taken(old):
            raise ValueError(
                f"plot_bars: these {len(self.keys)} bars are drawn as one outline, since the gaps between them are too "
                f"fine to see, and an animation has it already: ask for the bar {self.keys[i]!r} (bars[...], "
                "bars.select(...)) before the first animation of the bars")
        corners = old._corners(scene=True)
        left, right, k = corners[0], corners[-1], 1 + 2 * (i - a)
        foot = left + (right - left) * ((i - a) / (b - a))
        made = [type(old)([left, *corners[1:k], foot], key=old.key),
                type(old)([foot, *corners[k:-1], right], key=self._bar_key(i))]
        for m in made:
            m.match_style(old).set_z_index(old.z_index)
        members = list(self.submobjects)
        members[n:n + 1] = made
        self._runs = [*self._runs[:n], (a, i), (i, b), *self._runs[n + 1:]]
        self._set_members(members)
        self._picked = [(ref, cells) for ref, cells in self._picked if ref() is not None]
        for ref, cells in self._picked:
            ref()._set_members(self._holding(cells))

    def _holding(self, cells) -> list:
        return [m for m, (a, _) in zip(self.submobjects, self._runs) if a in cells]

    # -- what an author asks for -----------------------------------------------------------
    def _find(self, key) -> int:
        if isinstance(key, slice):
            raise TypeError("bars[a:b]: bars are taken by key: bars.select(lambda k: a <= k < b)")
        if key in self.values:
            return self.keys.index(key)
        if self.names is not None and isinstance(key, (int, np.integer)) and -len(self.keys) <= key < len(self.keys):
            return range(len(self.keys))[key]  # by its place, which no name can be mistaken for
        if self.names is None and isinstance(key, numbers.Real):  # 3 * .1 finds the bar at .3
            i = min(range(len(self._at)), key=lambda i: abs(self._at[i] - key))
            if abs(self._at[i] - key) < 1e-6 * self.step:
                return i
        raise LookupError(f"bars[{key!r}]: there is no such bar; the bars are {_few(self.keys)}")

    def _find_drawn(self, key) -> int:
        i = self._find(key)
        if not self._drawn(i):
            raise LookupError(f"bars[{key!r}]: this bar lies outside the axis's range and is not drawn")
        return i

    def _drawn(self, i: int) -> bool:
        return any(a <= i < b for a, b in self._runs)

    def __getitem__(self, key):
        i = self._find_drawn(key)
        self._cut(i)
        if self._drawn(i + 1):
            self._cut(i + 1)
        return self._holding({i})[0]

    def select(self, which) -> VGroup:
        """The bars whose key passes the test `which`, or the bars of a list of keys, as a group."""
        if not callable(which) and (isinstance(which, str) or not isinstance(which, Iterable)):
            raise TypeError(f"bars.select({which!r}): a test of the key, bars.select(lambda k: k > 3), or a list of keys; one "
                            "bar is bars[key]")
        found = [i for i, k in enumerate(self.keys) if which(k)] if callable(which) else [self._find(k) for k in which]
        cells = {i for i in found if self._drawn(i)}
        if not cells:
            raise ValueError("bars.select(...): no bar that is drawn is among those asked for")
        for i in sorted(cells):
            if i - 1 not in cells:
                self._cut(i)
            if i + 1 not in cells and self._drawn(i + 1):
                self._cut(i + 1)
        group = VGroup(*self._holding(cells))
        self._picked.append((weakref.ref(group), cells))
        return group

    def top(self, key):
        """The point at the middle of the end of a bar, where a label or an arrow goes: where the
        bar is when this is asked. It follows a value that moves."""
        i = self._find_drawn(key)
        member, (a, b) = self._member(i)
        return member._middle(1 + 2 * (i - a), b - a)

    def get_bar_labels(self, keys=None, *, color=None, font_size: float = 28, buff: float = SMALL_BUFF,
                       num_decimal_places: int | None = None, write=None) -> VGroup:
        """The value of each bar, or of those with the `keys` given, over its end (under it below
        the baseline), in the bar's colour: numbers that follow the bars.

        `write` makes a label of a value in its place, `write=lambda v: f"{100 * v:.0f}%"`, where
        the values do not move. Leave room for the labels, `P.data_range(values, zero=True,
        headroom=.15)`. Labels that would touch are refused. Those of values that move may pass
        over each other on the way, as over bars that grow together from 0, and where the values stop
        between two plays. They are refused where they touch once the values have come to rest for
        good: bring them on after, or label fewer.

        A number over a bar near an axis stands clear of the axis's line, ticks and numbers: past them
        on the side its bar goes, or beside them. One there is no such place for is refused.

        `ReplacementTransform` of the labels goes with one of the bars where both sets have the
        same bars. Where bars come or go, fade the old labels out and the new ones in: a transform
        pairs them in order, and numbers would cross from bar to bar."""
        from ._fit import words
        chosen = [i for i in range(len(self.keys)) if self._drawn(i)] if keys is None else [
            self._find_drawn(k) for k in keys]
        fixed = [v for v in (self.values[self.keys[i]] for i in chosen) if not isinstance(v, Expr)]
        places = moving = num_decimal_places
        if places is None:  # what the values need, up to three figures of the largest
            top = max(map(abs, fixed), default=0.)
            most = max(0, 2 - math.floor(math.log10(top))) if top else 0
            places = next((n for n in range(most) if all(abs(round(v, n) - v) < 1e-9 * top for v in fixed)), most)
            moving = places or 2
        made = []
        for i in chosen:
            key = self.keys[i]
            v = self.values[key]
            style = self._member(i)[0].get_color() if color is None else color
            if write is None:
                label = self._number(v, moving if isinstance(v, Expr) else places, font_size=font_size, color=style)
            elif isinstance(v, Expr):
                raise ValueError("get_bar_labels(write=...): the values follow a tracker, and a label is written once: "
                                 "leave out write= for numbers that follow it")
            else:
                label = words(write(v), font_size, self.axes.y_axis.font, color=style)
            up = self._up(i)
            down = not isinstance(v, Expr) and v < self.baseline
            label.next_to(self.top(key), -up if down else up, buff=buff)
            if isinstance(v, Expr):  # to the other side of the end while the bar goes down
                sizes = label.width, label.height, 0.
                if self.axes.y_axis.x_min < self.baseline:  # as large as the number is then
                    sizes = _size_then(label, up)
                label.shift([X.where(v < self.baseline, -(2 * buff * u + np.sign(u) * size), 0.) if u else 0.
                             for u, size in zip(up, sizes)])
            made.append(label)
        struck = self._clear(made, chosen, buff)
        touching = self._touching(made, chosen)
        moving = any(isinstance(self.values[self.keys[i]], Expr) for i in chosen)
        if touching is not None:
            pair, said = touching
            if not any(isinstance(self.values[self.keys[i]], Expr) for i in pair):
                raise ValueError(said)
        if moving or struck:
            self._settle_later(made, chosen, None if touching is None else touching[1], struck, moving)
        return VGroup(*made)

    def _clear(self, labels, chosen, buff: float) -> list:
        """Moves the labels off what is drawn of the axes (`_label_room`). Those that stay struck:
        each with what strikes it, and what to say of it."""
        from ._label_room import BESIDE, Part, Room, box_of

        up = self._up(chosen[0]) if chosen else UP
        base = self.axes.c2p(self._at[chosen[0]] if chosen else 0., self.baseline)
        if np.count_nonzero(up) != 1 or contains_expr(list(base)):
            return []
        room, struck = Room(self.axes, up, base), []
        bars = {i: Part(box, 0., BESIDE, f"hidden in part by the bar {self.keys[i]!r}, of its own colour", self._member(i)[0])
                for i in range(len(self.keys)) if self._drawn(i) and (box := self._box(i)) is not None}
        boxes = {n: b for n, m in enumerate(labels) if (b := box_of(m)) is not None}
        for n, (label, i) in enumerate(zip(labels, chosen)):
            v = self.values[self.keys[i]]
            if isinstance(v, Expr):
                room.follow(label, v, self.baseline, self.top(self.keys[i]), buff)
            elif n in boxes and i in bars:
                part = room.place(label, v < self.baseline, [b for j, b in bars.items() if j != i],
                                  [b for m, b in boxes.items() if m != n], np.ptp(bars[i].box[room.along::2]) / 2)
                boxes[n] = box_of(label)
                if part is not None:
                    form = ("leave more room for it, y_range=P.data_range(values, zero=True, headroom=.15)" if part in room.across
                            else "make it smaller, font_size=, or label fewer, keys=[...]")
                    struck.append((label, part.mob, f"get_bar_labels: the label of the bar {self.keys[i]!r} is {part.says}: {form}"))
        return struck

    def _box(self, i: int) -> np.ndarray | None:
        """The box of bar `i` in the scene, None where it follows a value."""
        member, (a, _) = self._member(i)
        corners = member._corners(True)
        if contains_expr(corners):
            return None
        n = 1 + 2 * (i - a)
        ends = np.asarray(corners[[n, n + 1]], dtype=float)[:, :2]
        ground = np.subtract(corners[-1], corners[0])[:2].astype(float)
        feet = np.where(np.abs(ground) > np.abs(ground[::-1]), ends, np.asarray(corners[0], dtype=float)[:2])
        both = np.concatenate([ends, feet])
        return np.concatenate([both.min(0), both.max(0)])

    def _touching(self, labels, chosen, held=None) -> tuple | None:
        """Two bars whose labels touch, each compared with those it lies under or over, and what to say
        of them: at the values the labels start at, or those `held` gives (`regions.at_base`), each
        number as wide as it is then."""
        from ._fit import TOUCH
        boxes = []
        for m, i in zip(labels, chosen):
            token = OWN_READS_LIVE.set(held is not None)
            try:
                x0, y0, x1, y1 = at_base([*m.get_corner(DL)[:2], *m.get_corner(UR)[:2]], "get_bar_labels", held)
            except (NotImplementedError, ValueError):  # placed by what only the engine knows
                continue
            finally:
                OWN_READS_LIVE.reset(token)
            boxes.append((x0, x1, y0, y1, i))
        boxes.sort()
        for n, (_, right, low, high, i) in enumerate(boxes):
            for left, _, bottom, top, j in boxes[n + 1:]:
                if left >= right + TOUCH:
                    break
                if bottom < high + TOUCH and low < top + TOUCH:
                    return (i, j), (f"get_bar_labels: the labels of the bars {self.keys[i]!r} and {self.keys[j]!r} touch: "
                                    "label fewer, keys=[...], or make them smaller, font_size=")
        return None

    def _settle_later(self, labels, chosen, said: str | None, struck=(), moving: bool = True) -> None:
        """Labels of values that move: refused at the compile where those the scene shows touch as the
        values come to rest, or where they touch at the start (`said`) and no one can say where that
        is. A label that has left the screen before its value moves again is not compared. And those
        `struck` by a part of the axes, where the scene shows both."""
        from palladion.layout.ink import Reads, Unread

        def gone(compiler, reads, label, value) -> bool:
            nodes = {id(h.node) for h in label.get_family() if h.node is not None}
            writers = [w for node, prop, _ in reads.followed([value]) for w in compiler.writers(node, prop)]
            return any(compiler.before(item, w) for item in compiler.items if writers and manim_flags(item)[1] and any(
                id(h.node) in nodes for m in item.mobjects for h in m.get_family()) for w in writers)

        def settle(compiler) -> None:
            asked = vars(compiler).setdefault("_bar_labels_settled", set())
            if id(settle) in asked:
                return
            asked.add(id(settle))
            held, reads = {id(h) for h in compiler._declaring_handles()}, Reads(compiler)
            for label, part, why in struck:
                if id(label) in held and id(part) in held:
                    raise ValueError(why)
            if not moving:
                return
            shown = [(m, i) for m, i in zip(labels, chosen) if id(m) in held] or zip(labels, chosen)  # or only copies
            try:
                shown = [(m, i) for m, i in shown if not gone(compiler, reads, m, self.values[self.keys[i]])]
                found = self._touching(*zip(*shown), reads.rest) if shown else None
            except Unread as e:
                if said is not None:
                    raise ValueError(f"{said}. They touch as they start, and {e}") from None
                return
            if found is not None:
                raise ValueError(found[1])

        for m in labels:
            m._settle_form = settle

    def _up(self, i: int) -> np.ndarray:
        """The way a positive bar goes, in the scene: across the line the bars stand on."""
        d = self._member(i)[0]._ground()
        if contains_expr(d):
            return UP
        return np.round(np.array([-d[1], d[0], 0.]) / np.hypot(d[0], d[1]), 9) + 0.

    def _number(self, v, places: int, **style):
        y = self.axes.y_axis
        made = y.label_constructor if isinstance(y.label_constructor, InWords) else None  # as the axis's numbers
        if not isinstance(v, Expr):
            return decimal_number(v, num_decimal_places=places, mob_class=made, **style)
        from palladion.tex import DecimalNumber

        if made is not None:
            style = {**style, "font": made.font, "font_size": WORDS * style["font_size"]}
        return DecimalNumber(v, num_decimal_places=places, value_range=(y.x_min, y.x_max), **style)

    def _member(self, i: int) -> tuple:
        """What draws bar `i`, and the cells it draws."""
        return next((m, (a, b)) for m, (a, b) in zip(self.submobjects, self._runs) if a <= i < b)

    def _copied(self) -> None:
        super()._copied()
        self._picked = []

    def _draw_change(self, item):
        """`(what is drawn between, its changes, whose places it takes, what takes its)` of a `ReplacementTransform` into
        other bars, the last two by node; None where the target changes shape by itself: the bars match one for one,
        or the target is something else."""
        other = item.target_mobject
        if not isinstance(other, Bars) or item.path_arc or (
                not self.outlined and not other.outlined and self._runs == other._runs
                and self.names == other.names and self._at == other._at):
            return None

        def key(role: str) -> str | None:
            return None if item.key is None else f"{item.key}.{role}"

        pieces = _pieces(self, other)
        n = len(pieces)
        # One progress, or one for each shape where they start one after another.
        progress = [Tracker(key=key("progress"))] if not item.lag_ratio else [
            Tracker(key=key(f"progress.{i}")) for i in range(n)]
        for tracker in progress:
            tracker.value = 0., 0.
        us = [tracker.read("value") for tracker in progress]
        shapes = [_piece(*piece, us[i % len(us)], key(f"morph.{i}")) for i, piece in enumerate(pieces)]
        places, last = {}, next(m for m, _, _ in pieces if m is not None)
        for shape, (m, _, _) in zip(shapes, pieces):  # one that comes out of the ground lies by its neighbour
            places[id(shape.node)] = (last := m or last).node
        ends = {id(m.node): shape.node for shape, (_, m, _) in zip(shapes, pieces) if m is not None}
        return VGroup(*shapes), lambda: [Change(tracker, "value", lambda p, *now, i=i: (item.alpha(p, i, n), 0.))
                                         for i, tracker in enumerate(progress)], places, ends

    def __repr__(self) -> str:
        return f"<{type(self).__name__} of {len(self.keys)}, {self.keys[0]!r} to {self.keys[-1]!r}>"


class _LiveBar(MovingRegion):
    """A bar, or an outline of several, that follows a value: `Bars._outline`'s corners."""

    def __init__(self, corners, **style):
        super().__init__(corners, **style)

    def _corners(self, scene: bool = False) -> np.ndarray:
        """Its corners as made, where they are now in its own coordinates or in the scene."""
        if not scene:
            return self._vertices
        return np.array([list(self._vertex(i)) for i in range(len(self._vertices))], dtype=object)

    def _middle(self, k: int, cells: int):
        return self._placed_point(self._vertices[k] + (self._vertices[-1] - self._vertices[0]) / (2 * cells))

    def _ground(self):
        return difference(self._vertex(-1), self._vertex(0))


class Bar(Polygon):
    """The same with numbers for corners."""

    def __init__(self, corners, **style):
        super().__init__(*corners, **style)

    def _corners(self, scene: bool = False) -> np.ndarray:
        return np.asarray(self.get_start_anchors() if scene else self._local_points(False)[0::4])

    def _middle(self, k: int, cells: int):
        """The point in the scene half a bar along the ground from corner `k`, of an outline of `cells` bars."""
        p = self._points[::4]
        return self._world_point(p[k] + (p[-1] - p[0]) / (2 * cells))

    def _ground(self):
        """From its left foot to its right one, in the scene."""
        ends = self.get_start_anchors()
        return difference(ends[-1], ends[0])


_LiveBar.__name__ = _LiveBar.__qualname__ = "Bar"  # what a message calls it


def _heights_range(values, at, heights, baseline) -> str:
    """The `y_range=` to write for bars of these values."""
    if any(isinstance(v, Expr) for v in heights):
        given = "[least, greatest]"
    else:
        given = "[values(k) for k in at]" if callable(values) else "values"
    if baseline:
        given = f"[{given}, {baseline:g}]"
    says = f"y_range=P.data_range({given}{'' if baseline else ', zero=True'})"
    return f"{says}, with the least and the greatest value the bars reach," if "least" in given else says


def _colors(color, keys, known) -> list[Color]:
    """The colour of each bar: one for all, a function of the key, a dict by key (blue for the
    rest), or a list spread as a gradient over the bars, or over all the names the axis has a place
    for, so that a name keeps its colour. `known` are the keys a dict may name."""
    if callable(color):
        return [Color(color(k)) for k in keys]
    if isinstance(color, Mapping):
        for k in color:
            if k not in known:
                raise ValueError(f"plot_bars: color= names the bar {k!r}, which is not there")
        return [Color(color.get(k, BLUE)) for k in keys]
    if isinstance(color, list):
        spread = dict(zip(known, mm.color_gradient([Color(c) for c in color], len(known))))
        return [spread[k] for k in keys]
    return [Color(color)] * len(keys)


# -- growing -----------------------------------------------------------------------------
class GrowBars(GrowFromPoint):
    """Puts bars on screen and grows them from the line they stand on: all the bars of a plot, one
    bar or a selection. `lag_ratio=.1` starts them one after another."""

    _OWN_SCALE = None

    def __init__(self, bars, **kwargs):
        super().__init__(bars, None, None, **kwargs)

    def _start(self, target) -> None:
        bar = next((m for m in self.mobjects[0].get_family() if m.node is not None), None)
        if not isinstance(bar, (_LiveBar, Bar)):
            raise TypeError(f"GrowBars grows the bars of ax.plot_bars, all or some of them, not {self.mobjects[0]!r}")
        x, y = bar._corners()[0][:2]  # its foot, where it stands when this starts
        world = [bar.node.read_world(i, captured=True) for i in range(16)]
        foot = [world[i] * x + world[4 + i] * y + world[12 + i] for i in range(3)]
        dx, dy, *_ = bar._ground()
        if not contains_expr([dx, dy]) and min(abs(dx), abs(dy)) > 1e-6 * max(abs(dx), abs(dy)):
            raise ValueError("GrowBars grows bars that go straight up, down or across, and these stand on a slanting line: "
                             "grow them first and turn the plot after, or bring them on with FadeIn")
        across = not contains_expr([dx, dy]) and abs(dy) > abs(dx)  # a plot turned on its side
        target.stretch(0, 0 if across else 1, about_point=foot)


# -- from one set of bars to another -------------------------------------------------------
def _size_then(label, up) -> tuple:
    """The size of a number that changes along `up`, at each instant."""
    token = OWN_READS_LIVE.set(True)
    try:
        return label.width if up[0] else 0., label.height if up[1] else 0., 0.
    finally:
        OWN_READS_LIVE.reset(token)


def _pieces(old: Bars, new: Bars) -> list:
    """What is drawn between two sets of bars: `(member of old, member of new, pieces)`, either
    member None where that set has no bar, each piece the cell and the stretch of it on either
    side, `((cell of the member, from, to) or None, the same)`, in order along the axis."""
    found: dict = {}

    def put(i, j, a, b):
        sides = []
        for bars, cell in ((old, i), (new, j)):
            if cell is None:
                sides.append((None, None))
                continue
            n = next(n for n, (s, e) in enumerate(bars._runs) if s <= cell < e)
            low = bars._at[cell] - bars.step / 2
            sides.append((n, (cell - bars._runs[n][0], (a - low) / bars.step, (b - low) / bars.step)))
        (m, p), (n, q) = sides
        found.setdefault((m, n), []).append((a, p, q))

    cells = [[i for s, e in bars._runs for i in range(s, e)] for bars in (old, new)]
    if old.names is not None or new.names is not None:
        places = [{bars.keys[i]: i for i in c} for bars, c in zip((old, new), cells)]
        for bars, side in ((old, 0), (new, 1)):
            for key, i in places[side].items():
                other = places[1 - side].get(key) if (old.names is None) == (new.names is None) else None
                if side == 1 and other is not None:
                    continue
                a = bars._at[i] - bars.step / 2
                _whole(found, (old, new), (i, other) if side == 0 else (other, i), a)
    else:
        tiny = 1e-6 * min(old.step, new.step)
        spans = [[(bars._at[i] - bars.step / 2, bars._at[i] + bars.step / 2, i) for i in c]
                 for bars, c in zip((old, new), cells)]
        cuts = sorted({v for side in spans for a, b, _ in side for v in (a, b)})
        cuts = [v for k, v in enumerate(cuts) if k == 0 or v - cuts[k - 1] > tiny]
        at = [0, 0]
        for a, b in zip(cuts, cuts[1:]):
            here = [None, None]
            for side in (0, 1):
                while at[side] < len(spans[side]) and spans[side][at[side]][1] <= a + tiny:
                    at[side] += 1
                if at[side] < len(spans[side]) and spans[side][at[side]][0] <= a + tiny:
                    here[side] = spans[side][at[side]][2]
            if here != [None, None]:
                put(*here, a, b)
    return [(None if m is None else old.submobjects[m], None if n is None else new.submobjects[n],
             [(p, q) for _, p, q in sorted(pieces, key=lambda t: t[0])])
            for (m, n), pieces in sorted(found.items(), key=lambda kv: min(t[0] for t in kv[1]))]


def _whole(found, sets, cells, a) -> None:
    """Bars matched by name: each whole."""
    sides = []
    for bars, cell in zip(sets, cells):
        if cell is None:
            sides.append((None, None))
        else:
            n = next(n for n, (s, e) in enumerate(bars._runs) if s <= cell < e)
            sides.append((n, (cell - bars._runs[n][0], 0., 1.)))
    (m, p), (n, q) = sides
    found.setdefault((m, n), []).append((a, p, q))


def _piece(source, target, pieces, u, key) -> MovingRegion:
    """The pieces between one member and another as one shape: at `u` 0 it lies on the first and at
    1 on the second, each read where the engine has it."""
    from palladion.paint.node import between

    ends = [_Side(source), _Side(target)]
    points = []
    for p, q in pieces:
        a, b = ends[0].corners(p), ends[1].corners(q)
        if a is None:  # no bar there: from the baseline, at its own place
            a = [b[0], b[0], b[3], b[3]]
        if b is None:
            b = [a[0], a[0], a[3], a[3]]
        points += [tuple(s + u * (t - s) for s, t in zip(v, w)) for v, w in zip(a, b)]
    shape = MovingRegion(points, key=key, stroke_width=0)
    known = [m for m in (source, target) if m is not None]
    stroked = all(m.get_stroke_width() for m in known) and len(pieces) == 1
    for prop, size in (("fill_color", 3), ("fill_opacity", 1), *((("stroke_color", 3), ("stroke_opacity", 1),
                                                                   ("stroke_width", 1)) if stroked else ())):
        first, last = ([m.node.read(prop, i) for i in range(size)] for m in (known[0], known[-1]))
        value = [s if len(known) == 1 else s + u * (t - s) for s, t in zip(first, last)]
        setattr(shape.node, prop, tuple(value) if size > 1 else value[0])
    between(shape.node, known[0].node, known[-1].node, u)
    first, last = known[0].node.read("opacity"), known[-1].node.read("opacity")
    shape.node.opacity = first if len(known) == 1 else first + u * (last - first)
    return shape


class _Side:
    """A member of either set, its corners where the engine draws them."""

    def __init__(self, member):
        self.member = member
        if member is None:
            return
        self.local = member._corners()
        self.count = (len(self.local) - 2) // 2
        world = [member.node.read_world(i) for i in (0, 1, 4, 5, 12, 13)]
        self.world = lambda x, y: tuple(world[i] * x + world[2 + i] * y + world[4 + i] for i in (0, 1))

    def corners(self, piece):
        """The four corners of a stretch of one bar: foot, top, top, foot."""
        if piece is None:
            return None
        cell, a, b = piece
        left, right, tops = self.local[0], self.local[-1], self.local[1 + 2 * cell:3 + 2 * cell]
        out = []
        for f, low in ((a, True), (a, False), (b, False), (b, True)):
            p, q, f = (left, right, (cell + f) / self.count) if low else (*tops, f)
            out.append(self.world(*(p[i] + (q[i] - p[i]) * f for i in (0, 1))))
        return out


__all__ = ["Bars", "GrowBars", "bar_range"]

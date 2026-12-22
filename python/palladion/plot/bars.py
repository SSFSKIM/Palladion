"""Bars on axes: `bar_range` for the axis they stand along, `Axes.plot_bars`, and the change
from one set of bars to another.

**Cells.** A bar owns the stretch of the axis half a spacing to each side of its value, its
cell, and is drawn `width` of it wide. Where the gaps that leaves are finer than a picture
shows (`FINE`), bars side by side in one colour are one outline, each as wide as its cell. The
members of `Bars` are its bars, or its outlines; `_runs` says which cells each draws, and a
selection inside an outline cuts it there.

**A change of bars** (`BarsTransform`, what `ReplacementTransform` makes of two `Bars`) is a
morph by place, not by order. Both sets are cut at the edges of all their cells. A piece keeps
its part of the axis and goes from the height one set has there to the height the other has;
where one has no bar it grows from the baseline or shrinks to it. So 10 bars split into the 40
that stand where they stood, and nothing slides along the axis. Named bars go by name."""

from __future__ import annotations

import math
import numbers
import weakref
from collections.abc import Iterable, Mapping
from dataclasses import dataclass

import numpy as np

from palladion import expr as X
from palladion.animation._base import ManimAnimation
from palladion.animation.growing import GrowFromPoint
from palladion.expr import Expr
from palladion.geometry import Polygon
from palladion.mobject import ValueTracker, VGroup
from palladion.mobject import manim_math as mm
from palladion.mobject.handle import is_taken
from palladion.mobject.values import fold
from palladion.rate import smooth
from palladion.tex.matrix import KeyedGroup
from palladion.theme.colors import BLUE, Color
from palladion.theme.constants import DOWN, SMALL_BUFF, UP
from palladion.timeline.animation import Change

from ._ranges import BarRange, _tidy
from ._values import contains_expr
from .numbers import decimal_number
from .regions import MovingRegion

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
    size = places[-1] - places[0]
    if gaps:  # the whole extent says the spacing better than one difference of two floats
        step = _tidy(size / round(size / step)) if abs(size / step - round(size / step)) < 1e-6 else step
    return _Data([keys[i] for i in order], places, [heights[i] for i in order], None, step)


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
    bar (`cross_at=` puts it elsewhere). Bars given by name have their names on the axis.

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
    if sets[0].names is not None:
        names = list(dict.fromkeys(n for d in sets for n in d.names))
        if any(d.names != names for d in sets):
            raise ValueError(f"{says}: bars that share an axis by name have the same names in the same order: give a "
                             "value to each in every dict, 0 where there is none")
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
    out = BarRange(_tidy(min(a for a, _ in ends)), _tidy(max(b for _, b in ends)), coarse.step)
    out.first = coarse.at[0]
    out.names = None if coarse.names is None else dict(zip(coarse.at, coarse.names))
    return out


# -- the bars ----------------------------------------------------------------------------
class Bars(KeyedGroup):
    """Bars on axes, made by `ax.plot_bars`.

        bars = ax.plot_bars({k: chance(k) for k in range(11)}, color=P.BLUE)
        scene.play(P.GrowBars(bars))
        scene.play(bars[3].animate.set_color(P.YELLOW))                      # the bar at 3
        scene.play(bars.select(lambda k: k > 6).animate.set_opacity(.3))     # a range

    `bars[key]` is the bar at a value or with a name. `bars.select(...)` takes a test of the key,
    or a list of keys, and gives the group of those bars. `bars.values[key]` is the value it is
    drawn from, `bars.top(key)` the point at the middle of its end, and `bars.keys` lists them
    from left to right. Values written as expressions of trackers move the bars on screen.

    `ReplacementTransform(bars, others)` changes to other values. A change of the number of bars
    splits or joins the bars that stand in the same place; bars given by name keep their names.

    Where the gaps between bars would be too fine to see, the bars are one outline, drawn
    without gaps. Bars are still taken by key; ask for them (`bars[3]`, `bars.select`) before
    the first animation of the bars, since a part is cut out of the outline then."""

    def __init__(self, axes, values, at=None, *, width: float = .85, color=BLUE, fill_opacity: float = 1.,
                 stroke_width: float = 0., stroke_color=None, baseline: float | None = None, key: str | None = None):
        super().__init__(key=key)
        says = "plot_bars"
        d = _read(values, at, says)
        if not (isinstance(width, numbers.Real) and 0 < width <= 1):
            raise ValueError(f"{says}: width={width!r} is a share of the distance between bars, above 0 and up to 1")
        self.axes, self.keys, self._share = axes, tuple(d.keys), float(width)
        self.values = dict(zip(d.keys, d.values))
        self.names, self._at, self.step = d.names, d.at, d.step
        self.baseline = self._base(baseline, says)
        shown = self._shown(d, says)
        colors = _colors(color, d.keys)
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
            member = _Bar if contains_expr(corners) else _FixedBar
            self.add(member(corners, key=self._bar_key(a), color=colors[a], fill_opacity=fill_opacity,
                            stroke_width=stroke_width, stroke_color=colors[a] if stroke_color is None else stroke_color))

    # -- the data ------------------------------------------------------------------------
    def _base(self, given, says: str) -> float:
        lo, hi = self.axes.y_axis.x_min, self.axes.y_axis.x_max
        base = 0.0 if given is None else float(given)
        if isinstance(lo, Expr) or lo - 1e-9 * abs(lo) <= base <= hi + 1e-9 * abs(hi):
            return base
        if given is None:
            raise ValueError(f"{says}: bars stand on 0, and y_range=({lo:g}, {hi:g}) leaves it out: take it in, "
                             "P.data_range(values, zero=True), or say where they stand, baseline=")
        raise ValueError(f"{says}: baseline={base:g} is outside y_range=({lo:g}, {hi:g})")

    def _shown(self, d: _Data, says: str) -> list[int]:
        """The bars inside the axis's range; what to say of one that is not and would be seen."""
        ax = self.axes
        lo, hi, bottom, top = ax.x_axis.x_min, ax.x_axis.x_max, ax.y_axis.x_min, ax.y_axis.x_max
        if any(isinstance(v, Expr) for v in (lo, hi, bottom, top)):
            return list(range(len(d.at)))
        half, slack = d.step * self._share / 2, 1e-6 * d.step
        inside = [i for i, x in enumerate(d.at) if lo - slack <= x - half and x + half <= hi + slack]
        out = set(range(len(d.at))) - set(inside)
        seen = [i for i in sorted(out) if isinstance(d.values[i], Expr)
                or abs(d.values[i] - self.baseline) > .01 * abs(top - bottom)]
        if seen or not inside:
            i = (seen or sorted(out))[0]
            raise ValueError(f"{says}: the bar {d.keys[i]!r}, {d.step * self._share:g} wide at {d.at[i]:g}, is not inside "
                             f"x_range=({lo:g}, {hi:g}): x_range=P.bar_range(values) holds every bar whole")
        for i in inside:
            v = d.values[i]
            if not isinstance(v, Expr) and not bottom - 1e-9 * abs(bottom) <= v <= top + 1e-9 * abs(top):
                raise ValueError(f"{says}: the bar {d.keys[i]!r} ends at {v:g}, outside y_range=({bottom:g}, {top:g}): "
                                 "y_range=P.data_range(values, zero=True) holds them all")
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
        return self.child_key(f"bar.{self.keys[i] if self.names else format(self._at[i], 'g')}")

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
            m.match_style(old)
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
        near = ", ".join(map(repr, self.keys[:4])) + (f", ..., {self.keys[-1]!r}" if len(self.keys) > 4 else "")
        raise KeyError(f"bars[{key!r}]: there is no such bar; the bars are {near}")

    def _drawn(self, i: int) -> bool:
        return any(a <= i < b for a, b in self._runs)

    def __getitem__(self, key):
        i = self._find(key)
        if not self._drawn(i):
            raise KeyError(f"bars[{key!r}]: this bar lies outside the axis's range and is not drawn")
        self._cut(i)
        if self._drawn(i + 1):
            self._cut(i + 1)
        return self._holding({i})[0]

    def select(self, which) -> VGroup:
        """The bars whose key passes the test `which`, or the bars of a list of keys, as a group."""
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
        """The point at the middle of the end of a bar, where a label or an arrow goes. It
        follows a value that moves."""
        i = self._find(key)
        return self.axes.c2p(self._at[i], self.values[self.keys[i]])

    def get_bar_labels(self, keys=None, *, color=None, font_size: float = 28, buff: float = SMALL_BUFF,
                       num_decimal_places: int | None = None, write=None) -> VGroup:
        """The value of each bar, or of those with the `keys` given, over its end (under it below
        the baseline), in the bar's colour: numbers that follow the bars.

        `write` makes a label of a value in its place, `write=lambda v: f"{100 * v:.0f}%"`, where
        the values do not move. Leave room for the labels, `P.data_range(values, zero=True,
        headroom=.15)`. Labels that would touch are refused."""
        from ._fit import TOUCH, words
        chosen = [i for i in range(len(self.keys)) if self._drawn(i)] if keys is None else [self._find(k) for k in keys]
        fixed = [v for v in (self.values[self.keys[i]] for i in chosen) if not isinstance(v, Expr)]
        places = num_decimal_places
        if places is None:  # what the values need, up to three figures of the largest
            top = max(map(abs, fixed), default=0.)
            most = max(0, 2 - math.floor(math.log10(top))) if top else 0
            places = next((n for n in range(most) if all(abs(round(v, n) - v) < 1e-9 * top for v in fixed)), most)
        made = []
        for i in chosen:
            key = self.keys[i]
            v = self.values[key]
            style = self._holding_cell(i).get_color() if color is None else color
            if write is None:
                label = self._number(v, places, font_size=font_size, color=style)
            elif isinstance(v, Expr):
                raise ValueError("get_bar_labels(write=...): the values follow a tracker, and a label is written once: "
                                 "leave out write= for numbers that follow it")
            else:
                label = words(write(v), font_size, color=style)
            down = not isinstance(v, Expr) and v < self.baseline
            made.append(label.next_to(self.top(key), DOWN if down else UP, buff=buff))
        for a, b, i, j in zip(made, made[1:], chosen, chosen[1:]):
            boxes = [(m.get_left()[0], m.get_right()[0], m.get_bottom()[1], m.get_top()[1]) for m in (a, b)]
            if contains_expr(boxes):
                continue
            (l0, r0, b0, t0), (l1, r1, b1, t1) = boxes
            if l1 < r0 + TOUCH and l0 < r1 + TOUCH and b1 < t0 + TOUCH and b0 < t1 + TOUCH:
                raise ValueError(f"get_bar_labels: the labels of the bars {self.keys[i]!r} and {self.keys[j]!r} touch: label "
                                 "fewer, keys=[...], or make them smaller, font_size=")
        return VGroup(*made)

    def _number(self, v, places: int, **style):
        if not isinstance(v, Expr):
            return decimal_number(v, num_decimal_places=places, **style)
        from palladion.tex import DecimalNumber

        y = self.axes.y_axis
        return DecimalNumber(v, num_decimal_places=places or 2, value_range=(y.x_min, y.x_max), **style)

    def _holding_cell(self, i: int):
        return next(m for m, (a, b) in zip(self.submobjects, self._runs) if a <= i < b)

    def _copied(self) -> None:
        super()._copied()
        self._picked = []

    def _change_to(self, other, kwargs):
        """What `ReplacementTransform` into `other` is: None (itself) where each bar has its
        counterpart there, and what `other` is not bars."""
        if not isinstance(other, Bars) or (not self.outlined and not other.outlined and self._runs == other._runs
                                           and self.names == other.names and self._at == other._at):
            return None
        return BarsTransform(self, other, **kwargs)


class _Bar(MovingRegion):
    """A bar, or an outline of several, that follows a value: `Bars._outline`'s corners."""

    def __init__(self, corners, **style):
        super().__init__(corners, **style)

    def _corners(self, scene: bool = False) -> np.ndarray:
        """Its corners as made, where they are now in its own coordinates or in the scene."""
        if not scene:
            return self._vertices
        return np.array([list(self._vertex(i)) for i in range(len(self._vertices))], dtype=object)


class _FixedBar(Polygon):
    """The same with numbers for corners."""

    def __init__(self, corners, **style):
        super().__init__(*corners, **style)

    def _corners(self, scene: bool = False) -> np.ndarray:
        return np.asarray(self.get_start_anchors() if scene else self._local_points(False)[0::4])


def _colors(color, keys) -> list[Color]:
    """The colour of each bar: one for all, a function of the key, a dict by key (blue for the
    rest), or a list spread over the bars as a gradient."""
    if callable(color):
        return [Color(color(k)) for k in keys]
    if isinstance(color, Mapping):
        for k in color:
            if k not in keys:
                raise ValueError(f"plot_bars: color= names the bar {k!r}, which is not there")
        return [Color(color.get(k, BLUE)) for k in keys]
    if isinstance(color, list):
        return mm.color_gradient(color, len(keys))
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
        if not isinstance(bar, (_Bar, _FixedBar)):
            raise TypeError(f"GrowBars grows the bars of ax.plot_bars, all or some of them, not {self.mobjects[0]!r}")
        x, y = bar._corners()[0][:2]  # its foot, where it stands when this starts
        world = [bar.node.read_world(i, captured=True) for i in range(16)]
        target.stretch(0, 1, about_point=[world[i] * x + world[4 + i] * y + world[12 + i] for i in range(3)])


# -- from one set of bars to another -------------------------------------------------------
class BarsTransform(ManimAnimation):
    """The change `ReplacementTransform(bars, others)` makes where the two sets do not match bar
    for bar (the module docstring)."""

    def __init__(self, mobject, target_mobject, *, run_time=1.0, rate_func=smooth, **kwargs):
        super().__init__(mobject, run_time=run_time, rate_func=rate_func, **kwargs)
        self.target_mobject = target_mobject
        self._progress = None
        self._drawing = None

    def drawn_elsewhere(self) -> list:
        return [(self.mobject, self.target_mobject, "play_and_after")]

    def _handles(self) -> list:
        return [*self.mobjects, self.target_mobject, *(h for h in (self._drawing, self._progress) if h is not None)]

    def _copy_tree(self, made: dict):
        new = super()._copy_tree(made)
        new._progress = new._drawing = None
        return new

    def _child(self, role: str) -> str | None:
        return None if self.key is None else f"{self.key}.{role}"

    def _set_up(self):
        self._progress = ValueTracker(0., key=self._child("progress"))
        u = self._progress.value
        self._drawing = VGroup(*(_piece(source, target, pieces, u, self._child(f"morph.{i}"))
                                 for i, (source, target, pieces) in enumerate(_pieces(self.mobject, self.target_mobject))))
        return None

    def replaces(self):
        return [(self._drawing, self.mobject)]

    def introduces(self):
        return [self._progress]

    def introduces_at_end(self):
        return [] if self.remover else [(self.target_mobject, self._drawing)]

    def removes(self):
        return [self._drawing, self._progress]

    def changes(self) -> list[Change]:
        self._ready()
        return [Change(self._progress.node, "value", lambda p, *cur: (self.alpha(p), 0.))]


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

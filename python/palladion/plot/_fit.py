"""Axes that fit an area: the one place where an axis's length, steps and labels are decided
(docs/doperpowers/specs/2026-12-22-c3-adaptive-layout-design.md, sections 1 and 2).

A fit takes what the author asked for and settles each axis's `Plan`: where its range starts
and how long it is, how far its line runs on past the range to carry the tip, the values it
ticks, and its numbers, made and measured. `Axes` and `NumberLine` build from the plans and
decide none of it.

**Room.** Whatever an axis needs room for hangs at a fraction of a range (a number at its
value, a name at the end) and reaches a measured distance to each side of that point,
whatever the length. So the longest range that keeps all of it inside the area is a closed
formula (`_span`), taken once across the area and once up it.

**Steps.** An axis given its step keeps it, and labels that touch are refused by name. One
that was not (a range of two numbers, or `data_range`'s) starts from the finest round step
its length suits and takes the next coarser one while its numbers are crowded."""

from __future__ import annotations

import math
from collections.abc import Iterator, Mapping
from dataclasses import dataclass
from decimal import Decimal
from types import SimpleNamespace

import numpy as np

from palladion.mobject import Mobject
from palladion.theme.constants import DEFAULT_ARROW_TIP_LENGTH, DL, UR

from ._ranges import BarRange, DataRange, multiple, multiples_of, round_step
from .scale import LinearBase

TOUCH = 0.08            # labels nearer than this read as one
BESIDE = 0.06           # between the other axis and a number asked for where it crosses
ROOM = (0.45, 0.2)      # what an axis that chooses its step leaves between numbers, across and up
SPACING = (0.7, 0.5)    # and the least distance between its ticks
TIP_GAP = 0.12          # the line that shows between the end of the range and the tip
NAME_GAP = 0.15         # between a name and what it stands beside
WORDS = 0.7             # the font size of words beside numbers of size 1 (they look alike)
TIP = 0.2               # the length and width of a tip on axes fitted to an area
LEAST = 0.5             # a range shorter than this is no plot
SMALLER = 'axis_config={"font_size": ...}'


@dataclass
class _Part:
    """What hangs at a fraction of a range and reaches `before` and `after` that point."""

    at: float
    before: float
    after: float


def _need(parts: list[_Part], length: float) -> float:
    """The room a range of `length` takes with all its parts."""
    return max(p.before + q.after + (q.at - p.at) * length for p in parts for q in parts)


def _span(room: float, parts: list[_Part]) -> tuple[float, float]:
    """The longest range whose parts all lie in [0, room], as (start, length). Asked where
    one of length `LEAST` fits."""
    length = min((room - p.before - q.after) / (q.at - p.at) for p in parts for q in parts if q.at > p.at + 1e-9)
    return max(p.before - p.at * length for p in parts), length


@dataclass
class _Label:
    """A number or label: its value and the fraction of the range it stands at, its box about
    that point (left, bottom, right, top), its text for messages, and its object as made at
    `point`."""

    value: float
    at: float
    box: tuple[float, float, float, float]
    text: str
    mob: Mobject
    point: np.ndarray
    base: float | None = None  # words made from a string: how far over the point they stand


def _moved(box, x: float, y: float):
    return box[0] + x, box[1] + y, box[2] + x, box[3] + y


def _near(a, b, room: float) -> bool:
    """Whether two boxes come nearer than `room` in both directions."""
    return all(a[i] < b[i + 2] + room - 1e-9 and b[i] < a[i + 2] + room - 1e-9 for i in (0, 1))


def _num(v: float) -> str:
    return f"{v:.12g}"


def _show(*terms) -> str:
    return "(" + ", ".join(map(_num, terms)) + ")"


def words(label, font_size: float, font=None, **style) -> Mobject:
    """A label the author gave, for an axis whose numbers have `font_size`: an object as it
    is, words as `Text` in `font`, and a string with a `$` or a backslash as `Tex`, both in `style`."""
    if isinstance(label, Mobject):
        return label
    if not isinstance(label, str):
        raise TypeError(f"an axis's name or label is a string or an object such as P.MathTex(\"x\"), not {label!r}")
    if "$" in label or "\\" in label:
        from palladion.tex import Tex

        return Tex(label, font_size=font_size, **style)
    from palladion.text import Text

    return Text(label, font_size=WORDS * font_size, font="" if font is None else font, **style)


def of_axes(says: str, ranges, lengths, configs, excluded, area, names, numbers, units=("", ""),
            equal: bool = False, views=(None, None), cross=(None, None), share=(None, None),
            least: float = LEAST) -> AxesFit:
    """The fit of `Axes(within=, names=, numbers=)`, each argument the x axis's and the y
    axis's. An axis's `include_numbers` and `numbers_to_include` ask for numbers as
    `numbers=` does, which is read first. `units` is written after each axis's numbers.
    `equal` draws one unit of x as long as one of y. `cross` is the value of each axis that the
    other crosses it at, and `share` the `Shared` place of each, from `aligned_axes`, which may also
    let a range be shorter than `LEAST`."""
    if equal and area is None:
        raise TypeError(f"{says}: equal_units= shares the room of an area between the axes: give within= too, or lengths "
                        "in the proportion of the ranges")
    if area is not None:
        check_area(area, says)
        if any(v is not None for v in lengths):
            raise TypeError(f"{says}: the area gives the axes their lengths, and x_length= or y_length= was given too: "
                            "leave out one or the other")
        for axis, config, turn in zip("xy", configs, (0.0, math.pi / 2)):
            if abs(config.get("rotation", 0.0) - turn) > 1e-9:
                raise ValueError(f"{says}: axes fitted to an area run across it and up it: leave out the rotation in "
                                 f"{axis}_axis_config, or give lengths and place the axes yourself")
    plans, numbers = [], _pair(numbers, "numbers", says)
    unsaid = [n is None and "include_numbers" not in c and c.get("numbers_to_include") is None
              for n, c in zip(numbers, configs)]
    for i, (terms, config, wanted) in enumerate(zip(ranges, configs, numbers)):
        if wanted is None:
            listed = config.get("numbers_to_include")
            wanted = bool(config.get("include_numbers")) if listed is None else list(listed)
        choose = chooses(terms) and (area is not None or wanted is not False or isinstance(terms, BarRange))
        step = [terms[0], terms[1], 1.0 if len(terms) == 2 else terms[2]]
        if isinstance(terms, BarRange):
            step = terms
            if terms.names is not None:  # a name for each bar, and no tick above it
                wanted = terms.names if wanted is True or unsaid[i] else wanted
                config.setdefault("include_ticks", False)
        length = None if area is not None else lengths[i] or (float(terms[1]) - float(terms[0])) * config.get("unit_size", 1)
        plan = Plan if views[i] is None else views[i]._plan
        plans.append(plan(says, f"{'xy'[i]}_range", i, step, config, wanted, exclude=excluded[i], choose=choose,
                          length=length, unit=units[i]))
    for p, at, place in zip(plans, cross, share):
        p.cross, p.shared, p.least = p.crossed(at), place, least
        while place is not None and p.step < place.step * (1 - 1e-9) and p.coarser():
            pass
    made = [None if n is None else words(n, config.get("font_size", 36), config.get("font"))
            for n, config in zip(_pair(names, "names", says), configs)]
    if equal:
        for p in plans:
            if type(p.scaling) is not LinearBase:
                raise ValueError(f"{says}: equal_units= compares lengths, and {p.name} is not a linear axis: leave it out")
    return AxesFit(says, plans, made, area, equal)


def _pair(given, what: str, says: str):
    """`names=` or `numbers=` as one for each axis; None where it says nothing."""
    if given is None:
        return None, None
    if what == "numbers" and isinstance(given, bool):
        return given, given
    if isinstance(given, (tuple, list)) and len(given) == 2:
        if what == "names" or all(isinstance(v, (bool, Mapping, tuple, list, range, np.ndarray)) or callable(v) for v in given):
            return tuple(given)
    form = ('names=("year", "grams")' if what == "names" else
            "numbers=True, or one for each axis: True, False, the values to number, labels by value, or how to write a "
            'value, as numbers=({1: "1 year", 2: "2 years"}, True) or numbers=(lambda v: f"{100 * v:g}%", True)')
    raise TypeError(f"{says}: {what}={given!r} is not {what} for the two axes: write {form}")


@dataclass
class Shared:
    """The place an axis has in common with those of other plots: where its range starts and
    ends in the scene, and the least step its ticks take (0: any)."""

    start: float
    end: float
    step: float = 0.0


def chooses(terms) -> bool:
    """Whether a range leaves its step to the axes: two numbers, or `data_range`'s."""
    return len(terms) == 2 or isinstance(terms, DataRange)


# -- one axis --------------------------------------------------------------------------------
class Plan:
    """One axis, `dim` 0 across or 1 up: what was asked for, and what is decided.

    `numbers` is False, True, the values to number, labels by value, or a function that writes
    the label of a value (`write`), which leaves the values to the axis. With `choose` the
    step is the plan's to choose. `config` is the number line's keywords. An axis that is
    not fitted has its `length`, and its tip covers the end of its range, as Manim's does."""

    def __init__(self, says: str, name: str, dim: int, terms, config: dict, numbers=False, *, exclude=(),
                 choose: bool = False, length: float | None = None, smaller: str = SMALLER, unit: str = ""):
        self.write, numbers = (numbers, True) if callable(numbers) else (None, numbers)
        self.says, self.name, self.dim, self.config, self.numbers = says, name, dim, config, numbers
        self.bars = terms if isinstance(terms, BarRange) else None
        self.cross: float | None = None  # the value the other axis crosses at; None: Manim's rule
        self.shared: Shared | None = None
        self.least = LEAST
        self.parts: list[_Part] = []  # what the last fit hung along it
        self.smaller = smaller  # the keyword that makes the labels smaller, for messages
        self.unit = unit
        self.scaling = config.get("scaling") or LinearBase()
        self.low, self.high = float(terms[0]), float(terms[1])
        if not (math.isfinite(self.low) and math.isfinite(self.high) and self.low < self.high):
            raise ValueError(f"{says}: {name}={_show(self.low, self.high)} is (low, high), with low below high")
        self.named = isinstance(numbers, Mapping)
        listed = None if isinstance(numbers, bool) else sorted({float(v) for v in numbers})
        for v in listed or ():
            if not -1e-9 <= self.fraction(v) <= 1 + 1e-9:
                raise ValueError(f"{says}: numbers= asks for {_num(v)}, outside {name}={_show(self.low, self.high)}: "
                                 "widen the range, or leave that number out")
        self.exclude = {float(v) for v in (() if exclude is None else exclude)}
        # The numbers asked for: None leaves them to the axis, an empty list asks for none.
        self.listed = listed if listed is None or self.named else [v for v in listed if v not in self.exclude]
        self.tip = config.get("tip_height", DEFAULT_ARROW_TIP_LENGTH) if config.get("include_tip") else 0.0
        self.over = self.tip + TIP_GAP if self.tip and length is None else 0.0
        self.start, self.length = 0.0, length or 0.0
        self._end = 1.0 if length is None else 1 - self.tip / length  # of what can be ticked
        self.labels: list[_Label] = []
        self.ticked: list[float] = []  # `ticks`, less those the fit leaves out
        self._probe = None
        self._steps = iter(())
        if not choose:
            self.step = float(terms[2])
            self.ticks = self._clear(self._stepped())
        elif listed:  # the listed values are the ticks
            self.ticks = [float(self.scaling.inverse_function(v)) for v in listed]
            self.step = min(np.diff(self.ticks).tolist(), default=self.high - self.low)
        else:
            self._steps = self._round_steps()
            if not self.coarser():
                raise ValueError(f"{says}: {name}={_show(self.low, self.high)} holds no two round values to tick: "
                                 "widen it, or give its step")
        self.chosen = choose and not listed

    def fraction(self, shown: float) -> float:
        """Where a number the axis shows stands in its range, 0 to 1."""
        return (float(self.scaling.inverse_function(shown)) - self.low) / (self.high - self.low)

    @property
    def terms(self) -> list[float]:
        return [self.low, self.high, self.step]

    @property
    def shown(self) -> tuple[float, float]:
        """The numbers at its two ends (a scaled axis's are not those of its range)."""
        return float(self.scaling.function(self.low)), float(self.scaling.function(self.high))

    def room(self, length: float) -> float:
        """What a range of `length` takes with all that hangs along it."""
        return _need(self.parts, length)

    @property
    def unit_length(self) -> float:
        """How long one is on it, of the numbers it shows."""
        low, high = self.shown
        return self.length / abs(high - low)

    def crossed(self, at) -> float | None:
        """The value of this axis that `cross_at=` names: a number, "low" or "high"."""
        if at is None:
            return None
        ends = {"low": self.low, "high": self.high}
        v = ends.get(at) if isinstance(at, str) else at
        if isinstance(v, (int, float, np.number)) and not isinstance(v, bool):
            if isinstance(at, str):
                return float(self.scaling.function(v))
            if -1e-9 <= self.fraction(v) <= 1 + 1e-9:
                return float(v)
            raise ValueError(f"{self.says}: cross_at= puts the other axis at {_num(v)}, outside "
                             f"{self.name}={_show(self.low, self.high)}: give a value in it, \"low\" or \"high\"")
        raise TypeError(f"{self.says}: cross_at= is, for x and for y, the value where the other axis crosses, \"low\" or "
                        f"\"high\" for an end of the range, or None: cross_at=(\"low\", 0), not {at!r}")

    # -- ticks ------------------------------------------------------------------------------
    def _round_steps(self) -> Iterator[tuple[float, list[float]]]:
        """Each round step and its ticks, finest first."""
        if self.bars is not None:
            yield from self.bars.steps()
            return
        size, last = self.high - self.low, None
        multiples = isinstance(self.write, multiples_of) and type(self.scaling) is LinearBase
        yield from self.write.steps(self.low, self.high) if multiples else ()
        for count in range(10, 0, -1) if not multiples else ():
            step = round_step(size / count)
            if step == last or type(self.scaling) is not LinearBase and step[1] < 0:
                continue  # (a logarithmic axis steps by whole powers)
            last, unit = step, multiple(1, step)
            first, end = math.ceil(self.low / unit - 1e-9), math.floor(self.high / unit + 1e-9)
            if end > first:
                yield unit, [multiple(i, step) for i in range(first, end + 1)]
        if self.least < LEAST:  # short, at the unit of longer plots: its two ends, then the one further from 0
            yield size, [self.low, self.high]
            yield size, [max(self.high, self.low, key=abs)]

    def _stepped(self) -> list[float]:
        """The ticks of the author's step, counted as Manim counts them: outward from zero
        where the range holds it, else from its low end."""
        if not self.step > 0 or (self.high - self.low) / self.step > 1000:
            raise ValueError(f"{self.says}: {self.name}={_show(*self.terms)} is (low, high, step), with a step above 0 "
                             f"and at most 1000 of them: {self.name}={_show(self.low, self.high)} lets the axis choose")
        base = 0.0 if self.low <= 0 <= self.high else self.low
        first, last = (math.ceil((self.low - base) / self.step - 1e-9),
                       math.floor((self.high - base) / self.step + 1e-9))
        return [base + i * self.step for i in range(first, last + 1)]

    def coarser(self) -> bool:
        """Takes the next round step, where the step is the plan's to choose and one is left."""
        got = next(self._steps, None)
        if got is not None:
            self.step, self.ticks = got[0], self._clear(got[1])
        return got is not None

    def _clear(self, ticks: list[float]) -> list[float]:
        """The ticks a tip does not cover."""
        return [v for v in ticks if (v - self.low) / (self.high - self.low) <= self._end + 1e-9]

    # -- labels -----------------------------------------------------------------------------
    def make_labels(self, covered) -> None:
        """Makes and measures the numbers of the present ticks, less those `covered(label)`
        says another axis would be drawn over."""
        self.labels = []
        if self.numbers is False:
            return
        shown = self.listed
        if shown is None:
            shown = [v for v in map(float, self.scaling.function(np.array(self.ticks, dtype=float)))
                     if v not in self.exclude and (v or not self.unit)]
        made = [self._label(v, how) for how in [self._written(shown)] for v in shown]
        if self.dim == 0:  # words beside each other stand on one line, with or without an ascender
            bases = [l.base for l in made if l.base is not None]
            for label in made:
                if label.base is not None:
                    d = (min if label.box[3] <= 0 else max)(bases) - label.base
                    label.box = _moved(label.box, 0.0, d)
                    label.mob.shift((0.0, d, 0.0))
        self.labels = [label for label in made if self.listed is not None or not covered(label)]

    def _label(self, v: float, how) -> _Label:
        """The number `v`, made as the axis's number line would, beside a line that is only
        measured on: it will stand the same way beside the finished one."""
        from .numbers import resize

        if self._probe is None:
            from .number_line import NumberLine

            config = {k: c for k, c in self.config.items() if k not in _BUILT}
            bare = SimpleNamespace(terms=[self.low, self.high, 1], length=10.0, over=0.0, ticked=[], numbers=False)
            self._probe = NumberLine(include_ticks=False, _plan=bare, **config)
        line, (digits, power), text = self._probe, how, _num(v) + self.unit
        point = line.number_to_point(v)
        if self.named or self.write is not None:
            given = self.write(v) if self.write is not None else next(m for k, m in self.numbers.items() if float(k) == v)
            color = (self.config.get("decimal_number_config") or {}).get("color")
            mob = line._dressed(words(given, line.font_size, line.font, **({} if color is None else {"color": color})))
            text = repr(given) if isinstance(given, str) else f"at {text}"
        elif self.scaling.custom_labels:
            at = float(self.scaling.inverse_function(v))
            mob, = line._scaled([v], unit_decimal_places=_places([at], 1.0))
            resize(mob, line.font_size)
            line._dressed(mob, True)
        elif power is not None:
            tex = "0" if v == 0 else rf"{Decimal(repr(v)).scaleb(-power):.{digits}f}\times 10^{{{power}}}{self.unit}"
            mob = line.label_constructor(tex, font_size=line.font_size)
        else:
            mob = None
        if mob is None:
            mob = line.get_number_mobject(v, **digits, **({"unit": self.unit} if self.unit else {}))
        else:
            mob.next_to(point, direction=line.label_direction, buff=line.line_to_number_buff)
        (l, b, _), (r, t, _) = (mob.get_corner(c) - point for c in (DL, UR))
        base = None
        if (self.named or self.write is not None) and isinstance(given, str):
            from palladion.text import Text

            base = float(b) - mob.ink_box()[1] if isinstance(mob, Text) else None
        return _Label(v, self.fraction(v), (float(l), float(b), float(r), float(t)), text, mob, point, base)

    def _written(self, shown: list[float]):
        """How the numbers are written: (keywords for Manim's formatter, None), or (decimals,
        the power of ten they share) for numbers too large or small to write out. What the
        author's `decimal_number_config` says stands."""
        from palladion.tex import MathTex

        given = self.config.get("decimal_number_config") or {}
        near = min(np.diff(shown).tolist(), default=abs(shown[0]) if shown else 1.0)
        top, places = max(map(abs, shown), default=0.0), _places(shown, near)
        if not given and (places > 5 or top >= 1e7) and self.config.get("label_constructor") in (None, MathTex):
            power = math.floor(math.log10(top) + 1e-12)
            return _places([float(Decimal(repr(v)).scaleb(-power)) for v in shown], near / 10.0**power), power
        # Thousands are grouped from ten thousand up: a year is not 2,010.
        return {"num_decimal_places": places, "group_with_commas": top >= 10000, **given}, None

    # -- room -------------------------------------------------------------------------------
    @property
    def ends(self):
        """Labels which can stand at the upper end (where the name stands)."""
        return [l for l in self.labels if l.at > .97]

    def along(self) -> list[_Part]:
        """What the axis needs along itself."""
        half, d = float(self.config.get("stroke_width", 2.0)) / 200, self.dim
        return [_Part(0.0, half, half), _Part(1.0, half, max(self.over, half)),
                *(_Part(l.at, -l.box[d], l.box[d + 2]) for l in self.labels)]

    def aside(self, at: float) -> _Part:
        """What it needs to each side, standing at `at` of the other direction's range."""
        c, d = self.config, 1 - self.dim
        reach = float(c.get("stroke_width", 2.0)) / 200
        if c.get("include_ticks", True):
            long = c.get("numbers_with_elongated_ticks")
            reach = max(reach, c.get("tick_size", 0.1)
                        * (c.get("longer_tick_multiple", 2) if long is not None and len(long) else 1))
        if self.tip:
            reach = max(reach, c.get("tip_width", DEFAULT_ARROW_TIP_LENGTH) / 2)
        return _Part(at, max([reach, *(-l.box[d] for l in self.labels)]), max([reach, *(l.box[d + 2] for l in self.labels)]))

    # -- what is wrong ----------------------------------------------------------------------
    def crowding(self) -> Iterator[tuple[list[Plan], str | None]]:
        """Its ticks or numbers too near each other (`Fit._settle`)."""
        if self.chosen and self.step / (self.high - self.low) * self.length < SPACING[self.dim]:
            yield [self], None
        d = self.dim
        gaps = [((b.at - a.at) * self.length + b.box[d] - a.box[d + 2], a, b) for a, b in zip(self.labels, self.labels[1:])]
        if not gaps:
            return
        gap, a, b = min(gaps, key=lambda g: g[0])
        if gap < TOUCH:
            yield [self], self._touching(a, b)
        elif gap < ROOM[d]:
            yield [self], None

    def _touching(self, a: _Label, b: _Label) -> str:
        what = f"the numbers {a.text} and {b.text} touch on an axis {self.length:.2f} long"
        if self.listed is not None:
            return f"{what}: list fewer, make them smaller ({self.smaller}) or give the axis more room"
        if self.chosen:
            return f"{what}, at the largest round step: make them smaller ({self.smaller}) or give the axis more room"
        d = self.dim
        need = max(p.box[d + 2] - q.box[d] for p, q in zip(self.labels, self.labels[1:])) + ROOM[d]
        step = multiple(1, round_step(need / self.length * (self.high - self.low)))
        larger = f"give a step of {_num(step)} or more, or leave the step out" if step < self.high - self.low else \
            f"make them smaller ({self.smaller}) or give the axis more room; or leave the step out"
        return (f"{what} at the step {_num(self.step)} of {self.name}: {larger} "
                f"({self.name}={_show(self.low, self.high)}) and the axis chooses one that fits")


_BUILT = ("length", "include_ticks", "include_tip", "include_numbers", "numbers_to_include",
          "numbers_with_elongated_ticks", "exclude_origin_tick", "key", "_plan")


def _places(shown, near: float) -> int:
    """The decimals that write each number to a thousandth of the distance `near`."""
    return next((d for d in range(18) if all(abs(round(v, d) - v) <= 1e-3 * abs(near) for v in shown)), 18)


# -- the fits --------------------------------------------------------------------------------
def check_area(area, says: str) -> None:
    if not all(hasattr(area, k) for k in ("x0", "y0", "x1", "y1", "name")):
        raise TypeError(f'{says}: within= takes an area of the frame, such as page.area("plot") of a P.Grid, '
                        f"not {area!r}")


class _Fit:
    """What the fit of a line and of two axes share: settling the steps, and saying what
    cannot be settled."""

    def __init__(self, says: str, plans: list[Plan], area):
        self.says, self.plans, self.area = says, plans, area
        self.room = None if area is None else (area.x1 - area.x0, area.y1 - area.y0)
        for p in plans:
            self._label(p)
        self._settle()
        for p in plans:
            p.ticked = self.ticks(p)

    def ticks(self, p: Plan) -> list[float]:
        """The values an axis ticks."""
        return p.ticks

    def _label(self, p: Plan) -> None:
        p.make_labels(lambda label: False)

    def _settle(self) -> None:
        """Takes coarser steps until nothing is wrong. A fault names the axes to try one on,
        in order, and what to say when none has one left (None: it is lived with)."""
        while True:
            for axes, text in self._faults():
                p = next((p for p in axes if p.coarser()), None)
                if p is not None:
                    self._label(p)
                    break
                if text is not None:
                    raise ValueError(f"{self.says}: {text}")
            else:
                return

    def _place(self, p: Plan, parts: list[_Part]) -> str | None:
        """Gives `p` the longest range its area holds; what to say where none fits."""
        d, area = p.dim, self.area
        p.parts = parts
        if p.shared is not None:
            p.start, p.length = p.shared.start - (area.x0, area.y0)[d], p.shared.end - p.shared.start
            over = max(max(q.before - q.at * p.length - p.start, p.start + q.at * p.length + q.after - self.room[d])
                       for q in parts)
            return None if over < 1e-6 else (
                f"with the edges the plots share, what is drawn on {p.name} runs {over:.2f} out of the area"
                f"{f' {area.name!r}' if area.name else ''}: make the labels smaller ({p.smaller})")
        need = _need(parts, p.least)
        if need <= self.room[d] + 1e-9:
            p.start, p.length = _span(self.room[d], parts)
            return None
        name = f"the area {area.name!r}" if area.name else "the area"
        return (f"{name} is {self.room[d]:.2f} {('wide', 'high')[d]}, and what is drawn there needs {need:.2f} with "
                f"even the shortest axis: give it more room, or make the labels smaller ({p.smaller})")


class LineFit(_Fit):
    """One number line in an area: along its middle, as long as its labels let it be."""

    def _faults(self):
        p, = self.plans
        wrong = self._place(p, p.along())
        if wrong:
            yield [p], wrong
        side = p.aside(0.0)
        d = 1 - p.dim
        if side.before + side.after > self.room[d] + 1e-9:
            yield [], (f"the line with its numbers is {side.before + side.after:.2f} {('wide', 'high')[d]}, and its area "
                       f"{self.room[d]:.2f}: give it more room, or make the numbers smaller ({p.smaller})")
        yield from p.crowding()

    def ticks(self, p: Plan) -> list[float]:
        return [v for v in p.ticks if v or not p.config.get("exclude_origin_tick")]

    def start(self) -> np.ndarray:
        """Where its range starts, in the scene."""
        p, = self.plans
        side = p.aside(0.0)
        at = [0.0, 0.0, 0.0]
        at[p.dim] = p.start
        at[1 - p.dim] = (self.room[1 - p.dim] + side.before - side.after) / 2
        return np.array(at) + (self.area.x0, self.area.y0, 0.0)


class AxesFit(_Fit):
    """Two axes, their numbers and their names, in an area or at the lengths they have.

    The x name stands at the right end: under the numbers where the axis runs along the
    bottom of the plot, else past the tip, clear of what is plotted. The y name stands over
    the top of its axis, and slides sideways to stay in the area.

    With `equal`, the axis with room to spare is drawn shorter, so that a unit is as long on
    both, and the axes stand in the middle of what that leaves."""

    def __init__(self, says: str, plans: list[Plan], names, area, equal: bool = False):
        self.names = names  # an object or None for each axis
        self.equal = equal
        self.sizes = [None if n is None else (float(n.width), float(n.length_over_dim(1))) for n in names]
        self.crossing = [p.fraction(_crossing(p)) for p in plans]
        super().__init__(says, plans, area)

    def _label(self, p: Plan) -> None:
        d, here, other = 1 - p.dim, self.crossing[p.dim], self.crossing[1 - p.dim]

        def covered(label: _Label) -> bool:
            """Whether the other axis crosses here and runs on through the number, or has a
            number of its own there."""
            box = label.box
            if abs(label.at - here) > 1e-9:
                return False
            return (box[p.dim] < 0 < box[p.dim + 2]
                    and (box[d] < 0 and other > 1e-9 or box[d + 2] > 0 and (other < 1 - 1e-9 or self.plans[d].over))
                    or any(abs(l.at - other) < 1e-9 and _near(l.box, box, TOUCH) for l in self.plans[d].labels))

        p.make_labels(covered)
        for label in [l for l in p.labels if p.listed is not None and covered(l)]:
            self._stand_beside(p, label)

    def _stand_beside(self, p: Plan, label: _Label) -> None:
        """Puts a number asked for where the other axis crosses beside that axis's line: left of the y axis,
        under the x axis. Where both axes ask for it they share one; two different ones stand under and over
        the x axis's line."""
        reach = float(self.plans[1 - p.dim].config.get("stroke_width", 2.0)) / 200 + BESIDE
        by = [0.0, 0.0]
        by[p.dim] = -reach - label.box[p.dim + 2]
        box = _moved(label.box, *by)
        there = [l for l in self.plans[1 - p.dim].labels if abs(l.at - self.crossing[1 - p.dim]) < 1e-9
                 and _near(l.box, box, TOUCH)]
        if any(l.text == label.text for l in there):
            p.labels.remove(label)
            return
        if there and p.dim == 1:
            by[1] = reach - label.box[1]
        label.box = _moved(label.box, *by)
        label.mob.shift((*by, 0.0))

    # -- where things stand, from the corner of the area --------------------------------------
    def _name(self, i: int):
        """The box of a name about the end of its axis's range."""
        (w, h), p = self.sizes[i], self.plans[i]
        if i == 1:
            beside = self.sizes[0][1] / 2 if self.sizes[0] and self.crossing[1] > .97 else 0.0  # the x name
            up = max([p.over, beside, *(l.box[3] for l in p.ends)]) + NAME_GAP
            return -w / 2, up, w / 2, up + h
        if self.crossing[1] < 1e-9:
            down = p.aside(0.0).before + NAME_GAP
            return p.over - w, -down - h, p.over, -down
        # (a number at the end can stand beside the line, as a plane's do)
        right = max([p.over, *(l.box[2] for l in p.ends if l.box[3] > -h / 2 - TOUCH)]) + NAME_GAP
        return right, -h / 2, right + w, h / 2

    def _at(self, i: int, fraction: float) -> tuple[float, float]:
        """The point at a fraction of axis `i`'s range."""
        fractions = [fraction, self.crossing[1]] if i == 0 else [self.crossing[0], fraction]
        return tuple(p.start + f * p.length for p, f in zip(self.plans, fractions))

    def _named(self, i: int):
        box = _moved(self._name(i), *self._at(i, 1.0))
        if i == 1 and self.area is not None:
            left = max(min(box[0], self.room[0] - self.sizes[1][0]), 0.0)
            box = _moved(box, left - box[0], 0.0)
        return box

    def _faults(self):
        x, y = self.plans
        if self.area is not None:
            hung = []
            for p in self.plans:
                i, parts = p.dim, p.along()
                parts.append(self.plans[1 - i].aside(self.crossing[i]))
                for n, size in enumerate(self.sizes):
                    if size is None:
                        continue
                    if n == 1 and i == 0:
                        if size[0] > self.room[0]:
                            yield [], (f"the name of the y axis is {size[0]:.2f} wide and its area {self.room[0]:.2f}: "
                                       "give a shorter name, or P.Text of it at a smaller font_size")
                        continue
                    box = self._name(n)
                    parts.append(_Part(1.0 if n == i else self.crossing[i], -box[i], box[i + 2]))
                wrong = self._place(p, parts)
                if wrong:
                    yield [y, x], wrong
                hung.append(parts)
            if self.equal:
                wrong = self._even_out(hung)
                if wrong:
                    yield [], wrong
        for p in self.plans:
            yield from p.crowding()
        boxes = self._boxes()
        many = sorted(self.plans, key=lambda p: -len(p.labels))
        chosen = x.chosen or y.chosen
        for i, (p, l, box) in enumerate(boxes):
            if self._under_line(p, box):
                yield [p], None if p.chosen else (
                    f"the number {l.text} on {'xy'[p.dim]} runs into the {'yx'[p.dim]} axis: "
                    + ("leave it out, or make the numbers smaller " + f"({SMALLER})" if p.listed is not None else
                       f"give {p.name} a larger step, or list the numbers to show, numbers=([...], True)"))
            for q, m, other in boxes[i + 1:]:
                if q is not p and _near(box, other, TOUCH):
                    yield many, None if chosen else (
                        f"the numbers {l.text} on x and {m.text} on y touch: give larger steps, or make them smaller "
                        f"({SMALLER})")
        names = [(i, self._named(i)) for i in (0, 1) if self.sizes[i] is not None]
        for i, name in names:
            for p, l, box in boxes:
                if _near(name, box, TOUCH):
                    yield [p], (f"the name of the {'xy'[i]} axis touches the number {l.text} on {'xy'[p.dim]}: give a "
                                "shorter name, or the axes more room")
        if len(names) == 2 and _near(names[0][1], names[1][1], TOUCH):
            yield [], "the names of the two axes touch: give shorter names, or the axes more room"

    def _even_out(self, hung: list[list[_Part]]) -> str | None:
        """Shortens the axis whose unit is the longer; what to say where nothing is left of it."""
        units = [(p.unit_length, p.dim) for p in self.plans]
        held = [u for u, p in zip(units, self.plans) if p.shared is not None]  # these stay where they are
        unit, scarce = min(held or units)
        if unit > min(units)[0] * (1 + 1e-6) or len(held) == 2 and max(held)[0] > unit * (1 + 1e-6):
            return ("equal_units= cannot hold with the edges this plot shares: leave it out, or align plots in one "
                    "direction only")
        if len(held) == 2:
            return None  # both stand where they are shared, at one unit
        p, parts = self.plans[1 - scarce], hung[1 - scarce]
        length = unit * abs(p.shown[1] - p.shown[0])
        if length < LEAST:
            q = self.plans[scarce]
            return (f"with equal units {p.name}={_show(p.low, p.high)} is only {length:.2f} long beside "
                    f"{q.name}={_show(q.low, q.high)}: leave out equal_units=, or bring the two ranges closer")
        p.length = length
        p.start = max(a.before - a.at * length for a in parts) + (self.room[p.dim] - _need(parts, length)) / 2
        return None

    def _boxes(self):
        return [(p, l, _moved(l.box, *self._at(p.dim, l.at))) for p in self.plans for l in p.labels]

    def _under_line(self, p: Plan, box) -> bool:
        """Whether the other axis's line runs through a number of `p`'s."""
        return _near(box, (*self._at(1 - p.dim, 0.0), *self._at(1 - p.dim, 1.0)), 0.0)

    def _settle(self) -> None:
        """Then leaves out what no round step cleared: a number beside the crossing that the
        other axis, or one of its numbers, is in the way of."""
        super()._settle()
        kept = []
        for p, l, box in sorted(self._boxes(), key=lambda b: b[0].chosen):
            if not p.chosen or not self._under_line(p, box) and not any(
                    q is not p and _near(box, other, TOUCH) for q, _, other in kept):
                kept.append((p, l, box))
        for p in self.plans:
            p.labels = [l for q, l, _ in kept if q is p]

    # -- for the builder ------------------------------------------------------------------------
    def ticks(self, p: Plan) -> list[float]:
        """The values an axis ticks: not where the other axis crosses."""
        return [v for v in p.ticks if abs((v - p.low) / (p.high - p.low) - self.crossing[p.dim]) > 1e-9]

    def corner(self) -> np.ndarray:
        """Where the axes cross, in the scene."""
        return np.array([*self._at(0, self.crossing[0]), 0.0]) + (self.area.x0, self.area.y0, 0.0)

    def name_center(self, i: int) -> np.ndarray:
        """The middle of a name, from where the axes cross."""
        box, (x, y) = self._named(i), self._at(0, self.crossing[0])
        return np.array([(box[0] + box[2]) / 2 - x, (box[1] + box[3]) / 2 - y, 0.0])


def _crossing(p: Plan) -> float:
    """The number the other axis crosses at: the one asked for, else by Manim's rule zero, or
    the end of a range without it."""
    if p.cross is not None:
        return p.cross
    low, high = (float(p.scaling.function(v)) for v in (p.low, p.high))
    return low if low > 0 else high if high < 0 else 0.0

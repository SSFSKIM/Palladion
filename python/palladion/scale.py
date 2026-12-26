"""One scale from value to colour, that everything in a scene can share (package.fbs ColorScale): a colour that means a number
means the same number on the ground, on the dot that crosses it, on ten thousand birds and on the bar beside them."""

from __future__ import annotations

import math
import weakref
from collections.abc import Mapping, Sequence

import numpy as np

from palladion.core.scales import MOST as _MOST
from palladion.core.scales import ColorScale as Node
from palladion.expr import Expr, Op, call_site
from palladion.mobject import stepping
from palladion.mobject.handle import Mobject, is_taken, is_view
from palladion.mobject.stepping import CALL
from palladion.mobject.tracker import ValueTracker
from palladion.mobject.values import fold
from palladion.theme.colors import Color, LiveColor, ManimColor, _computed, color
from palladion.theme.palettes import DEFAULT_PALETTE, palette_stops

_IN_CALL = False  # this module's hint that a stepped bake's call is active (`stepping.register`)
stepping.register(globals())



def _refuse(message: str, fix: str | None = None):
    from palladion.ir.diagnostics import DiagnosticError

    raise DiagnosticError("SCALE_INVALID", message, *call_site(), fix=fix)


def _still(c, what: str) -> tuple:
    """A colour of a scale: opaque, and one all through."""
    try:
        c = color(c)
    except (TypeError, ValueError) as e:
        _refuse(f"{what}: {e}")
    if isinstance(c, LiveColor):
        _refuse(f"{what} follows a value, and the colours of a ColorScale stand still; its range can be animated: "
                "`scale.animate.set(range=(0, 60))`")
    if getattr(c, "_alpha", 1.0) != 1.0:
        _refuse(f"{what} lets light through, and a colour of a scale says a value and no opacity: give the opacity to what "
                "wears it, `P.Dot(color=heat(v), opacity=.5)`")
    return tuple(c)


def _is_number(v) -> bool:
    return isinstance(v, (int, float, np.integer, np.floating)) and not isinstance(v, (bool, np.bool_))


def _ends(given, ratio: bool) -> tuple:
    """The two ends of a range, each a number or an expression."""
    said = f"range={given!r}"
    if isinstance(given, (str, Expr)) or not isinstance(given, (Sequence, np.ndarray)) or len(given) != 2:
        _refuse(f"{said}: the values of the first and of the last colour, as two numbers: `range=(0, 40)`")
    ends = tuple(fold(v) if isinstance(v, Expr) else v for v in given)
    for v in ends:
        if isinstance(v, Expr):
            continue
        if not _is_number(v):
            _refuse(f"{said}: an end of a range is a number or a value that changes (`x.value`), not {v!r}")
        if not abs(v) <= _MOST:  # nor one that is none
            _refuse(f"{said}: the ends of a range are finite numbers")
        if ratio and v == 0:
            _refuse(f"{said}: with log=True a range has no 0 in it, which no ratio reaches: begin at the smallest value that "
                    "counts, `range=(1, 1000)`, or leave log= out")
    low, high = ends = tuple(v if isinstance(v, Expr) else float(v) for v in ends)
    if isinstance(low, float) and isinstance(high, float):
        if low == high:
            _refuse(f"{said}: two values that differ")
        if ratio and low * high < 0:
            _refuse(f"{said}: with log=True both ends are above 0, or both below")
    return ends


def _known(ends) -> tuple | None:
    return None if any(isinstance(v, Expr) for v in ends) else tuple(map(float, ends))


def _has_holes(value) -> bool:
    """Whether it is a column of rows some of which have no value there (`Rows`)."""
    if not isinstance(value, Expr) or value.op is not Op.Column or value.owner.component >= 4:  # beyond them, the row itself
        return False
    return value.owner.table.columns[value.owner.column].name in getattr(value.owner.table, "holes", ())


class ColorScale(ValueTracker):
    """One scale from value to colour, which everything in a scene can share::

        heat = P.ColorScale("inferno", (0, 40))                      # 0 is the first colour, 40 the last
        ground = P.ParametricSurface(f, color_by="height", palette=heat)
        dot = P.Dot(color=heat(probe.value))
        birds = P.Copies(lambda r: P.Sphere(color=heat(r.heat)), rows)
        key = P.ColorBar(heat, unit="°C")
        self.play(heat.animate.set(range=(0, 60)))                   # all of them go along

    Called with a value it gives that value's colour, wherever a colour goes: of a number, of a value of the scene
    (`x.value`, a formula) or of a row's column. A surface that is coloured by value takes it as `palette=`.

    `colors`: the name of a palette (`P.PALETTES`: "viridis", "inferno", "coolwarm", ...), colours spread evenly over the
    range, or colours with their values: `{0: P.BLUE, 15: P.WHITE, 40: P.RED}`. `range`: the values of the first and the last
    colour, two numbers or values that change; past them the end colours hold. It is the scale's one quantity that moves:
    `scale.range`, `scale.set(range=...)`, `scale.animate.set(range=...)`; colours with their values keep their places
    between the ends.

    `held=True`: each colour holds up to the next one's value, with an edge there and no way between them; with a palette's name
    `held=8` is how many such steps. `log=True`: spaced by ratio, so 1, 10 and 100 lie equally far apart. `missing`: the colour
    of what has no value (a hole in the data, a formula that gives no number); without it such a thing isn't drawn, and a
    surface shows a plain grey there. `mix`: the space in which colours mix, "oklab", "srgb" or "linear".

    Names in place of numbers: `kind = P.ColorScale({"ill": P.RED, "well": P.BLUE})`, then `kind("ill")`. A column of names
    is told as numbers, `P.Rows(state=kind.number(states))`, and read by `kind(r.state)`."""

    def __init__(self, colors=DEFAULT_PALETTE, range=None, *, log: bool = False, missing=None, held: bool | int = False,
                 mix: str = "oklab", key: str | None = None):
        if mix not in ("oklab", "srgb", "linear"):
            _refuse(f'mix={mix!r}: colours mix in "oklab", "srgb" or "linear"')
        self._said = colors if isinstance(colors, str) else None
        self._names: tuple[str, ...] = ()
        self._log, self._held = bool(log), held is not False
        stops, ends = self._told(colors, range, held, mix)
        self._missing = None if missing is None else ManimColor(_still(missing, "missing="))
        node = Node(stops, mix=mix, ratio=self._log, missing=self._missing, key=key)
        Mobject.__init__(self, node)
        self._set_tracked(ends)
        self._given = (_known(ends),)

    def _told(self, colors, given, held, mix: str) -> tuple:
        """The stops of the scale, and the ends of its range."""
        what = "ColorScale(...)"
        if isinstance(colors, Mapping) and colors and all(isinstance(k, str) for k in colors):
            if given is not None or self._log or held is not False:
                _refuse(f"{what}: names have no range and no way between them: a scale of names takes its colours alone, "
                        '`P.ColorScale({"ill": P.RED, "well": P.BLUE})`')
            self._names, n = tuple(colors), len(colors)
            bands = [_still(c, f"the colour of {name!r}") for name, c in colors.items()]
            return self._bands(bands, [k / n for k in range(n + 1)]), (-0.5, n - 0.5)
        if isinstance(colors, Mapping):
            if not all(map(_is_number, colors)):
                _refuse(f"{what}: colours by their values are `{{0: P.BLUE, 40: P.RED}}`, all of them numbers, or all of them names")
            colors = [(c, v) for v, c in colors.items()]
        elif isinstance(colors, Color) or not isinstance(colors, (Sequence, np.ndarray)):
            _refuse(f"{what}: a scale is a palette's name, colours in a list, or colours with their values, not {colors!r}")
        try:
            stops, pairs = palette_stops(colors)
        except (ValueError, TypeError) as e:
            _refuse(f"{what}: {e}")
        stops = [(_still(c, "a colour of the scale"), v) for c, v in stops]
        if not isinstance(held, (bool, int, np.integer)) or held is not False and held < 1 or isinstance(colors, str) and held is True:
            _refuse(f'{what}: how many steps has it: `P.ColorScale("viridis", (0, 40), held=8)`' if held is True else
                    f"held={held!r}: True, each colour holds up to the next one, or how many such steps a palette has, 1 or more")
        if not pairs:
            if isinstance(held, bool):
                bands = [c for c, _ in stops]
            else:  # so many colours of it, the ends among them
                of, n = Node(stops, mix=mix), int(held)
                bands = [tuple(of.at(k / max(n - 1, 1), 0.0, 1.0)[:3]) for k in range(n)]
            ends = _ends((0.0, 1.0) if given is None else given, self._log)
            return (self._bands(bands, [k / len(bands) for k in range(len(bands) + 1)]) if held is not False else stops), ends
        if not isinstance(held, bool):
            _refuse(f"held={held}: colours with their values are as many steps as they are: held=True")
        values = [v for _, v in stops]
        if given is None:  # the last step is as wide as the one before it
            wide = len(values) > 1 and (values[-1] / values[-2] if self._log and values[-2] else values[-1] - values[-2])
            given = (values[0], (values[-1] * wide if self._log else values[-1] + wide) if held else values[-1])
            if given[0] == given[1]:
                _refuse(f"{what}: one colour with its value has no range: say it, `range=(0, 40)`")
        low, high = ends = _ends(given, self._log)
        if isinstance(low, Expr) or isinstance(high, Expr):
            _refuse(f"{what}: colours with their values are laid between two numbers: give range= as numbers, and animate or "
                    "`.set(range=...)` it afterwards; or give the colours without values, which lie evenly in a range that follows values")
        down = low > high
        if min(values) < min(low, high) or max(values) > max(low, high):
            _refuse(f"{what}: its colours lie from {values[0]:g} to {values[-1]:g}, beyond range=({low:g}, {high:g}): widen the "
                    "range, or leave it out")
        if self._log and min(values) * max(values) <= 0:
            _refuse(f"{what}: with log=True the values of its colours are above 0, all of them")
        places = [(math.log(v / low) / math.log(high / low) if self._log else (v - low) / (high - low)) for v in values]
        if down:
            stops, places = stops[::-1], places[::-1]
        places = [min(max(p, 0.0), 1.0) for p in places]
        colors = [c for c, _ in stops]
        if not held:
            return list(zip(colors, places)), ends
        if down:  # what holds up to the next value lies above its own
            return self._bands(colors, [0.0, *places[:-1], 1.0]), ends
        return self._bands(colors, [*places, 1.0]), ends

    @staticmethod
    def _bands(colors, edges) -> list:
        """Stops that hold each colour from its edge to the next."""
        return [(c, p) for c, a, b in zip(colors, edges[:-1], edges[1:], strict=True) for p in (a, b)]

    # -- a value's colour ------------------------------------------------------------------------------------------------------
    def __call__(self, value):
        """The colour of `value`: a number, a value of the scene, a row's column, or a name of the scale."""
        if self._names and isinstance(value, str):
            value = self.number(value)
        if isinstance(value, Expr):
            value = fold(value)
            if self._missing is None and _has_holes(value):
                _refuse(f"{self!r} is asked for the colours of {value.owner!r}, some of whose rows have no value (nan), and has none for "
                        "that: say it, `missing=P.GRAY`, or leave those rows out")
        elif value is None or _is_number(value):
            value = float("nan") if value is None else float(value)
            if not abs(value) <= _MOST:
                if self._missing is None:
                    _refuse(f"{self!r} is asked for the colour of {value:g}, which is no value, and has none for that: say it, "
                            "`missing=P.GRAY`, or leave such a thing out")
                return self._missing
        else:
            _refuse(f"{self!r} gives the colour of one value: a number, a value of the scene (`x.value`) or a row's column, not of "
                    f"{value!r}. " + ("Of a tracker that is its `.value`" if isinstance(value, ValueTracker) else
                                      f"It has the names {', '.join(map(repr, self._names))}" if isinstance(value, str) and self._names else
                                      "For several values ask one after another, `[scale(v) for v in values]`"))
        ends = self._get_tracked()
        if not any(isinstance(v, Expr) for v in (value, *ends)):  # in a baked call
            return _computed(self.node.at(value, *ends)[:3])
        return LiveColor(self.node.color(value, *ends))

    def number(self, name):
        """The whole number that a name of the scale stands for; of a list of names, an array with one for each, which a
        column of `P.Rows` takes."""
        if not self._names:
            _refuse(f"{self!r} has values and no names: it is asked by the value, `scale(20)`")
        at = {n: k for k, n in enumerate(self._names)}
        many = not isinstance(name, str)
        names = list(name) if many else [name]
        if lost := [n for n in names if n not in at]:
            _refuse(f"{self!r} has no {lost[0]!r}: it has {', '.join(map(repr, self._names))}")
        return np.array([at[n] for n in names]) if many else at[name]

    @property
    def names(self) -> tuple[str, ...]:
        """The names of a scale that has names in place of numbers, in order."""
        return self._names

    # -- its range -------------------------------------------------------------------------------------------------------------
    @staticmethod
    def _components(value) -> tuple:
        return tuple(value)

    def _of(self, components: tuple):
        return components

    @property
    def range(self) -> tuple:
        """The values of its first and its last colour, as they are at each moment; `scale.base` has the numbers it starts
        with."""
        return self._get_tracked()

    @range.setter
    def range(self, value) -> None:
        if self._names:
            _refuse(f"{self!r} has names in place of numbers, and no range to change")
        ends = _ends(value, self._log)
        self._set_tracked(ends)
        self._tell(ends)

    # Every range it is given, in order, a pair of numbers each, or None for one that follows a value. The numbers of a bar
    # (`plot.color_bar`) are typeset as the script runs, for all of these: the bars there are hear of a range as it is given,
    # and one that is made later reads them here.
    _given: tuple = ()
    _bars = ()

    def _shown_by(self, bar) -> None:
        self._bars = (*(r for r in self._bars if r() is not None), weakref.ref(bar))

    def _tell(self, ends) -> None:
        real = self._real if is_view(self) else self
        known = None if _IN_CALL and CALL.get() is not None else _known(ends)  # what a frame's function gives differs by the frame
        fresh = real is self and not is_taken(self)  # in place of the one it had, which no play has seen
        if fresh or real._given[-1] != known:
            real._given = (known,) if fresh else (*real._given, known)
        for bar in real.__dict__.get("_bars", ()):
            if (bar := bar()) is not None:
                bar._comes_to(known, fresh)

    def _copied(self) -> None:
        super()._copied()
        self.__dict__.pop("_bars", None)

    def get_value(self):
        return self.range

    def set_value(self, value):
        self.range = value
        return self

    def _apply(self, op, other):
        _refuse(f"{self!r} has a range of two values: set it, `scale.set(range=(0, 60))`, or animate it, "
                "`scale.animate.set(range=(0, 60))`")

    def increment_value(self, d_value):
        self._apply(None, d_value)

    # -- what stands still ----------------------------------------------------------------------------------------------------
    @property
    def log(self) -> bool:
        """Whether it is spaced by ratio."""
        return self._log

    @property
    def missing(self):
        """The colour of what has no value, or None."""
        return self._missing

    @property
    def held(self) -> bool:
        """Whether each colour holds up to the next."""
        return self._held or bool(self._names)

    def _stands(self, name: str):
        _refuse(f"{name}= of {self!r} stands still, as its colours do; its range can be animated: `scale.animate.set(range=(0, 60))`. "
                "For other colours make another scale")

    def __setattr__(self, name: str, value) -> None:
        if name in ("log", "missing", "held", "names", "mix", "colors", "color", "fill_color", "stroke_color", "opacity"):
            self._stands(name)
        super().__setattr__(name, value)

    def __repr__(self) -> str:
        what = "{" + ", ".join(map(repr, self._names)) + "}" if self._names else repr(self._said) if self._said else "[...]"
        return f"ColorScale({what})"


__all__ = ["ColorScale"]

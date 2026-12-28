"""`Field`: numbers on a regular grid, still or over time, as an author gives them and reads them (C3; the format's page,
docs/doperpowers/specs/2026-12-24-sampled-field.md; the record, `core/fields.py`). The record's axes are x first and even: an
array in another order is turned here, and places that are not even are turned into their index in front of a read."""

from __future__ import annotations

import difflib
from fractions import Fraction
from itertools import permutations

import numpy as np

from palladion import claims
from palladion import expr as X
from palladion.core.fields import SLOPES, SUMS, Axis, FieldColumn, SampledField, wider
from palladion.core.timing import FLICKS_PER_SECOND
from palladion.expr import Expr, call_site, curves
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject import at_line, plain_reads
from palladion.mobject import stepping as _stepping
from palladion.mobject.handle import is_view
from palladion.mobject.samples import AlongSamples, number, short
from palladion.mobject.stepping import CALL, TRACING
from palladion.mobject.values import Vector, point
from palladion.plot.regions import at_base
from palladion.theme.colors import Color, LiveColor, ManimColor

_IN_CALL = False  # this module's hint that a stepped bake's call is active (`stepping.register`)
_stepping.register(globals())
_NAMES = "xyz"
_ONLY = "value"  # the column of a field that one array makes
_FLOW = "velocity"  # of samples: how fast what they show moves, the record's flow
_HOLES = ("Say in a second column where there is something: `ok = np.isfinite(values)`, then `P.Field(dict(values=np.where(ok, "
          "values, 0), there=ok.astype(float)), corners=True, ...)`. Between places `values` divided by `there` is the mean of those there are.")


class FieldWarning(UserWarning):
    """An array that seems to lie otherwise than its axes say, or to have too few moments for its velocity."""


def _refuse(message: str, fix: str):
    raise DiagnosticError("FIELD_INVALID", message, *call_site(), fix=fix)


def _warn(message: str) -> None:
    import warnings

    warnings.warn_explicit(FieldWarning(message), FieldWarning, *call_site())


def _by(shape) -> str:
    return " by ".join(map(str, shape))


def _and(names) -> str:
    *most, last = names
    return f"{', '.join(most)} and {last}" if most else str(last)


def _the(name: str) -> str:
    return "the array" if name == _ONLY else repr(name)


# -- what a script gives ------------------------------------------------------------------------

def _is_color(v) -> bool:
    return isinstance(v, (str, Color, ManimColor, LiveColor))


def _colors(name: str, given) -> np.ndarray | None:
    """An array of colours as their encoded red, green and blue, and the opacity where one lets light through; None of
    anything else."""
    shape, first = [], given
    while not _is_color(first) and (isinstance(first, (list, tuple)) or isinstance(first, np.ndarray) and first.ndim) and len(first):
        shape.append(len(first))
        first = first[0]
    if not shape or not _is_color(first):
        return None
    rows = [given]
    for n in shape:
        if any(_is_color(r) or not isinstance(r, (list, tuple, np.ndarray)) or len(r) != n for r in rows):
            _refuse(f"Field: {_the(name)} is lists of colours, and not every list has as many.", "Give a colour for each place.")
        rows = [c for r in rows for c in r]
    known: dict = {}
    try:
        rgba = np.array([known.get(c) or known.setdefault(c, tuple(ManimColor(c).to_rgba())) for c in rows])
    except TypeError as e:
        _refuse(f"Field: {_the(name)} holds colours and what is none: {e}.", "Give a fixed colour for each place.")
    return rgba[:, :4 if (rgba[:, 3] < 1).any() else 3].reshape(*shape, -1).astype(np.float32)


def _numbers(name: str, given) -> np.ndarray:
    hidden = np.ma.getmaskarray(given) if isinstance(given, np.ma.MaskedArray) else None
    try:
        a = np.asarray(given)
        a = a if a.dtype.kind in "biufc" else a.astype(float)
    except (TypeError, ValueError):
        _refuse(f"Field: {_the(name)} is an array of numbers or of colours, with one for each place of the grid; not "
                f"{type(given).__name__}{' of lists that differ in length' if isinstance(given, (list, tuple)) else ''}.",
                "Give `np.array(...)` of them, or a dict of arrays for several columns.")
    if a.dtype.kind == "c":
        _refuse(f"Field: {_the(name)} holds complex numbers.", "Give `values.real` and `values.imag` as two columns, "
                "`P.Field(dict(re=values.real, im=values.imag), ...)`.")
    lost = ~np.isfinite(a) if a.dtype.kind == "f" else np.zeros(a.shape, bool)
    lost = lost if hidden is None else lost | hidden
    if n := int(np.count_nonzero(lost)):
        at = [int(k) for k in np.unravel_index(int(np.argmax(lost)), a.shape)]
        _refuse(f"Field: {_the(name)}, {_by(a.shape)} numbers, has {n} {'value' if n == 1 else 'values'} that "
                f"{'is' if n == 1 else 'are'} {'masked or ' if hidden is not None else ''}not finite, the first at {at}.", _HOLES)
    return a


def _axis(name: str, given, count: int, again: bool, what: str) -> tuple[Axis, np.ndarray | None]:
    """The record's axis, and where the places are not even, those of its samples: under `again` the place too where the
    first comes round."""
    past = "repeat" if again else "edge"
    say = f"Give {name}=(first, last), the places of the first and the last sample, or a list with the place of each."
    try:
        a = np.asarray(given)
        eps = np.finfo(a.dtype).eps if a.dtype.kind == "f" else 0.0
        a = a.astype(float)
    except (TypeError, ValueError):
        a = np.zeros(())
    if a.ndim != 1:
        _refuse(f"Field({name}={short(given)}): the places along {name} are two numbers or one list.", say)
    if not len(a) or not np.isfinite(a).all():
        _refuse(f"Field({name}={short(given)}): the places along {name} are finite numbers.", say)
    if len(a) == 2 and (count != 2 or isinstance(given, (tuple, list))):
        if a[0] == a[1]:
            _refuse(f"Field({name}={short(given)}): its first and its last sample lie at two places.", say)
        if count == 1 and not again:
            _refuse(f"Field({name}={short(given)}): there is one sample along {name}, which lies at one place.", f"Give {name}=[{a[0]:g}].")
        return Axis(count, float(a[0]), float((a[1] - a[0]) / (count if again else count - 1)), past), None
    if len(a) != count and not (again and len(a) == count + 1):
        _refuse(f"Field({name}={short(given)}): {name} has {len(a)} places, and {what} {count} samples along it.",
                f"The axes are written in the order the array has them. {say}")
    if count == 1:
        return Axis(1, float(a[0]), float(a[1] - a[0]) if len(a) == 2 else 1.0, past), None
    steps = np.diff(a)
    turned = np.flatnonzero(steps * (np.sign(steps[0]) or 1) <= 0)
    if len(turned):
        _refuse(f"Field({name}={short(given)}): the places along {name} stand still or turn back after {a[turned[0]]:g}.",
                "Sort them, and the array with them: `i = np.argsort(places)`, `np.take(values, i, axis=...)`.")
    step = float((a[-1] - a[0]) / (len(a) - 1))
    if np.abs(a - (a[0] + step * np.arange(len(a)))).max() <= max(1e-6 * abs(step), 4 * eps * np.abs(a).max()):
        return Axis(count, float(a[0]), step, past), None
    if again and len(a) == count:
        _refuse(f"Field({name}={short(given)}, wrap={name!r}): its places are not even, so it is not known where {name} begins again.",
                f"Give one more place after the last sample's, where {name} begins again.")
    return Axis(count, 0.0, 1.0, past), a


def _said_axes(axes: dict) -> str:
    return f"{len(axes)} {'axis' if len(axes) == 1 else 'axes'}, {_and(axes)}"


def _shape_of(name: str, a: np.ndarray, axes: dict, moments: bool) -> tuple[int, ...]:
    """The shape of the grid by itself, moments first where there are any."""
    n = len(axes) + moments
    said = f"Field: {_the(name)} is {_by(a.shape) or 1} numbers"
    order = f"{'moments first, then ' if moments else ''}{_and(axes)}" if axes else ""
    if a.ndim not in (n, n + 1):
        _refuse(f"{said}, and its places have {_said_axes(axes)}{': ' + order if moments else ''}.",
                "Give an axis for each of the array's own, in the order the array has them, `y=(first, last), x=(first, last)`; after "
                "them it may have the numbers of a place, as a velocity has.")
    if a.ndim == n + 1 and not 1 <= a.shape[-1] <= 4:
        _refuse(f"{said}, and its places have {_said_axes(axes)}{': ' + order if moments else ''}: that leaves {a.shape[-1]} numbers a "
                "place, and there are at most 4.", "Give an axis for each of the array's own, in the order the array has them, or "
                "several columns, `P.Field(dict(a=values[..., :4], b=values[..., 4:]), ...)`.")
    if 0 in a.shape:
        _refuse(f"{said}: there is no sample.", "Give one number at least.")
    return a.shape[:n]


def _said_by_column(word: str, said, columns: dict, write: str) -> dict:
    """What `smooth=` or `corners=` says by column; nothing of one word for all."""
    several = isinstance(said, dict)
    if several and (odd := [n for n in said if n not in columns]):
        _refuse(f"Field({word}=...): {odd[0]!r} is none of its columns, {_and(columns)}." if list(columns) != [_ONLY] else
                f"Field({word}=...): one array is one column, and {odd[0]!r} names none.", f"Name one of several, `{word}={{\"use\": {write}}}`; "
                f"of one array it is `{word}={write}`.")
    if not all(isinstance(v, (bool, np.bool_)) for v in (said.values() if several else [said])):
        _refuse(f"Field({word}={short(said)}): {word} is True or False, or says so by column.", f"Write `{word}={write}`, or of one column of several "
                f"`{word}={{\"use\": {write}}}`.")
    return said if several else {}


def _between(smooth, corners, columns: dict, colors: set, flow: bool) -> dict[str, str]:
    """What each column is between two places, by the names of `expr.BETWEEN`: a curve; "straight", which `corners` says, and as
    colours are; or the nearest place's, which `smooth=False` says, and true and false where nothing is said. A velocity of which
    nothing is said is what the numbers are that it carries."""
    level, folds = _said_by_column("smooth", smooth, columns, "False"), _said_by_column("corners", corners, columns, "True")
    all_near, all_folded, out = not isinstance(smooth, dict) and not smooth, not isinstance(corners, dict) and bool(corners), {}
    for name, a in columns.items():
        carries = flow and name == _FLOW
        folded, near = folds.get(name, all_folded), not level.get(name, not all_near)
        if near and folded and (name in level) != (name in folds):  # what is said of one column by its name goes before what is said of all
            folded, near = name in folds, name in level
        if near and folded:
            _refuse(f"Field(corners=..., smooth=...): {_the(name)} is said to go straight from place to place, and to be the nearest place's.",
                    "Say one of the two: `corners=True` for numbers that are straight between their places, `smooth=False` for a class; of several "
                    "columns each by its name.")
        if near and name in colors:
            _refuse(f"Field(smooth=...): {_the(name)} holds colours, which are mixed between places.", "Give the class as a number, and take its colour where it is "
                    "read. Of several columns name the one that is a class, `smooth={\"use\": False}`.")
        if near and carries and name in level:
            _refuse(f"Field(smooth=...): {_FLOW!r} says how fast things move, and is mixed between places.", "Leave it out of `smooth`.")
        if not carries and (near or not folded and name not in level and a.dtype.kind == "b"):
            out[name] = "nearest"
        else:
            out[name] = "straight" if folded or name in colors else "curve"
    if flow and _FLOW not in folds and {how for n, how in out.items() if n != _FLOW and n not in colors} - {"nearest"} == {"straight"}:
        out[_FLOW] = "straight"
    return out


def _doubt(columns: dict, axes: dict, shape: tuple, wrap, moments: bool) -> None:
    """Warns where the array seems to lie otherwise than the axes say."""
    ends = {n: np.ptp(np.asarray(v, float)) for n, v in axes.items() if isinstance(v, (tuple, list)) and len(v) == 2}
    if len(ends) == len(axes) > 1 and min(shape) >= 8:
        def steps(counts):
            return np.array([ends[n] / (k - (n not in wrap)) for n, k in zip(axes, counts, strict=True)])

        own = steps(shape)
        other = next((s for p in permutations(shape) if np.ptp(s := steps(p)) < .01 * s.min()), None)
        if np.ptp(own) > .1 * own.min() and other is not None:
            _warn(f"Field: {_and(f'{n} has {k} samples from {axes[n][0]:g} to {axes[n][1]:g}' for n, k in zip(axes, shape, strict=True))}, "
                  f"steps of {_and(f'{s:.3g}' for s in own)}; with the axes in another order they would all be {other[0]:.3g}. The axes "
                  "are written in the order the array has them: `a[iy, ix]` is y=..., x=... and `a[ix, iy]` is x=..., y=....")
    for i, n in enumerate(axes):
        if n not in wrap or shape[i] < 4:
            continue
        for name, a in columns.items():
            first, second, before, last = (np.take(a, k, axis=i + moments).astype(float) for k in (0, 1, -2, -1))
            near = 1e-6 * np.ptp(first)
            if near > 0 and _near(first, last, near) and not _near(first, second, near) and not _near(second, before, near):
                _warn(f"Field(wrap={n!r}): of {_the(name)} the last sample along {n} is its first again. Under wrap the second number "
                      f"of {n}= is where {n} begins again, one step after the last sample: leave that sample out of the array.")
                return


def _doubt_flow(fps: Fraction, columns: dict, axes, cells: np.ndarray) -> None:
    """Warns where a moment is too long for the velocity: each place is carried in one straight line through it, so what lies a
    cell apart must not go much more than a cell apart on the way. `cells`: the size of one along x, y and z. Asked of some
    moments and places, where one of the columns that are carried is not at its background, the value that most places have."""
    v, *rest = (a if a.ndim > 1 + len(axes) else a[..., None] for a in (columns[_FLOW], *(columns[n] for n in columns if n != _FLOW)))
    some = max(1, int(np.ceil((np.prod(v.shape[1:-1]) / 2 ** 17) ** (1 / len(axes)))))
    apart = [np.zeros(0)]
    for k in np.unique(np.linspace(0, len(v) - 1, 8).astype(int)):
        here = [slice(None, None, some)] * len(axes)
        shown = []
        for a in rest:
            for x in np.moveaxis(a[(k, *here)], -1, 0):
                many, edges = np.histogram(x.astype(float), 64)
                shown.append((edges[many.argmax()], edges[many.argmax() + 1], .02 * (edges[-1] - edges[0])))
        for i in range(len(axes)):
            lo, hi = ((k, *here[:i], of, *here[i + 1:]) for of in (slice(0, -1, some), slice(1, None, some)))
            by, shows = (np.abs(v[hi].astype(float) - v[lo]) / cells).max(-1), False
            for at in (lo, hi):
                parts = (x for a in rest for x in np.moveaxis(a[at], -1, 0))
                for x, (low, high, more) in zip(parts, shown, strict=True):
                    shows = shows | (x < low - more) | (x > high + more)
            apart.append(by[np.broadcast_to(shows, by.shape)])
    apart = np.concatenate(apart)
    far = float(np.percentile(apart, 95) / fps) if len(apart) else 0.0
    if far > 1.2:
        _warn(f"Field.from_samples({float(fps):g}, ...): {float(fps):g} moments a second are few for this velocity. From one to the next "
              f"every place is carried in one straight line, and neighbours that show something go {far:.2g} cells apart on the way: "
              f"it smears where the flow turns. About {int(np.ceil(float(fps) * far - 1e-6))} moments a second would do.")


def _near(x, y, by: float) -> bool:
    return bool(np.abs(x - y).max() <= by)


# -- a read --------------------------------------------------------------------------------------

def _index(places: np.ndarray, p, again: bool):
    """The index of `p` among `places`, which rise or fall, straight from one to the next."""
    up = np.sign(places[1] - places[0])
    at, q = up * places, up * p
    if isinstance(p, Expr):
        low, q, table = _cell_of(at, q, again)
        a, b = X.sampled(table, low), X.sampled(table, low + 1)
        return low + (q - a) / (b - a)
    if again:
        q = at[0] + np.mod(q - at[0], at[-1] - at[0])
    return np.interp(q, at, np.arange(len(at)))


def _apart(places: np.ndarray, again: bool) -> np.ndarray:
    """How far each place lies from the one before, with the two steps that lead to the first and from the last: round again, or
    where the end is held to no place."""
    steps = np.diff(places)
    return np.r_[steps[-2:], steps, steps[:1]] if again else np.r_[[np.nan] * 2, steps, [np.nan] * 2]


def _cell(axis: Axis, places: np.ndarray | None, p) -> tuple:
    """The cell of an axis in which `p` lies: the index of the sample before it, how far through it `p` is, 0 to 1, and how long it
    is in the unit of the slopes there (`SampledField.slopes`)."""
    again = axis.past == "repeat"
    m = X if isinstance(p, Expr) else np
    if places is None:
        q = (p - axis.first) / axis.step
        q = q if again else m.minimum(m.maximum(q, 0.0), axis.count - 1.0)
        low = m.floor(q) if again else m.minimum(m.floor(q), axis.count - 2.0)
        return low, q - low, 1.0
    up = np.sign(places[1] - places[0])
    at, q = up * places, up * p
    if m is X:
        low, q, table = _cell_of(at, q, again)
        a, b = X.sampled(table, low), X.sampled(table, low + 1)
    else:
        q = at[0] + np.mod(q - at[0], at[-1] - at[0]) if again else np.clip(q, at[0], at[-1])
        k = np.clip(np.searchsorted(at, q, "right") - 1, 0, len(at) - 2)
        low, a, b = k.astype(float), at[k], at[k + 1]
    return low, (q - a) / (b - a), up * (b - a)


def _cell_of(places: np.ndarray, p: Expr, again: bool) -> tuple:
    """Of a value that changes: the index of the place below it among `places`, which rise, found by halves; the value itself held
    within them; and their table."""
    n, table = len(places) - 1, X.lookup(0, len(places) - 1, places)
    q = places[0] + X.mod(p - places[0], places[-1] - places[0]) if again else X.clip(p, places[0], places[-1])

    def half(_, low, high):
        middle = X.floor((low + high) / 2)
        below = X.sampled(table, middle) <= q
        return X.where(below, middle, low), X.where(below, high, middle)

    low, _ = X.loop(n.bit_length(), (0.0, float(n)), half)
    return low, q, table


# -- the author's own ---------------------------------------------------------------------------

def _number(v, what: str):
    return number(v, _refuse, what)


def _changes(v) -> bool:
    return isinstance(v, Expr) or isinstance(v, np.ndarray) and v.dtype.kind == "O"


class Column(FieldColumn):
    """One column of a field, `gas["heat"]`: read as `gas["heat"](x, y, z)`, or handed to a shader."""

    def __init__(self, of: Field, name: str):
        super().__init__(of.node, name)
        object.__setattr__(self, "of", of)

    def __repr__(self) -> str:
        return repr(self.of) if self.of.columns() == [_ONLY] else f"{self.of!r}[{self.name!r}]"

    def __call__(self, *place, at=None, width=None):
        """What it holds at a place: one number along each axis of the field, x first, in the axes' own units. Numbers give a
        number (a vector's column an array, a colours' a colour), arrays an array, and a value that changes a value. `width`: the
        mean over so much about the place, of a field of one axis (`mean`).

        Of samples it is the moment that the field's `time` is at on this line of the script; `at`: another one, in seconds
        along the samples. `gas.live["heat"](0, 0)` follows the field as its time goes on."""
        of, node = self.of, self.of.node
        names = of._axes
        if len(place) != len(names):
            _refuse(f"{self!r} is read at {len(names)} {'place' if len(names) == 1 else 'places'}, {_and(names)}, and {len(place)} "
                    f"{'is' if len(place) == 1 else 'are'} given.", f"Write `field({', '.join(names)})`, one number along each axis; of a "
                    f"point, `field(*point[:{len(names)}])`." if len(names) > 1 else "Write `field(x)`.")
        c = node.columns[self.index]
        place = [_number(p, f"{self!r}(...): the place along {n}") for n, p in zip(names, place, strict=True)]
        if width is not None:
            return self._about(place, width, at)
        at = None if at is None else _number(at, f"{self!r}(..., at=...): the moment, seconds along the samples,")
        if at is not None and not _changes(at) and not np.isfinite(at).all():
            _refuse(f"{self!r}(..., at=...): a moment is a finite number of seconds.", "Give the seconds along the samples.")
        moves = c.values is None and at is None
        shapes = [getattr(p, "shape", ()) for p in (*place, at)]
        try:
            shape = np.broadcast_shapes(*shapes)
        except ValueError:
            _refuse(f"{self!r}: the places given are {_and(_by(s) for s in shapes if s)} numbers, which do not go together.",
                    "Give arrays of one shape; for every x with every y, `np.meshgrid(xs, ys)`.")
        if any(map(_changes, place)) or c.values is None and _changes(at) or moves and (is_view(of) or TRACING.traces):
            return self._followed(c, place, None if c.values is not None else at, shape)
        v = self._there(place, (of._moment(self) if moves else at) if c.values is None else 0.0)
        if c.kind == "color":
            v = [ManimColor.from_rgba([*x[:3], x[3] if c.width == 4 else 1.0]) for x in v.reshape(-1, c.width)]
            out = np.empty(len(v), object)
            out[:] = v
            return out.reshape(shape) if shape else v[0]
        if self.name in of._whole and c.kind == "whole" and not np.isnan(v).any():
            v = v.astype(np.int64)
        v = v[..., 0] if c.width == 1 else v
        return v if np.ndim(v) else v.item()

    def _asked(self, place) -> list[tuple]:
        """What is read of the record for `place`, in the author's units, numbers or values that change: columns, places as the record
        has them, and how much the number at each counts, None where it is all. Along an axis whose places are not even the record
        has their index: one place, straight between them; and a curve is the numbers at the corners of the cell, weighed."""
        of, node = self.of, self.of.node
        if of._between[self.name] != "curve" or all(places is None for places in of._places):
            return [(self, tuple(p if places is None else _index(places, p, a.past == "repeat")
                                 for a, places, p in zip(node.axes, of._places, place, strict=True)), None)]
        apart = [None if places is None else _apart(places, a.past == "repeat") for a, places in zip(node.axes, of._places, strict=True)]
        asked = [(0, (), 1.0)]
        for n, (a, places, p) in enumerate(zip(node.axes, of._places, place, strict=True)):
            low, f, long = _cell(a, places, p)
            e = 1.0 - f
            there = [low if places is not None else a.first + a.step * low, low + 1.0 if places is not None else a.first + a.step * (low + 1.0)]
            here = [(0, there[0], (1.0 + 2.0 * f) * e * e), (1 << n, there[0], f * e * e * long),
                    (0, there[1], f * f * (3.0 - 2.0 * f)), (1 << n, there[1], -(f * f) * e * long)]
            asked = [(k | bit, (*q, i), by * w) for k, q, by in asked for bit, i, w in here]
        numbers = node.slopes(self.name, of._axes, apart)
        return [(numbers[k], q, by) for k, q, by in asked]

    def _there(self, place, moment) -> np.ndarray:
        """The numbers of the column at `place`, numbers or arrays in the author's units, by its width."""
        out = 0.0
        for column, q, by in self._asked(place):
            v = self.of.node.values(column.index, q, moment)
            out = out + (v if by is None else v * np.asarray(by)[..., None])
        return out

    def _then(self, place, component: int, moment) -> Expr:
        """One of them where the place or the moment changes."""
        out = None
        for column, q, by in self._asked(place):
            v = column.at(*q, component=component, moment=moment)
            v = v if by is None else v * by
            out = v if out is None else out + v
        return out

    def _about(self, place: list, width, at):
        """The mean over `width` about a place."""
        width, names = _number(width, f"{self!r}(..., width=...)"), self.of._axes
        if len(names) > 1:
            _refuse(f"{self!r}(..., width=...): the mean about a place is of a field of one axis, and this one has {_and(names)}.",
                    f"Take the mean of reads about it: `{', '.join('d' + n for n in names)} = np.meshgrid("
                    f"{', '.join(['np.linspace(-w/2, w/2, 9)'] * len(names))})`, `field({', '.join(f'{n} + d{n}' for n in names)}).mean()`; or of the "
                    "array first, `scipy.ndimage.uniform_filter`, and make a field of that.")
        if not _changes(width) and not (np.isfinite(width).all() and (width >= 0).all()):
            _refuse(f"{self!r}(..., width=...): a width is a finite number, 0 or more.", f"Give how far along {names} the mean goes, half of it to "
                    "each side.")
        return self.mean(place[0] - width / 2, place[0] + width / 2, at=at)

    def _followed(self, c, place: list, at, shape: tuple):
        """The same as expressions; `at` None is the field's own time, or no time at all of a column that has none."""
        if c.kind == "color" and c.width == 4:
            _refuse(f"{self!r} is read where the place or the moment changes, and its colours let light through, which a colour that "
                    "follows a value does not say.", "Give the colours without an opacity, and the opacity as a column of numbers.")
        own = self.of._get_tracked()[0] if at is None and c.values is None else 0.0

        def told(place, moment):
            place = [p if isinstance(p, Expr) else float(p) for p in place]
            moment = own if moment is None else moment if isinstance(moment, Expr) else float(moment)
            v = [self._then(place, k, moment) for k in range(c.width)]
            return LiveColor(v) if c.kind == "color" else v[0] if c.width == 1 else point(v) if c.width == 3 else tuple(v)

        return self._each(c, lambda *p: told(p[:-1], p[-1]), (*place, at), shape)

    def _each(self, c, one, given: tuple, shape: tuple):
        """`one` of what is `given`, for each of `shape`, as a read gives several; None goes to all."""
        if not shape:
            return one(*given)
        given = [np.broadcast_to(np.asarray(g, object), shape).reshape(-1) for g in given]
        rows = [one(*g) for g in zip(*given, strict=True)]
        if c.kind == "color":
            out = np.empty(len(rows), object)
            out[:] = rows
            return out.reshape(shape)
        items = [x for r in rows for x in (r if c.width > 1 else (r,))]
        return Vector(items).reshape(*shape, *([c.width] if c.width > 1 else []))

    def mean(self, a, b, *, at=None):
        """The mean of what lies from `a` to `b`, of a field of one axis: what the reads there integrate to, over the length.
        Where the two are one place it is the number there, and it is the same turned round. Numbers give a number, arrays an
        array (the bins of a spectrum, `mean(edges[:-1], edges[1:])`), and an end that changes a value, as a read does; `at`
        is as in a read."""
        of, node = self.of, self.of.node
        c, name = node.columns[self.index], of._axes[0]
        if len(of._axes) > 1:
            _refuse(f"{self!r}: a mean from one place to another is along one axis, and this one has {_and(of._axes)}.",
                    f"Take the mean of reads all over it, `field(*np.meshgrid({', '.join(n + 's' for n in of._axes)})).mean()`, or of the array "
                    "along the other axes first, and make a field of what is left.")
        if c.kind != "number":
            _refuse(f"{self!r} {'holds colours' if c.kind == 'color' else 'has numbers that are read at the nearest place, a class or an answer'}, "
                    "which have no mean here.", "Give numbers that are mixed: " + (
                        "the red, green and blue of them, or what the colours stand for." if c.kind == "color" else
                        "an array without `smooth=False`, or for the share of a class `(values == 3).astype(float)`, with `corners=True`."))
        if node.flow is not None:
            _refuse(f"{self!r}: between its moments it is carried along the velocity, and its mean from one place to another is not kept.",
                    f"Take the mean of reads, `field[{self.name!r}](np.linspace(a, b, 200)).mean()`, or leave the velocity out.")
        a, b = (_number(v, f"{self!r}.mean(a, b): an end, a place along {name},") for v in (a, b))
        at = None if at is None else _number(at, f"{self!r}.mean(..., at=...): the moment, seconds along the samples,")
        if any(v is not None and not _changes(v) and not np.isfinite(v).all() for v in (a, b, at)):
            _refuse(f"{self!r}.mean(a, b): its ends and its moment are finite numbers.", "Give the first and the last place.")
        moves = c.values is None and at is None
        live = any(map(_changes, (a, b, at))) or moves and (is_view(of) or TRACING.traces)
        try:
            shape = np.broadcast_shapes(*(np.shape(v) for v in (a, b, at) if isinstance(v, np.ndarray)))
        except ValueError:
            _refuse(f"{self!r}.mean(a, b): {_by(np.shape(a))} first ends and {_by(np.shape(b))} last ones do not go together.",
                    "Give as many of the one as of the other.")
        if live and shape:
            return self._each(c, lambda *given: self.mean(given[0], given[1], at=given[2]), (a, b, at), shape)
        if live:
            moment = of._get_tracked()[0] if moves else 0.0 if at is None else at if isinstance(at, Expr) else float(at)
            v = [self._mean(X, a if isinstance(a, Expr) else float(a), b if isinstance(b, Expr) else float(b),
                            lambda x, k=k: self._then([x], k, moment), lambda sums, q, k=k: sums.at(q, component=k, moment=moment)) for k in range(c.width)]
            return v[0] if c.width == 1 else point(v) if c.width == 3 else tuple(v)
        moment = 0.0 if c.values is not None else of._moment(self) if at is None else at
        v = np.stack([self._mean(np, a, b, lambda x, k=k: self._there([x], moment)[..., k],
                                 lambda sums, q, k=k: node.values(sums.index, [q], moment)[..., k]) for k in range(c.width)], -1)
        v = v[..., 0] if c.width == 1 else v
        return v if np.ndim(v) else v.item()

    def _mean(self, m, a, b, there, summed):
        """The mean of one component, by the operations of `m`, NumPy or `expr`; `there(x)` is the component at a place, and
        `summed(sums, q)` that of the column of sums at a place of the record.
        The two cells in which the ends lie are taken by themselves and what lies between by the sums, so that ends that come
        together leave no difference of large numbers; and in one cell the mean is that of its part alone."""
        axis, places = self.of.node.axes[0], self.of._places[0]
        n, again, curved = axis.count, axis.past == "repeat", self.of._between[self.name] == "curve"
        knots = axis.first + axis.step * np.arange(n + again) if places is None else places
        sums, up = self.of.node.sums(self.name, lambda v: _over_cells(v, axis, knots, places is None, curved)), np.sign(axis.step if places is None else places[1] - places[0])
        a, b = up * m.minimum(up * a, up * b), up * m.maximum(up * a, up * b)

        def cell(t):
            """The cell in which `t` lies; the one before the first is -1, the one after the last n - 1."""
            if places is None:
                q = (t - axis.first) / axis.step
            else:
                turns = m.floor((t - knots[0]) / (knots[-1] - knots[0])) if again else 0.0
                q = _index(places, t - turns * (knots[-1] - knots[0]), False) + turns * n
            return m.floor(q) if again else m.where(up * t < up * knots[0], -1.0, m.minimum(m.maximum(m.floor(q), 0.0), n - 1.0))

        def turned(k):
            turns = m.floor(k / n) if again else 0.0
            return turns, k - turns * n

        def place(k):  # of the cell's first end, in the author's units
            if places is None:
                return axis.first + axis.step * k
            turns, k = turned(k)
            own = X.sampled(X.lookup(0, len(places) - 1, places), k) if m is X else places[np.clip(k, 0, n - 1).astype(int)]
            return own + turns * (knots[-1] - knots[0])

        def part(x, y):  # the mean of a piece of one cell: of a cubic Simpson's rule is exact
            return (there(x) + 4 * there((x + y) / 2) + there(y)) / 6 if curved else there((x + y) / 2)

        def so_far(k):
            turns, k = turned(k)
            own = summed(sums, axis.first + axis.step * k)
            if not again:
                return own
            last = part(float(knots[-2]), float(knots[-1]))
            return own + turns * (summed(sums, axis.first + axis.step * (n - 1)) + last * (knots[-1] - knots[-2]))

        ka, kb = cell(a), cell(b)
        one = kb <= ka
        x, y = place(ka + 1), place(kb)
        most = (x - a) * part(a, x) + (so_far(kb) - so_far(ka + 1)) + (b - y) * part(y, b)
        return m.where(one, part(a, b), most / m.where(one, 1.0, b - a))


def _over_cells(v: np.ndarray, axis: Axis, knots: np.ndarray, even: bool, curved: bool) -> np.ndarray:
    """Of samples by places by width, the integral of what is read from each place to the next one."""
    n, wide = v.shape[1], np.diff(knots)[:v.shape[1] - 1, None]
    whole = (v[:, :-1] + v[:, 1:]) / 2 * wide
    if not curved or n < 2:
        return whole
    slope = curves.slopes(wider(v, 1, axis), 1, None if even else _apart(knots, axis.past == "repeat"))
    return whole + wide * (1.0 if even else wide) * (slope[:, :-1] - slope[:, 1:]) / 12


class Field(AlongSamples):
    """Numbers on a regular grid: a map's heights, a plate's temperature, the density of a gas.

        relief = P.Field(heights, y=(-90, 90), x=(-180, 180), wrap="x")     # 181 rows of 360 numbers
        relief(2.3, 48.9)                                                   # at x, y, in the axes' own units

    **The axes** are written in the order the array has them, one to three of `x`, `y` and `z`: an image, a map and what
    `np.meshgrid` gives have y first, and an array `a[ix, iy]` is `x=..., y=...`. Each is `(first, last)`, the places of its
    first and its last sample, `(90, -90)` where the first row is the top one, or a list with the place of every sample, even
    or not. Under `wrap="x"` (or `("x", "y")`) x goes round, as a longitude does, and the second number is where it begins
    again, one step after its last sample. Past any other end it stays as it is there.

    **One array is one column,** read by calling the field. A dict of them has several, `gas["heat"](x, y)`. An array may have
    2 to 4 numbers for each place after its axes, a velocity or a flow, or a colour each.

    **Between places** numbers go in a curve through the samples: heights given every kilometre are rolling land, a circle given by
    twelve places is round, and whoever reads them, a surface, what stands on it, its colours by `P.FieldPaint`, a counter, gets the
    same. What stands still or jumps in the numbers does so between them, with one exception: two equal samples with a step
    up before and down after them (0 0 1 1 0 0) are taken for a round top, 1/8 of the step above them. Heights rounded to whole
    metres are terraces: smooth them, or give more digits.
    `corners=True` is straight from place to place, for folds (a roof) and where a round top is not meant, though a surface over it is
    lit as a round one so far; `expr.SampledTable` has folds, along one way. What is a class (which land, 3 or 7) says `smooth=False`,
    and is that of the nearest place; an array of true and false is so by itself. Of several columns one is named,
    `smooth={"use": False}`, `corners={"share": True}`. Colours are mixed straight, and so is what a shader of your own reads of a
    field, whatever is said here.

    **It is read by x, y, z** whatever the array's order: at numbers; at arrays of them, `relief(*np.meshgrid(lon, lat))`; and at
    values that change, `relief(walk.value, 45)`, wherever a formula stands: a counter, a plot of a cut
    `axes.plot(lambda lon: relief(lon, 45))`, a contour line `axes.plot_implicit_curve(lambda x, y: relief(x, y) - 500)`. In colours it is `P.FieldPaint(relief)`, on any shape, on axes and on a map. A shader
    reads it as `Field2<float>` or the like in its `Params`: `P.ShaderEffect("map.slang", "Relief", land=relief)`, there
    `p.land.at(place)`. A field draws nothing by itself and says nothing of where it lies: the shader or the formula that reads
    it works out the place it asks for.

    **Of one axis,** a spectrum or a record of the sea's level, `spectrum.mean(500, 510)` is the mean of all that lies between, and
    `lambda x: spectrum.mean(x - 5, x + 5)` a curve of running means.

    **Where the numbers are from** says `source="ETOPO 2022, NOAA"`, or a `P.Source`, and `unit="m"` what they are counted in, of
    several columns `unit=dict(heat="K")`: the storyboard lists them, and nothing drawn depends on them.

    **As land in 3D** the formula of a surface reads it at each of its points, `P.ParametricSurface(lambda u, v: (u, v,
    .01 * relief(u, v)), u_range=(-180, 180), v_range=(-90, 90))`. Where its colours go by the numbers, or things are to stand
    on it, its heights go into a mesh; the rows that place copies can't read a field yet:

        x, y = np.meshgrid(np.linspace(-180, 180, 361), np.linspace(-90, 90, 181))
        at = np.arange(x.size).reshape(x.shape)
        a, b, c, d = at[:-1, :-1], at[:-1, 1:], at[1:, 1:], at[1:, :-1]     # the corners of each cell, counter-clockwise
        land = P.Mesh(np.stack([x, y, .01 * relief(x, y)], -1).reshape(-1, 3), np.stack([a, b, c, a, c, d], -1).reshape(-1, 3),
                      normals="smooth", color_by=relief(x, y).ravel())

    What changes with time is `P.Field.from_samples`."""

    _CODE = "FIELD_INVALID"
    _draws_nothing = ("a field draws nothing by itself: show it in colours, `P.Rectangle(fill_color=P.FieldPaint(field), fill_opacity=1)`, give it to a shader, "
                      "or read it, `field(x, y)`")

    def __init__(self, values, *, wrap=None, smooth=True, corners=False, source=None, unit=None, key: str | None = None, **axes):
        self._make(values, None, wrap, smooth, corners, key, source, unit, axes)

    @classmethod
    def from_samples(cls, fps, samples, *, time=None, wrap=None, smooth=True, corners=False, source=None, unit=None,
                     key: str | None = None, **axes) -> Field:
        """A field that changes, from a simulation or an instrument: `fps` samples a second, moments first in each array.

            gas = P.Field.from_samples(24, dict(density=d, heat=t, velocity=v), z=(-1, 1), y=(-1, 1), x=(-1, 1))
            P.ShaderEffect("gas.slang", "Glow", heat=gas["heat"])

        `samples` is one array or a dict of them, and the axes, `wrap`, `smooth`, `corners`, `source` and `unit` are as in `Field`. Between two moments each
        place goes evenly from one to the other, and a class stays until the next. A `velocity` among the samples says how fast
        what they show moves, along x, y and z whatever the order of the axes, in their units a second: all columns are then
        carried along it from one moment to the next, where a cloud would else fade out here and come up there. After the last
        moment it stays.

        `time`: the seconds along the samples; left out, the scene's time up to the last of them. It is the field's own quantity:
        a number, a value (`time=.25*P.time()` for slow motion), `gas.set(time=2)`, `gas.animate.set(time=3)`, and `gas.time` for
        others to follow. `gas["heat"](0, 0, 0)` is the number at the script's own moment, `gas["heat"](0, 0, 0, at=1.5)` at another."""
        self = cls.__new__(cls)
        self._make(samples, (fps, time), wrap, smooth, corners, key, source, unit, axes)
        return self

    def _make(self, values, sampled, wrap, smooth, corners, key, source, unit, axes: dict) -> None:
        if odd := [n for n in axes if n not in _NAMES or len(n) != 1]:
            _refuse(f"Field({odd[0]}=...): an axis is x, y or z.", "What changes with time is `P.Field.from_samples(fps, samples, "
                    "y=..., x=...)`, moments first in each array." if odd[0] in ("t", "time", "fps") and sampled is None else
                    "Give the array's axes in its own order: `y=(first, last), x=(first, last)`; a latitude is y and a longitude x.")
        step, time = 0, None
        if sampled is not None:
            time = sampled[1]
            try:
                fps = Fraction(sampled[0]).limit_denominator(1001)
            except (TypeError, ValueError, OverflowError):
                fps = Fraction(0)
            if fps <= 0:
                _refuse(f"Field.from_samples({sampled[0]!r}, ...): first comes how many moments a second there are, above 0.",
                        "Write `P.Field.from_samples(24, samples, y=..., x=...)`.")
            step = round(FLICKS_PER_SECOND / fps)
        moments = sampled is not None
        given = dict(values) if isinstance(values, dict) else {_ONLY: values}
        if not given:
            _refuse("Field: there is no column.", "Give an array, or a dict of arrays by name.")
        if odd := [n for n in given if not isinstance(n, str) or not n or n.endswith(SUMS) or SLOPES in n]:
            _refuse(f"Field: {odd[0]!r} is no name of a column.", "Name each column by a word, `dict(heat=values)`.")
        columns, colors = {}, set()
        for name, v in given.items():
            if (a := _colors(name, v)) is not None:
                colors.add(name)
            columns[name] = a if a is not None else _numbers(name, v)
        if not axes:
            a = next(iter(columns.values()))
            _refuse(f"Field: {_the(next(iter(columns)))} is {_by(a.shape)} numbers, and nothing says where they lie.",
                    "Give an axis for each, in the array's own order: `y=(first, last), x=(first, last)`, the places of the first and "
                    "the last sample.")
        shapes = {n: _shape_of(n, a, axes, moments) for n, a in columns.items()}
        if len(set(shapes.values())) > 1:
            _refuse("Field: its columns are grids of several shapes: " + ", ".join(f"{n} {_by(s)}" for n, s in shapes.items()) + ".",
                    "Give every column a value for each place" + (" and moment" if moments else "") + ".")
        first, shape = next(iter(columns)), next(iter(shapes.values()))[moments:]
        what = f"{_the(first)}, {_by(columns[first].shape)} numbers, has"
        wrap = () if wrap is None else tuple(wrap) if isinstance(wrap, (str, tuple, list)) else (wrap,)
        if odd := [n for n in wrap if n not in axes]:
            _refuse(f"Field(wrap={wrap[0] if len(wrap) == 1 else wrap!r}): {odd[0]!r} is none of its axes, {_and(axes)}.", "Name the axis that goes round, "
                    f"`wrap={next(iter(axes))!r}`, or several, `wrap=(\"x\", \"y\")`.")
        made = {n: _axis(n, v, k, n in wrap, what) for (n, v), k in zip(axes.items(), shape, strict=True)}
        names = sorted(axes)
        flow = moments and _FLOW in columns
        between = _between(smooth, corners, columns, colors, flow)
        nearest = {n for n, how in between.items() if how == "nearest"}
        _doubt({n: a for n, a in columns.items() if n not in nearest}, axes, shape, wrap, moments)
        if flow:
            wide = columns[_FLOW].shape[moments + len(axes):] or (1,)
            if wide != (len(names),):
                _refuse(f"Field.from_samples: {_FLOW!r} has {wide[0]} {'number' if wide[0] == 1 else 'numbers'} a place, and says how "
                        f"fast things move along {_and(names)}.", f"Give {len(names)}, in that order whatever the array's" + (
                            f": `velocity[..., :{len(names)}]`." if wide[0] > len(names) else "."))
            if uneven := [n for n in names if made[n][1] is not None]:
                _refuse(f"Field.from_samples: with a velocity among the samples, things are followed along even places, and those along "
                        f"{uneven[0]} are not even.", f"Give all samples at even places along {uneven[0]}, by `np.interp`, or leave the "
                        "velocity out.")
            _doubt_flow(fps, columns, axes, np.array([abs(made[n][0].step) for n in names]))
        node = SampledField(*(made[n][0] for n in names), step=step, flow=_FLOW if flow else None, key=key, type_name="Field")
        given_order = list(axes)
        turned = [given_order.index(n) + moments for n in reversed(names)]
        samples = {}
        for name, a in columns.items():
            kind = "color" if name in colors else "whole" if name in nearest else "number"
            # Along places that are not even a curve is worked out here (`Column._asked`), and the record asked at its samples alone.
            how = "curve" if between[name] == "curve" and all(made[n][1] is None for n in names) else "straight"
            a = a if a.ndim > moments + len(names) else a[..., None]
            a = a.transpose(*range(moments), *turned, a.ndim - 1)
            if moments:
                node.sampled(name, a.shape[-1], kind, between=how)
                samples[name] = a
            else:
                node.constant(name, a, kind, how)
        if moments:
            node.sample(samples, count=len(a))
        super().__init__(node)
        if moments:
            self._stand(time)
        self._axes, self._places, self._between = "".join(names), tuple(made[n][1] for n in names), between
        self._whole = frozenset(n for n, a in columns.items() if a.dtype.kind in "biu")
        said = "Field.from_samples(...)" if moments else "Field(...)"
        node.claims = claims.whole(said, source, unit) if len(columns) == 1 and not isinstance(unit, dict) else claims.of_columns(
            said, source, unit, {n: k for k, n in enumerate(columns)}, [n for n in columns if n not in colors and n not in nearest])

    # -- reading ----------------------------------------------------------------------------------
    def columns(self) -> list[str]:
        """The names of its columns; of one array, `["value"]`."""
        return [c.name for c in self.node.columns if not c.name.endswith(SUMS) and SLOPES not in c.name]

    def __getitem__(self, name) -> Column:
        """A column by its name, `gas["heat"]`."""
        names = self.columns()
        if name in names:
            return Column(self, name)
        near = difflib.get_close_matches(name, names, 3, .5) if isinstance(name, str) else []
        what = f"has no column {name!r}" if isinstance(name, str) else f"has its columns by its name, not {short(name)}"
        _refuse(f"{self!r} {what}{': near it ' + _and(map(repr, near)) if near else ''}.",
                f"It has {_and(map(repr, names))}." + ("" if isinstance(name, str) else " At a place it is read as `field(x, y)`."))

    def __call__(self, *place, at=None, width=None):
        """The number at a place of a field that one array made, `relief(x, y)`: one number along each axis, x first, in the axes'
        own units. Numbers give a number, arrays an array, and a value that changes a value. Of samples it is the moment that
        the field's `time` is at on this line of the script; `at`: another one, in seconds along the samples. `width`: the mean
        over so much about the place, of a field of one axis."""
        return self._one("read it at a place", f"field[{self.columns()[0]!r}]({', '.join(self._axes)})")(*place, at=at, width=width)

    def mean(self, a, b, *, at=None):
        """The mean of what lies from `a` to `b`, of a field of one axis that one array made (`Column.mean`): `spectrum.mean(500, 510)`.
        Of several columns name one, `field["red"].mean(a, b)`."""
        return self._one("have its mean taken", f"field[{self.columns()[0]!r}].mean(a, b)").mean(a, b, at=at)

    def _one(self, use: str, write: str) -> Column:
        names = self.columns()
        if len(names) > 1:
            _refuse(f"{self!r} has several columns, {_and(map(repr, names))}: which one is meant to {use}?", "Name it: `"
                    + write.replace("'", '"') + "`.")
        return Column(self, names[0])

    def _moment(self, column: Column):
        """The seconds along the samples on this line of the script; in a step of an updater, of its frame."""
        from palladion.timeline.script_state import _ValueUnknown

        value = self._get_tracked()[0]
        if _IN_CALL and CALL.get() is not None:
            return float(value)
        state = at_line.script()
        try:
            if plain_reads._OFF and (self.node.clips("value") or isinstance(self.node.base("value"), Expr)):
                raise _ValueUnknown("this function is called again when the film is made, at no line of the script")
            return float(at_base(value, repr(self)) if state is None else at_base(value, "", state._left_at, state._when))
        except (_ValueUnknown, NotImplementedError, ValueError) as e:
            why = str(e) if isinstance(e, _ValueUnknown) else "its time goes by what only the build knows"
        raise DiagnosticError(
            "PLAY_READ_UNKNOWN", f"{column!r} is read at the script's own moment, and {why}, so the moment is not known here.", *call_site(),
            fix="Say which one is meant, in seconds along the samples: `field(x, y, at=2.5)`.")

    def __repr__(self) -> str:
        axes = []
        for n, a, places in zip(self._axes, self.node.axes, self._places, strict=True):
            ends = (a.first, a.first + a.step * (a.count - 1)) if places is None else places[[0, a.count - 1]]
            axes.append(f"{a.count} along {n} from {ends[0]:g} to {ends[1]:g}{' and round' if a.past == 'repeat' else ''}")
        moments, names = sum(s.count for s in self.node.samples), self.columns()
        return (f"<Field{f' key={self.key!r}' if self.key is not None else ''}{'' if names == [_ONLY] else ' ' + '/'.join(names)}: "
                f"{', '.join(axes)}{f'; {moments} moments' if moments else ''}>")


def for_shader(value, what: str) -> tuple[Field, FieldColumn] | None:
    """What a shader takes of a field or a column of one: the field, which goes with it, and the record's column. None of
    anything else."""
    if isinstance(value, Field):
        value = value._one(f"be {what}", f"field[{value.columns()[0]!r}]")
    if not isinstance(value, Column):
        return None
    if uneven := [n for n, places in zip(value.of._axes, value.of._places, strict=True) if places is not None]:
        n = uneven[0]
        _refuse(f"{what}: the places of {value!r} along {n} are not even, and a shader reads even ones.",
                f"Read it at even places first, as many as it needs: `even = np.linspace(first, last, 256)`, then "
                f"`P.Field(field(even), {n}=(first, last))`; with other axes, at `np.meshgrid` of them all. By hand it is `np.interp`.")
    return value.of._real if is_view(value.of) else value.of, value.of.node.column(value.name)


__all__ = ["Field"]

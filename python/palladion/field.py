"""`Field`: numbers on a regular grid, still or over time, as an author gives them and reads them (C3; the format's page,
docs/doperpowers/specs/2026-12-24-sampled-field.md; the record, `core/fields.py`). The record's axes are x first and even: an
array in another order is turned here, and places that are not even are turned into their index in front of a read."""

from __future__ import annotations

import difflib
from fractions import Fraction
from itertools import permutations

import numpy as np

from palladion import expr as X
from palladion.core.fields import Axis, FieldColumn, SampledField
from palladion.core.timing import FLICKS_PER_SECOND
from palladion.expr import Expr, call_site
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject import at_line
from palladion.mobject import stepping as _stepping
from palladion.mobject.handle import Mobject, is_view
from palladion.mobject.stepping import CALL, TRACING
from palladion.mobject.tracker import ValueTracker
from palladion.mobject.values import Vector, fold, point
from palladion.plot.regions import at_base
from palladion.theme.colors import Color, LiveColor, ManimColor

_IN_CALL = False  # this module's hint that a stepped bake's call is active (`stepping.register`)
_stepping.register(globals())
_NAMES = "xyz"
_ONLY = "value"  # the column of a field that one array makes
_FLOW = "velocity"  # of samples: how fast what they show moves, the record's flow
_HOLES = ("Say in a second column where there is something: `ok = np.isfinite(values)`, then `P.Field(dict(values=np.where(ok, "
          "values, 0), there=ok.astype(float)), ...)`. Between places `values` divided by `there` is the mean of those there are.")


class FieldWarning(UserWarning):
    """An array that seems to lie otherwise than its axes say."""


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
        _refuse(f"Field({name}={_short(given)}): the places along {name} are two numbers or one list.", say)
    if not len(a) or not np.isfinite(a).all():
        _refuse(f"Field({name}={_short(given)}): the places along {name} are finite numbers.", say)
    if len(a) == 2 and (count != 2 or isinstance(given, (tuple, list))):
        if a[0] == a[1]:
            _refuse(f"Field({name}={_short(given)}): its first and its last sample lie at two places.", say)
        if count == 1 and not again:
            _refuse(f"Field({name}={_short(given)}): there is one sample along {name}, which lies at one place.", f"Give {name}=[{a[0]:g}].")
        return Axis(count, float(a[0]), float((a[1] - a[0]) / (count if again else count - 1)), past), None
    if len(a) != count and not (again and len(a) == count + 1):
        _refuse(f"Field({name}={_short(given)}): {name} has {len(a)} places, and {what} {count} samples along it.",
                f"The axes are written in the order the array has them. {say}")
    if count == 1:
        return Axis(1, float(a[0]), float(a[1] - a[0]) if len(a) == 2 else 1.0, past), None
    steps = np.diff(a)
    turned = np.flatnonzero(steps * (np.sign(steps[0]) or 1) <= 0)
    if len(turned):
        _refuse(f"Field({name}={_short(given)}): the places along {name} stand still or turn back after {a[turned[0]]:g}.",
                "Sort them, and the array with them: `i = np.argsort(places)`, `np.take(values, i, axis=...)`.")
    step = float((a[-1] - a[0]) / (len(a) - 1))
    if np.abs(a - (a[0] + step * np.arange(len(a)))).max() <= max(1e-6 * abs(step), 4 * eps * np.abs(a).max()):
        return Axis(count, float(a[0]), step, past), None
    if again and len(a) == count:
        _refuse(f"Field({name}={_short(given)}, wrap={name!r}): its places are not even, so it is not known where {name} begins again.",
                f"Give one more place after the last sample's, where {name} begins again.")
    return Axis(count, 0.0, 1.0, past), a


def _short(v) -> str:
    text = repr(v).replace("\n", "")
    return text if len(text) <= 40 else text[:36] + "...)"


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
            if a.dtype.kind != "f":
                continue
            first, second, before, last = (np.take(a, k, axis=i + moments) for k in (0, 1, -2, -1))
            near = 1e-6 * np.ptp(first)
            if near > 0 and _near(first, last, near) and not _near(first, second, near) and not _near(second, before, near):
                _warn(f"Field(wrap={n!r}): of {_the(name)} the last sample along {n} is its first again. Under wrap the second number "
                      f"of {n}= is where {n} begins again, one step after the last sample: leave that sample out of the array.")
                return


def _near(x, y, by: float) -> bool:
    return bool(np.abs(x - y).max() <= by)


# -- what the numbers are at a place: `GridField` (cpp/eval/src/fields.cpp), step by step ----------

def _between(x, y, w):
    return x + (y - x) * w


def _within(axis: Axis, i: np.ndarray) -> np.ndarray:
    """The sample that each whole number `i` stands for."""
    n = axis.count
    if axis.past == "edge":
        return np.clip(i, 0, n - 1).astype(np.int64)
    round_ = n if axis.past == "repeat" else max(2 * (n - 1), 1)
    r = np.fmod(i, round_)
    r = np.where(r < 0, r + round_, r)
    return (r if axis.past == "repeat" else np.minimum(r, round_ - r)).astype(np.int64)


def values_at(node: SampledField, name: str, place, seconds=0.0) -> np.ndarray:
    """A column of the record at places in its axes' units, x first, `seconds` along the samples: what the engine gives,
    (..., as many as it is wide). Numbers and arrays of them, which are broadcast."""
    columns = {c.name: c for c in node.columns}
    c = columns[name]
    *q, seconds = np.broadcast_arrays(*(np.asarray(p, float) for p in place), np.asarray(seconds, float))
    q = [(p - a.first) / a.step for p, a in zip(q, node.axes, strict=True)]
    lost = np.logical_or.reduce([np.isnan(p) for p in q])
    q = [np.clip(np.where(lost, 0.0, p), -1e15, 1e15) for p in q]
    samples = sum(s.count for s in node.samples)
    flicks = np.minimum(np.rint(seconds * FLICKS_PER_SECOND), 2.0 ** 62)
    k, share = np.zeros(seconds.shape, np.int64), np.zeros(seconds.shape)
    if c.values is None:
        whole = np.where(flicks > 0, flicks, 0).astype(np.int64)
        k, share = whole // node.step, (whole % node.step) / node.step
        share, k = np.where(k >= samples - 1, 0.0, share), np.minimum(k, samples - 1)
    starts = np.cumsum([0, *(s.count for s in node.samples)])

    def mixed(c, k, q):
        def load(at):
            row = np.zeros(k.shape, np.int64)
            for a, i in zip(reversed(node.axes), reversed(at), strict=True):
                row = row * a.count + i
            if c.values is not None:
                v = c.values[row].astype(float)
            elif len(node.samples) == 1:
                v = node.samples[0].values[c.name][k * node.rows + row].astype(float)
            else:
                held, v = np.searchsorted(starts, k, "right") - 1, np.empty((*k.shape, c.width))
                for e in np.unique(held):
                    here = held == e
                    v[here] = node.samples[e].values[c.name][(k[here] - starts[e]) * node.rows + row[here]]
            if c.kind == "light" and c.width == 4:
                v[..., :3] *= v[..., 3:]
            return v

        if c.kind == "whole":
            return load([_within(a, np.floor(p + 0.5)) for a, p in zip(node.axes, q, strict=True)])
        low = [np.floor(p) for p in q]
        way = [(p - at)[..., None] for p, at in zip(q, low, strict=True)]
        ends = [(_within(a, at), _within(a, at + 1)) for a, at in zip(node.axes, low, strict=True)]
        corner = [load([ends[a][n >> a & 1] for a in range(len(ends))]) for n in range(1 << len(ends))]
        for w in way:
            corner = [_between(x, y, w) for x, y in zip(corner[::2], corner[1::2], strict=True)]
        return corner[0]

    if c.values is not None or c.kind == "whole" or not share.any():
        v = mixed(c, k, q)
    else:
        w, h, after = share[..., None], node.step / FLICKS_PER_SECOND, np.minimum(k + 1, samples - 1)
        if node.flow is not None:
            was, to = (mixed(columns[node.flow], at, q) for at in (k, after))
            x = [p - was[..., i] * share * h / a.step for i, (p, a) in enumerate(zip(q, node.axes, strict=True))]
            y = [p + to[..., i] * (1 - share) * h / a.step for i, (p, a) in enumerate(zip(q, node.axes, strict=True))]
            v = _between(mixed(c, k, x), mixed(c, after, y), w)
        else:
            v, to = mixed(c, k, q), mixed(c, after, q)
            if c.rate is None:
                v = _between(v, to, w)
            else:
                a, b = (mixed(columns[c.rate], at, q) for at in (k, after))
                v = v + ((to - v) * (w * w * (3 - 2 * w)) + w * (1 - w) * h * (a * (1 - w) - b * w))
    if c.kind == "light" and c.width == 4:
        alpha = v[..., 3:]
        v[..., :3] = np.divide(v[..., :3], alpha, out=np.zeros_like(v[..., :3]), where=alpha != 0)
    v[lost] = np.nan
    return v


def where_along(field: Field, i: int, p):
    """The place `p` along axis `i`, x first, as the record has it: itself, or its index where the places are not even."""
    places = field._places[i]
    if places is None:
        return p
    up, again = np.sign(places[1] - places[0]), field.node.axes[i].past == "repeat"
    at = up * places
    if isinstance(p, Expr):
        return _index_of(at, up * p, again)
    q = up * p
    if again:
        q = at[0] + np.mod(q - at[0], at[-1] - at[0])
    return np.interp(q, at, np.arange(len(at)))


def _index_of(places: np.ndarray, p: Expr, again: bool) -> Expr:
    """The same of a value that changes: the two places round it are found by halves."""
    n, table = len(places) - 1, X.SampledTable(0, len(places) - 1, places)
    q = places[0] + X.mod(p - places[0], places[-1] - places[0]) if again else X.clip(p, places[0], places[-1])

    def half(_, low, high):
        middle = X.floor((low + high) / 2)
        below = X.sampled(table, middle) <= q
        return X.where(below, middle, low), X.where(below, high, middle)

    low, _ = X.loop(n.bit_length(), (0.0, float(n)), half)
    a, b = X.sampled(table, low), X.sampled(table, low + 1)
    return low + (q - a) / (b - a)


def _leaf(column: Column, place: tuple, moment) -> tuple:
    """A column at a place that changes, or at each moment, as the engine reads it: as many expressions as it is wide.
    `place`: along the record's axes; `moment`: seconds along the samples, None for the field's own time."""
    # return column.at(*place, moment=moment)  # the leaf's spelling in core/fields.py (C12 N6), when it is there
    raise DiagnosticError(
        "NOT_DRAWN_YET", f"{column!r} is read where the place or the moment changes, and that is not built yet: so far a field is "
        "read at numbers, and in a shader.", *call_site(),
        fix="Along a way that is known, read it at numbers first and follow the table: `xs = np.linspace(-20, 20, 81)`, then "
            "`X.sampled(X.SampledTable(-20, 20, relief(xs, 45)), x.value)`. On a picture or a surface, let a shader read it.")


# -- the author's own ---------------------------------------------------------------------------

def _number(v, what: str):
    """A place or a moment an author gives: an array of numbers, or an expression, or an array with one among its items."""
    if isinstance(v, Mobject):
        is_value = isinstance(v, ValueTracker)
        _refuse(f"{what} is a number, and {v!r} is {'a ValueTracker' if is_value else 'an object'}.",
                "Give `tracker.value`." if is_value else "Give its place, `dot.get_x(), dot.get_y()`.")
    v = fold(v)
    if isinstance(v, Expr):
        return v
    a = np.asarray(v)
    if a.dtype.kind == "O":
        items = [fold(x) for x in a.reshape(-1)]
        if any(isinstance(x, Expr) for x in items) and all(isinstance(x, (Expr, float, int, bool)) for x in items):
            changing = np.empty(len(items), object)
            changing[:] = items
            return changing.reshape(a.shape)
    try:
        if a.dtype.kind not in "biufO":
            raise TypeError
        return a.astype(float)
    except (TypeError, ValueError):
        _refuse(f"{what} is a number, an array of them or a value that changes, not {_short(v)}.", "Give one number along each axis.")


def _changes(v) -> bool:
    return isinstance(v, Expr) or isinstance(v, np.ndarray) and v.dtype.kind == "O"


class Column(FieldColumn):
    """One column of a field, `gas["heat"]`: read as `gas["heat"](x, y, z)`, or handed to a shader."""

    def __init__(self, of: Field, name: str):
        super().__init__(of.node, name)
        object.__setattr__(self, "of", of)

    def __repr__(self) -> str:
        return repr(self.of) if self.name == _ONLY and len(self.of.node.columns) == 1 else f"{self.of!r}[{self.name!r}]"

    def __call__(self, *place, at=None):
        """What it holds at a place: one number along each axis of the field, x first, in the axes' own units. Numbers give a
        number (a vector's column an array, a colours' a colour), arrays an array, and a value that changes a value.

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
        place = [where_along(of, i, p) if not isinstance(p, np.ndarray) or p.dtype.kind != "O" else
                 np.frompyfunc(lambda v, i=i: where_along(of, i, v), 1, 1)(p) for i, p in enumerate(place)]
        if any(map(_changes, place)) or c.values is None and _changes(at) or moves and (is_view(of) or TRACING.traces):
            return self._followed(c, place, None if c.values is not None else at, shape)
        v = values_at(node, self.name, place, (of._moment(self) if moves else at) if c.values is None else 0.0)
        if c.kind == "color":
            v = [ManimColor.from_rgba([*x[:3], x[3] if c.width == 4 else 1.0]) for x in v.reshape(-1, c.width)]
            out = np.empty(len(v), object)
            out[:] = v
            return out.reshape(shape) if shape else v[0]
        if c.kind == "whole" and not np.isnan(v).any():
            v = v.astype(np.int64)
        v = v[..., 0] if c.width == 1 else v
        return v if np.ndim(v) else v.item()

    def _followed(self, c, place: list, at, shape: tuple):
        """The same as expressions."""
        if c.kind == "color" and c.width == 4:
            _refuse(f"{self!r} is read where the place or the moment changes, and its colours let light through, which a colour that "
                    "follows a value does not say.", "Give the colours without an opacity, and the opacity as a column of numbers.")

        def told(place, moment):
            place = tuple(float(p) if not isinstance(p, Expr) else p for p in place)
            v = _leaf(self, place, moment if moment is None or isinstance(moment, Expr) else float(moment))
            return LiveColor(v[:3]) if c.kind == "color" else v[0] if c.width == 1 else point(v) if c.width == 3 else tuple(v)

        if not shape:
            return told(place, at)
        place = [np.broadcast_to(np.asarray(p, object), shape).reshape(-1) for p in place]
        at = [None] * len(place[0]) if at is None else np.broadcast_to(np.asarray(at, object), shape).reshape(-1)
        rows = [told(p, t) for *p, t in zip(*place, at, strict=True)]
        if c.kind == "color":
            out = np.empty(len(rows), object)
            out[:] = rows
            return out.reshape(shape)
        items = [x for r in rows for x in (r if c.width > 1 else (r,))]
        return Vector(items).reshape(*shape, *([c.width] if c.width > 1 else []))


class Field(Mobject):
    """Numbers on a regular grid: a map's heights, a plate's temperature, the density of a gas.

        relief = P.Field(heights, y=(-90, 90), x=(-180, 180), wrap="x")     # 181 rows of 360 numbers
        relief(2.3, 48.9)                                                   # at x, y, in the axes' own units

    **The axes** are written in the order the array has them, one to three of `x`, `y` and `z`: an image, a map and what
    `np.meshgrid` gives have y first, and an array `a[ix, iy]` is `x=..., y=...`. Each is `(first, last)`, the places of its
    first and its last sample, `(90, -90)` where the first row is the top one, or a list with the place of every sample, even
    or not. Under `wrap="x"` (or `("x", "y")`) x goes round, as a longitude does, and the second number is where it begins
    again, one step after its last sample. Past any other end it stays as it is there.

    **One array is one column,** read by calling the field. A dict of them has several, `gas["heat"](x, y)`. An array may have
    2 to 4 numbers for each place after its axes, a velocity or a flow, or a colour each. Between places numbers are mixed.
    Whole numbers (an array of `int` or `bool`: which land, is there water) are not, and are those of the nearest place: give
    heights that were measured in whole metres as `heights.astype(float)`.

    **It is read by x, y, z** whatever the array's order: at numbers, at arrays of them (`relief(*np.meshgrid(lon, lat))`), and
    in a shader, as `Field2<float>` or the like in its `Params`: `P.ShaderEffect("map.slang", "Relief", land=relief)`, there
    read as `p.land.at(place)`. A field draws nothing by itself and says nothing of where it lies: the shader or the formula
    that reads it works out the place it asks for.

    What changes with time is `P.Field.from_samples`."""

    _draws_nothing = ("a field draws nothing by itself: give it to a shader, `P.ShaderEffect(\"map.slang\", \"Relief\", land=field)`, "
                      "or read it, `field(x, y)`")

    def __init__(self, values, *, wrap=None, key: str | None = None, **axes):
        self._make(values, None, wrap, key, axes)

    @classmethod
    def from_samples(cls, fps, samples, *, time=None, wrap=None, key: str | None = None, **axes) -> Field:
        """A field that changes, from a simulation or an instrument: `fps` samples a second, moments first in each array.

            gas = P.Field.from_samples(24, dict(density=d, heat=t, velocity=v), z=(-1, 1), y=(-1, 1), x=(-1, 1))
            P.ShaderEffect("gas.slang", "Glow", heat=gas["heat"])

        `samples` is one array or a dict of them, and the axes and `wrap` are as in `Field`. Between two moments each place goes
        evenly from one to the other. A `velocity` among the samples says how fast what they show moves, along x, y and z
        whatever the order of the axes, in their units a second: all columns are then carried along it from one moment to the
        next, where a cloud would else fade out here and come up there. After the last moment it stays.

        `time`: the seconds along the samples, the scene's time where it is left out. It is the field's own quantity: a number, a
        value (`time=.25*P.time()` for slow motion), `gas.set(time=2)`, `gas.animate.set(time=3)`, and `gas.time` for others to
        follow. `gas["heat"](0, 0, 0)` is the number at the script's own moment, `gas["heat"](0, 0, 0, at=1.5)` at another."""
        self = cls.__new__(cls)
        self._make(samples, (fps, time), wrap, key, axes)
        return self

    def _make(self, values, sampled, wrap, key, axes: dict) -> None:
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
        if odd := [n for n in given if not isinstance(n, str) or not n]:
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
        _doubt(columns, axes, shape, wrap, moments)

        names = sorted(axes)
        flow = moments and _FLOW in columns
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
        node = SampledField(*(made[n][0] for n in names), step=step, time=time if time is None else _seconds(time),
                            flow=_FLOW if flow else None, key=key, type_name="Field")
        given_order = list(axes)
        turned = [given_order.index(n) + moments for n in reversed(names)]
        samples = {}
        for name, a in columns.items():
            kind = "color" if name in colors else "whole" if a.dtype.kind in "biu" and not (flow and name == _FLOW) else "number"
            a = a if a.ndim > moments + len(names) else a[..., None]
            a = a.transpose(*range(moments), *turned, a.ndim - 1)
            if moments:
                node.sampled(name, a.shape[-1], kind)
                samples[name] = a
            else:
                node.constant(name, a, kind)
        if moments:
            node.sample(samples, count=len(a))
        super().__init__(node)
        self._axes, self._places = "".join(names), tuple(made[n][1] for n in names)

    # -- reading ----------------------------------------------------------------------------------
    def columns(self) -> list[str]:
        """The names of its columns; of one array, `["value"]`."""
        return [c.name for c in self.node.columns]

    def __getitem__(self, name) -> Column:
        """A column by its name, `gas["heat"]`."""
        names = self.columns()
        if name in names:
            return Column(self, name)
        near = difflib.get_close_matches(name, names, 3, .5) if isinstance(name, str) else []
        what = f"has no column {name!r}" if isinstance(name, str) else f"has its columns by its name, not {_short(name)}"
        _refuse(f"{self!r} {what}{': near it ' + _and(map(repr, near)) if near else ''}.",
                f"It has {_and(map(repr, names))}." + ("" if isinstance(name, str) else " At a place it is read as `field(x, y)`."))

    def __call__(self, *place, at=None):
        """The number at a place of a field that one array made, `relief(x, y)`: one number along each axis, x first, in the axes'
        own units. Numbers give a number, arrays an array, and a value that changes a value. Of samples it is the moment that
        the field's `time` is at on this line of the script; `at`: another one, in seconds along the samples."""
        return self._one("read it at a place", f"field[{self.columns()[0]!r}]({', '.join(self._axes)})")(*place, at=at)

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
            return float(at_base(value, repr(self)) if state is None else at_base(value, "", state._left_at, state._when))
        except (_ValueUnknown, NotImplementedError, ValueError) as e:
            why = str(e) if isinstance(e, _ValueUnknown) else "its time goes by what only the build knows"
        raise DiagnosticError(
            "PLAY_READ_UNKNOWN", f"{column!r} is read at the script's own moment, and {why}, so the moment is not known here.", *call_site(),
            fix="Say which one is meant, in seconds along the samples: `field(x, y, at=2.5)`.")

    # -- its time ----------------------------------------------------------------------------------
    _get_tracked, _set_tracked = ValueTracker._get_tracked, ValueTracker._set_tracked

    def _refuse_still(self) -> None:
        if not self.node.step:
            _refuse(f"{self!r} stands still and has no time.", "Give the moments, `P.Field.from_samples(fps, samples, ...)`, each array "
                    "moments first.")

    @property
    def time(self):
        """The seconds along its samples, as they are at each instant."""
        self._refuse_still()
        return self._get_tracked()[0]

    @time.setter
    def time(self, value) -> None:
        self._refuse_still()
        self._set_tracked((_seconds(value),))

    def __repr__(self) -> str:
        axes = []
        for n, a, places in zip(self._axes, self.node.axes, self._places, strict=True):
            ends = (a.first, a.first + a.step * (a.count - 1)) if places is None else places[[0, a.count - 1]]
            axes.append(f"{a.count} along {n} from {ends[0]:g} to {ends[1]:g}{' and round' if a.past == 'repeat' else ''}")
        moments, names = sum(s.count for s in self.node.samples), self.columns()
        return (f"<Field{f' key={self.key!r}' if self.key is not None else ''}{'' if names == [_ONLY] else ' ' + '/'.join(names)}: "
                f"{', '.join(axes)}{f'; {moments} moments' if moments else ''}>")


def _seconds(value):
    value = _number(value, "a field's time, seconds along its samples,")
    if isinstance(value, np.ndarray):
        if value.shape or not np.isfinite(value).all():
            _refuse("Field(time=...): one finite number of seconds, or a value that changes.", "Give `.25*P.time()`, or a number.")
        value = float(value)
    return value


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

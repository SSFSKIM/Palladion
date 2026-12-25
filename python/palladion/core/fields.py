"""Numbers on a regular grid, still or over time (package.fbs SampledField), as a node: a `Table` whose rows are the places of
the grid, so its columns and samples are given as a table's are. It draws nothing; a shader's field or a formula reads a
column of it. The engine checks what the arrays hold (FIELD_INVALID); here only shapes are checked."""

from __future__ import annotations

import math
from collections.abc import Mapping, Sequence
from dataclasses import dataclass

import numpy as np

from palladion import expr as X
from palladion.ir import schema_fb as fb

from . import tables
from .nodes import Prop, Tracker
from .timing import FLICKS_PER_SECOND

PAST = {"edge": fb.Spread.Pad, "mirror": fb.Spread.Reflect, "repeat": fb.Spread.Repeat}


@dataclass(frozen=True)
class Axis:
    """`count` samples, the i-th at `first + i * step`, and what lies `past` the ends: "edge" (the end sample), "repeat" (it
    starts again after `count` steps) or "mirror"."""

    count: int
    first: float
    step: float
    past: str = "edge"


@dataclass(frozen=True, eq=False)
class FieldColumn:
    """A column of a field, as a shader's field takes it, and as a formula reads it (`at`)."""

    field: SampledField
    name: str

    @property
    def index(self) -> int:
        return next(i for i, c in enumerate(self.field.columns) if c.name == self.name)

    @property
    def width(self) -> int:
        return self.field.columns[self.index].width

    def at(self, *place, component: int = 0, moment=None) -> X.Expr:
        """A component of the column at a place, a number or an expression for each axis in its units, for a formula: mixed
        between the grid's places and between its samples. `moment`: seconds along the samples; left out, the field's own
        `value`, so that it slows down or stands still where that does."""
        return self._leaf(place, component, moment)

    def mean(self, *place, width, component: int = 0, moment=None) -> X.Expr:
        """The mean over `width` about a place, in the axes' units, a number or an expression: what a surface's point far away
        should have of a field that is finer than the surface is there. Of a column that a shader makes (`SampledField.made`),
        on one or two axes. Its slope is the plain one of what it mixes."""
        if self.field.columns[self.index].maker is None:
            raise ValueError(f"the column {self.name!r} holds numbers that were given; only one that a shader makes has its means so far")
        return self._leaf(place, component, moment, width)

    def _leaf(self, place, component, moment, width=None) -> X.Expr:
        field, axes = self.field, len(self.field.axes)
        if len(place) != axes:
            raise ValueError(f"a place in {field.type_name} is {axes} number{'s' * (axes > 1)}, one for each axis, not {len(place)}")
        if not 0 <= component < self.width:
            raise ValueError(f"component {component} of the column {self.name!r}, which is {self.width} wide")
        if moment is None:
            moment = field.read("value") if field.step else 0.0
        target = tables.ColumnTarget(field, self.index, int(component))
        return X.Expr(X.Op.Field, X.Type.F64, (*map(X.lift, place), X.lift(moment), *(() if width is None else (X.lift(width),))), 0.0, 0, target)


class SampledField(tables.Table, Tracker):
    """`axes`: 1 to 3, x first, along which the values follow one another: an array of a column is z by y by x (by its width),
    and one of samples has the count of them before that. `step`: flicks from one sample to the next. `time`: seconds along
    the samples, a number or an expression; left out, the scene's time. It is the node's `value`, as a tracker's, which may be
    animated and read. `flow`: the name of the sampled column that says
    how fast the stuff moves along each axis, in its units a second."""

    KIND = fb.NodeKind.SampledField
    value = Prop(fb.PropertyId.SampleTime, 1)  # seconds along the samples

    def __init__(self, *axes: Axis, step: int = 0, time=None, flow: str | None = None, **kw):
        if not 1 <= len(axes) <= 3:
            raise ValueError(f"a grid has 1 to 3 axes, not {len(axes)}")
        for a in axes:
            if a.count < 1 or a.past not in PAST:
                raise ValueError(f"{a!r}: one sample at least, and past the ends one of {', '.join(PAST)}")
        super().__init__(math.prod(a.count for a in axes), step=step, **kw)
        self.axes, self.flow = tuple(axes), flow
        if step:
            self.value = X.time() if time is None else time

    @property
    def shape(self) -> tuple[int, ...]:
        """Of an array with a value for each place."""
        return tuple(a.count for a in reversed(self.axes))

    @property
    def type_of(self) -> str:
        return self.type_name

    def makers(self) -> list:
        """The shaders that make columns of it (`Shader.makers`)."""
        return [c.maker for c in self.columns if c.maker is not None]

    def _flat(self, values, width: int | None, count: int, what: str) -> np.ndarray:
        a, own = np.asarray(values), self.shape
        if count > 1 or (count and a.ndim > len(own) and a.shape[:-1] != own):
            own = (count, *own)
        if a.shape == own:
            a = a[..., None]
        if a.shape[:-1] != own or (width is not None and a.shape[-1] != width):
            raise ValueError(f"{what} is {' by '.join(map(str, own))}{'' if width in (None, 1) else f' by {width}'} numbers, "
                             f"not {' by '.join(map(str, np.shape(values)))}")
        return a.reshape(-1, a.shape[-1])

    def constant(self, name: str, values, kind: str = "number") -> tables.Column:
        """A column that never changes: an array with a number or a vector for each place."""
        return super().constant(name, self._flat(values, None, 0, f"column {name!r}"), kind)

    def made(self, name: str, maker, least, greatest, kind: str = "number") -> tables.Column:
        """A column that a Shader makes for each frame that needs it: `maker` makes a texture whose size is the grid's, texel
        (i, j) the place (i, j). `least` and `greatest`: what its numbers lie between, a number or one a component; they are
        held to it."""
        if len(self.axes) > 2 or maker.size != (self.axes[0].count, self.axes[1].count if len(self.axes) > 1 else 1):
            raise ValueError(f"column {name!r}: a shader makes a grid of one or two axes, of its texture's size {maker.size}, not {self.shape}")
        low, high = (tuple(float(x) for x in np.atleast_1d(np.asarray(v, float))) for v in (least, greatest))
        if len(low) != len(high) or not 1 <= len(low) <= 4 or not all(math.isfinite(a) and math.isfinite(b) and a <= b for a, b in zip(low, high, strict=True)):
            raise ValueError(f"column {name!r}: its least and greatest are finite numbers, as many of each as a place has, and the least comes first; not {least!r} and {greatest!r}")
        return self._with(tables.Column(name, kind, len(low), maker=maker, least=low, greatest=high))

    def formula(self, name, value, kind="number"):
        raise TypeError("a grid's columns are arrays; a formula reads the field, and is not in it")

    read = Tracker.read  # of its properties, as any node's: a table's reads a row

    def sample(self, values: Mapping[str, Sequence], *, count: int = 1) -> None:
        """The next `count` samples of every sampled column, by name, each an array of `count` grids; of one, the grid
        itself will do."""
        widths = {c.name: c.width for c in self.columns}
        super().sample({k: self._flat(v, widths.get(k), count, f"column {k!r}") for k, v in values.items()}, count=count)

    def column(self, name: str) -> FieldColumn:
        """A column, for a shader's field."""
        if all(c.name != name for c in self.columns):
            raise ValueError(f"the field has no column {name!r}: it has {', '.join(c.name for c in self.columns) or 'none'}")
        return FieldColumn(self, name)

    def worked_out(self, target: tables.ColumnTarget, place: Sequence) -> float:
        """What `FieldColumn.at` gives at numbers, the seconds last (cpp/eval/include/palladion/eval/fields.h GridField)."""
        return float(self.values(target.column, place[:-1], float(place[-1]))[target.component])

    def supposed(self, target: tables.ColumnTarget) -> float | None:
        """Of a made column the middle of what it may be, for a script that asks how large a thing is about; None of any other."""
        c = self.columns[target.column]
        return None if c.maker is None else (c.least[target.component] + c.greatest[target.component]) / 2

    def values(self, column: int, place, seconds: float = 0.0) -> np.ndarray:
        """A column at places, an array of numbers for each axis, all of one shape or numbers: an array of that shape by the
        column's width. A place or moment that is not a number gives none."""
        c = self.columns[column]
        if c.maker is not None:
            raise ValueError(f"column {c.name!r} is made by a shader in each frame, so no script and no label can read a number of it: work it out in Python too, or show it by a surface or a shader")
        q = np.broadcast_arrays(*(np.asarray(v, float) for v in place))
        with np.errstate(all="ignore"):
            q = [(v - a.first) / a.step for v, a in zip(q, self.axes, strict=True)]
            odd = np.isnan(sum(q)) | math.isnan(seconds)
            q = [np.where(np.isnan(v), 0.0, np.clip(v, -1e15, 1e15)) for v in q]
            k, share = self._moment(0.0 if math.isnan(seconds) else seconds)
            h = self.step / FLICKS_PER_SECOND
            names = [x.name for x in self.columns]
            if c.values is not None or share == 0 or c.kind == "whole":
                v = self._mixed(c, k, q)
            elif self.flow is not None:
                flow = self.columns[names.index(self.flow)]
                was, to = self._mixed(flow, k, q), self._mixed(flow, k + 1, q)
                x = [v - was[..., a] * share * h / axis.step for a, (v, axis) in enumerate(zip(q, self.axes, strict=True))]
                y = [v + to[..., a] * (1 - share) * h / axis.step for a, (v, axis) in enumerate(zip(q, self.axes, strict=True))]
                v = _between(self._mixed(c, k, x), self._mixed(c, k + 1, y), share)
            else:
                v, to = self._mixed(c, k, q), self._mixed(c, k + 1, q)
                if c.rate is None:
                    v = _between(v, to, share)
                else:
                    rate = self.columns[names.index(c.rate)]
                    a, b, w = self._mixed(rate, k, q), self._mixed(rate, k + 1, q), share
                    v = v + ((to - v) * (w * w * (3 - 2 * w)) + w * (1 - w) * h * (a * (1 - w) - b * w))
            if c.kind == "light" and c.width == 4:
                v = np.concatenate([np.where(v[..., 3:] != 0, v[..., :3] / v[..., 3:], 0.0), v[..., 3:]], axis=-1)
        return np.where(odd[..., None], np.nan, v)

    def _moment(self, seconds: float) -> tuple[int, float]:
        count = sum(s.count for s in self.samples)
        flicks = round(min(max(seconds * FLICKS_PER_SECOND, 0.0), 2.0**62))
        if not count or flicks <= 0:
            return 0, 0.0
        k, left = divmod(flicks, self.step)
        return (count - 1, 0.0) if k >= count - 1 else (k, left / self.step)

    def _mixed(self, c: tables.Column, k: int, q: list) -> np.ndarray:
        a = c.values
        if a is None:
            for s in self.samples:
                if k < s.count:
                    a = s.values[c.name].reshape(s.count, self.rows, c.width)[k]
                    break
                k -= s.count
        a = a.reshape(self.rows, c.width).astype(float)
        if c.kind == "light" and c.width == 4:
            a = np.concatenate([a[:, :3] * a[:, 3:], a[:, 3:]], axis=1)
        whole = c.kind == "whole"
        low = [np.floor(v + 0.5 if whole else v) for v in q]

        def corner(n: int) -> np.ndarray:
            row = 0
            for i in reversed(range(len(self.axes))):
                row = row * self.axes[i].count + _within(self.axes[i], low[i] + (n >> i & 1))
            return a[row]

        if whole:
            return corner(0)
        r = [corner(n) for n in range(1 << len(q))]
        for v, at in zip(q, low, strict=True):
            r = [_between(x, y, (v - at)[..., None]) for x, y in zip(r[::2], r[1::2], strict=True)]
        return r[0]


def _between(x, y, w):
    return x + (y - x) * w


def _within(axis: Axis, i: np.ndarray) -> np.ndarray:
    """The samples that whole numbers stand for."""
    n = axis.count
    if axis.past == "edge":
        return np.clip(i, 0, n - 1).astype(np.int64)
    if axis.past == "repeat":
        return np.mod(i, n).astype(np.int64)
    r = np.mod(i, max(2 * (n - 1), 1))
    return np.minimum(r, max(2 * (n - 1), 1) - r).astype(np.int64)


def write(emitter, n: SampledField) -> tuple[int, int]:
    """The kind of a SampledField, by the scene's emitter."""
    b = emitter.b
    columns, samples = tables.columns_and_samples(emitter, n)
    columns = emitter.vector(fb.SampledFieldStartColumnsVector, columns)
    samples = emitter.vector(fb.SampledFieldStartSamplesVector, samples)
    axes = []
    for a in n.axes:
        fb.FieldAxisStart(b)
        fb.FieldAxisAddCount(b, a.count)
        fb.FieldAxisAddPast(b, PAST[a.past])
        fb.FieldAxisAddFirst(b, float(a.first))
        fb.FieldAxisAddStep(b, float(a.step))
        axes.append(fb.FieldAxisEnd(b))
    axes = emitter.vector(fb.SampledFieldStartAxesVector, axes)
    names = [c.name for c in n.columns]
    if n.flow is not None and n.flow not in names:
        raise ValueError(f"the field has the flow {n.flow!r}, and no such column")
    fb.SampledFieldStart(b)
    fb.SampledFieldAddAxes(b, axes)
    fb.SampledFieldAddColumns(b, columns)
    fb.SampledFieldAddSamples(b, samples)
    fb.SampledFieldAddSampleStep(b, n.step)
    if n.flow is not None:
        fb.SampledFieldAddFlow(b, names.index(n.flow))
    return n.KIND, fb.SampledFieldEnd(b)

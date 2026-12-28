"""Numbers on a regular grid, still or over time (package.fbs SampledField), as a node: a `Table` whose rows are the places of
the grid, so its columns and samples are given as a table's are. It draws nothing; a shader's field or a formula reads a
column of it. The engine checks what the arrays hold (FIELD_INVALID); here only shapes are checked."""

from __future__ import annotations

import math
from collections.abc import Mapping, Sequence
from dataclasses import dataclass, replace

import numpy as np

from palladion import expr as X
from palladion.ir import schema_fb as fb

from . import tables
from .timing import FLICKS_PER_SECOND

SUMS = " (sums)"  # what follows a column's name in that of its sums (`SampledField.sums`)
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
        """A component of the column at a place, a number or an expression for each axis in its units, for a formula: between the
        grid's places as the column says, and mixed between its samples. `moment`: seconds along the samples; left out, the field's own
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


class SampledField(tables.Table):
    """`axes`: 1 to 3, x first, along which the values follow one another: an array of a column is z by y by x (by its width),
    and one of samples has the count of them before that. `step`: flicks from one sample to the next. `time`: seconds along
    the samples, as a table's. `flow`: the name of the sampled column that says how fast the stuff moves along each axis, in its
    units a second."""

    KIND = fb.NodeKind.SampledField
    def __init__(self, *axes: Axis, step: int = 0, time=None, flow: str | None = None, **kw):
        if not 1 <= len(axes) <= 3:
            raise ValueError(f"a grid has 1 to 3 axes, not {len(axes)}")
        for a in axes:
            if a.count < 1 or a.past not in PAST:
                raise ValueError(f"{a!r}: one sample at least, and past the ends one of {', '.join(PAST)}")
        super().__init__(math.prod(a.count for a in axes), step=step, time=time, **kw)
        self.axes, self.flow = tuple(axes), flow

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

    def _with(self, c: tables.Column) -> tables.Column:
        if c.between not in ("straight", "curve") or c.between == "curve" and (c.kind != "number" or c.maker is not None):
            raise ValueError(f"column {c.name!r}: from place to place it is \"straight\", or as a number that no shader makes a \"curve\"; the nearest "
                             f"place's is one of the kind \"whole\"; not {c.between!r} of the kind {c.kind!r}")
        return super()._with(c)

    def constant(self, name: str, values, kind: str = "number", between: str = "straight") -> tables.Column:
        """A column that never changes: an array with a number or a vector for each place."""
        values = tables._frozen(self._flat(values, None, 0, f"column {name!r}"), None, f"column {name!r}")
        return self._with(tables.Column(name, kind, values.shape[1], values=values, between=between))

    def sampled(self, name: str, width: int = 1, kind: str = "number", rate: str | None = None, between: str = "straight") -> tables.Column:
        """A column whose values `sample` gives."""
        return self._with(tables.Column(name, kind, int(width), rate=rate, between=between))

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

    def sums(self, name: str, cells) -> FieldColumn:
        """Of a field of one axis: the integral of the column `name` from the first place to each, in doubles, as a column of its
        own that is made when it is first asked for. `cells(a)`: of samples by places by width, the integral over each of the
        cells between two places."""
        own = name + SUMS
        if all(c.name != own for c in self.columns):
            c = self.columns[self.column(name).index]

            def run(a: np.ndarray, count: int) -> np.ndarray:
                a = a.reshape(count, -1, c.width).astype(float)
                out = np.zeros_like(a)
                np.cumsum(cells(a), axis=1, out=out[:, 1:])
                return tables._frozen(out.reshape(-1, c.width), c.width, own)

            self.columns = (*self.columns, tables.Column(own, "number", c.width, values=None if c.values is None else run(c.values, 1)))
            if c.values is None:
                self.samples = tuple(replace(x, values={**x.values, own: run(x.values[name], x.count)}) for x in self.samples)
        return FieldColumn(self, own)

    def worked_out(self, target: tables.ColumnTarget, place: Sequence) -> float:
        """What `FieldColumn.at` gives at numbers, the seconds last (cpp/eval/include/palladion/eval/fields.h GridField)."""
        return float(self.values(target.column, place[:-1], place[-1])[target.component])

    def supposed(self, target: tables.ColumnTarget) -> float | None:
        """Of a made column the middle of what it may be, for a script that asks how large a thing is about; None of any other."""
        c = self.columns[target.column]
        return None if c.maker is None else (c.least[target.component] + c.greatest[target.component]) / 2

    def values(self, column: int, place, seconds=0.0) -> np.ndarray:
        """A column at places in the axes' units, x first, `seconds` along the samples, all of them numbers or arrays that go
        together: an array of their shape by the column's width, step by step as cpp/eval/src/fields.cpp GridField has it. A
        place or a moment that is not a number gives none."""
        if self.columns[column].maker is not None:
            raise ValueError(f"column {self.columns[column].name!r} is made by a shader in each frame, so no script and no label can read a number of it: work it out in Python too, or show it by a surface or a shader")
        c, columns = self.columns[column], {x.name: x for x in self.columns}
        *q, seconds = np.broadcast_arrays(*(np.asarray(p, float) for p in place), np.asarray(seconds, float))
        q = [(p - a.first) / a.step for p, a in zip(q, self.axes, strict=True)]
        lost = np.logical_or.reduce([np.isnan(seconds), *(np.isnan(p) for p in q)])
        q = [_held(np.where(lost, 0.0, p)) for p in q]
        samples = sum(s.count for s in self.samples)
        flicks = np.minimum(np.rint(seconds * FLICKS_PER_SECOND), 2.0 ** 62)
        k, share = np.zeros(seconds.shape, np.int64), np.zeros(seconds.shape)
        if c.values is None:
            whole = np.where(flicks > 0, flicks, 0).astype(np.int64)
            k, share = whole // self.step, (whole % self.step) / self.step
            share, k = np.where(k >= samples - 1, 0.0, share), np.minimum(k, samples - 1)
        starts = np.cumsum([0, *(s.count for s in self.samples)])

        def through(load, q):
            """Along the first axis, then the second, then the third, the curve through the samples (common.fbs SamplesBetween)."""
            low = [np.floor(p) for p in q]
            at = [[_within(a, i + j) for j in (-1, 0, 1, 2)] for a, i in zip(self.axes, low, strict=True)]
            r = [load([at[a][n >> 2 * a & 3] for a in range(len(q))]) for n in range(1 << 2 * len(q))]
            for axis, p, i, (s, t, u, w) in zip(self.axes, q, low, at, strict=True):
                # Past an end that is held there is no sample, and the slope is that of the one step inside.
                m, n = ((np.maximum(y - x, 1) if axis.past == "edge" else np.full_like(x, 2))[..., None] for x, y in ((s, u), (t, w)))
                r = [X.curve(b, c, (c - a) / m, (d - b) / n, (p - i)[..., None]) for a, b, c, d in zip(*(iter(r),) * 4, strict=True)]
            return r[0]

        def mixed(c, k, q):
            def load(at):
                row = np.zeros(k.shape, np.int64)
                for a, i in zip(reversed(self.axes), reversed(at), strict=True):
                    row = row * a.count + i
                if c.values is not None:
                    v = c.values[row].astype(float)
                elif len(self.samples) == 1:
                    v = self.samples[0].values[c.name][k * self.rows + row].astype(float)
                else:
                    held, v = np.searchsorted(starts, k, "right") - 1, np.empty((*k.shape, c.width))
                    for e in np.unique(held):
                        here = held == e
                        v[here] = self.samples[e].values[c.name][(k[here] - starts[e]) * self.rows + row[here]]
                if c.kind == "light" and c.width == 4:
                    v[..., :3] *= v[..., 3:]
                return v

            if c.kind == "whole":
                return load([_within(a, np.floor(p + 0.5)) for a, p in zip(self.axes, q, strict=True)])
            if c.between == "curve":
                return through(load, [np.clip(p, 0, a.count - 1) if a.past == "edge" else p for a, p in zip(self.axes, q, strict=True)])
            low = [np.floor(p) for p in q]
            way = [(p - at)[..., None] for p, at in zip(q, low, strict=True)]
            ends = [(_within(a, at), _within(a, at + 1)) for a, at in zip(self.axes, low, strict=True)]
            corner = [load([ends[a][n >> a & 1] for a in range(len(ends))]) for n in range(1 << len(ends))]
            for w in way:
                corner = [_between(x, y, w) for x, y in zip(corner[::2], corner[1::2], strict=True)]
            return corner[0]

        if c.values is not None or c.kind == "whole" or not share.any():
            v = mixed(c, k, q)
        else:
            w, h, after = share[..., None], self.step / FLICKS_PER_SECOND, np.minimum(k + 1, samples - 1)
            if self.flow is not None:
                was, to = (mixed(columns[self.flow], at, q) for at in (k, after))
                x = [_held(p - was[..., i] * share * h / a.step) for i, (p, a) in enumerate(zip(q, self.axes, strict=True))]
                y = [_held(p + to[..., i] * (1 - share) * h / a.step) for i, (p, a) in enumerate(zip(q, self.axes, strict=True))]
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


def _held(q):
    """A place in steps, no farther out than where a step still has a whole number (field_rule.h kFar)."""
    return np.clip(q, -1e15, 1e15)


def _between(x, y, w):
    return x + (y - x) * w


def _within(axis: Axis, i: np.ndarray) -> np.ndarray:
    """The sample that each whole number `i` stands for."""
    n = axis.count
    if axis.past == "edge":
        return np.clip(i, 0, n - 1).astype(np.int64)
    round_ = n if axis.past == "repeat" else max(2 * (n - 1), 1)
    r = np.mod(i, round_)
    return (r if axis.past == "repeat" else np.minimum(r, round_ - r)).astype(np.int64)


def write(emitter, n: SampledField) -> tuple[int, int]:
    """The kind of a SampledField, by the scene's emitter."""
    tables.refuse_drawn(n, "numbers on a grid draw nothing and lie nowhere by themselves. What reads them says where: move or fade that")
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

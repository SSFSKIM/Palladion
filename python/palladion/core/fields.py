"""Numbers on a regular grid, still or over time (package.fbs SampledField), as a node: a `Table` whose rows are the places of
the grid, so its columns and samples are given as a table's are. It draws nothing; a shader's field or a formula reads a
column of it. The engine checks what the arrays hold (FIELD_INVALID); here only shapes are checked."""

from __future__ import annotations

import math
from collections import OrderedDict
from collections.abc import Mapping, Sequence
from dataclasses import dataclass, replace

import numpy as np

from palladion import expr as X
from palladion.expr import curves
from palladion.ir import schema_fb as fb

from . import tables
from .timing import FLICKS_PER_SECOND

SUMS, SLOPES = " (sums)", " (slopes "  # what follows a column's name in that of its sums and its slopes (`SampledField.sums`, `slopes`)
PAST = {"edge": fb.Spread.Pad, "mirror": fb.Spread.Reflect, "repeat": fb.Spread.Repeat}


class _Kept:
    """The numbers that curves went by lately (`curves.numbers`), of whole moments. Those of one are worked out once as much has been
    read of it by the samples round each place as that takes."""

    MOST = 2 ** 27  # bytes

    def __init__(self):
        self.made, self.read, self.size = OrderedDict(), OrderedDict(), 0

    def of(self, values: np.ndarray, moment: int, work: int, least: int, make) -> list[np.ndarray] | None:
        """Those of a moment of `values`, or None while less than `least` work has been done on it, now with `work` more."""
        key = (id(values), moment)
        if (kept := self.made.get(key)) is not None:
            self.made.move_to_end(key)
            return kept[1]
        done = self.read.pop(key, (None, 0))[1] + work
        if done <= least:
            self.read[key] = (values, done)  # which holds the array, so that its id stays its own
            while len(self.read) > 64:
                self.read.popitem(last=False)
            return None
        got = make()
        size = sum(m.nbytes for m in got)
        if size <= self.MOST:
            self.made[key], self.size = (values, got, size), self.size + size
            while self.size > self.MOST:
                self.size -= self.made.popitem(last=False)[1][2]
        return got


_kept = _Kept()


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
        """Of a field of one axis: the integral of the column `name` from the first place to each. `cells(a)`: of samples by places
        by width, the integral over each of the cells between two places."""
        def run(a: np.ndarray) -> list[np.ndarray]:
            out = np.zeros_like(a)
            np.cumsum(cells(a), axis=1, out=out[:, 1:])
            return [out]

        return self._derived(name, (name + SUMS,), run)[0]

    def slopes(self, name: str, along: str, apart: Sequence[np.ndarray | None]) -> list[FieldColumn]:
        """The numbers that the curve of the column `name` goes by at each place (`curves.numbers`), itself the first: the k-th are its
        slopes along each axis whose bit k has. `along`: the axes' names; `apart`: of an axis whose places aren't even how far
        its steps go, with two at either end that lead past it (`distances`), and its slopes are by the unit, else by the step."""
        axes = tuple(range(len(self.axes), 0, -1))  # of moments by grid, the last axis along the first of `self.axes`
        own = [f"{name}{SLOPES}{''.join(n for i, n in enumerate(along) if k >> i & 1)})" for k in range(1, 1 << len(axes))]

        def run(a: np.ndarray) -> list[np.ndarray]:
            a = a.reshape(-1, *self.shape, a.shape[-1])
            for at, axis in zip(axes, self.axes, strict=True):
                a = wider(a, at, axis)
            return curves.numbers(a, axes, dict(zip(axes, apart, strict=True)))[1:]

        return [self.column(name), *self._derived(name, own, run)]

    def _derived(self, name: str, own: Sequence[str], run) -> list[FieldColumn]:
        """Columns that are worked out of the column `name`, in doubles, when they are first asked for: `run` makes each of them of its
        samples by places by width."""
        if all(c.name != own[0] for c in self.columns):
            c = self.columns[self.column(name).index]

            def made(a: np.ndarray, count: int) -> dict[str, np.ndarray]:
                got = run(a.reshape(count, -1, c.width).astype(float))
                return {n: tables._frozen(v.reshape(-1, c.width), c.width, n) for n, v in zip(own, got, strict=True)}

            still = {} if c.values is None else made(c.values, 1)
            self.columns = (*self.columns, *(tables.Column(n, "number", c.width, values=still.get(n)) for n in own))
            if c.values is None:
                self.samples = tuple(replace(x, values={**x.values, **made(x.values[name], x.count)}) for x in self.samples)
        return [FieldColumn(self, n) for n in own]

    def _through(self, c: tables.Column, load, k: np.ndarray, q: list[np.ndarray]) -> np.ndarray:
        """The curve through the samples of the column `c` at the places `q`, in steps, in the moments `k`; `load(at, k)` are the numbers at
        whole places. The slopes are worked out of the samples round each place, or where much is read of all there are."""
        axes, corners = tuple(range(len(q))), range(1 << len(q))
        q = [np.clip(p, 0, a.count - 1) if a.past == "edge" else p for a, p in zip(self.axes, q, strict=True)]
        low = [np.floor(p).astype(np.int64) for p in q]
        share, moments = [(p - i)[:, None] for p, i in zip(q, low, strict=True)], np.unique(k)

        def along(j: int, i: np.ndarray) -> np.ndarray:
            return i.reshape(*(1,) * j, len(i), *(1,) * (len(q) - 1 - j), *i.shape[1:])

        def all_of(e: int) -> list[np.ndarray]:
            v = load([along(j, np.arange(a.count)) for j, a in enumerate(self.axes)], e)
            for j, a in enumerate(self.axes):
                v = wider(v, j, a)
            return curves.numbers(v, axes)

        work, least, first, whole = len(k) * 6 ** len(q), max(self.rows, 4096), 0, {}
        if len(moments) == 1 or work > least * len(moments):
            given = [(0, 1, c.values)] if c.values is not None else []
            for s in self.samples if c.values is None else ():
                given.append((first, s.count, s.values[c.name]))
                first += s.count
            for first, count, values in given:
                for e in moments[(moments >= first) & (moments < first + count)]:
                    whole[e] = _kept.of(values, int(e) - first, work // len(moments), least, lambda e=e: all_of(e))
        if not whole or any(made is None for made in whole.values()):
            near = [along(j, i + np.arange(-2, 4)[:, None]) for j, i in enumerate(low)]
            v = load([within(a, i) for a, i in zip(self.axes, near, strict=True)], k)
            for a, i in zip(self.axes, near, strict=True):
                if a.past == "edge":
                    v = np.where(((i >= 0) & (i < a.count))[..., None], v, np.nan)
            made = curves.numbers(v, axes)
            return curves.cell([[m[tuple(n >> j & 1 for j in axes)] for m in made] for n in corners], share)
        out = np.empty((len(k), c.width))
        for e, made in whole.items():
            here, at = k == e, []
            for n in corners:
                i = [low[j][here] + (n >> j & 1) for j in axes]
                # On its way back a mirrored axis has the slopes along it the other way round.
                back = [np.where(np.mod(x, 2 * max(a.count - 1, 1)) >= a.count, -1.0, 1.0)[:, None] if a.past == "mirror" else 1.0 for a, x in zip(self.axes, i, strict=True)]
                there = tuple(within(a, x) for a, x in zip(self.axes, i, strict=True))
                at.append([m[there] * math.prod(back[j] for j in axes if bits >> j & 1) for bits, m in enumerate(made)])
            out[here] = curves.cell(at, [f[here] for f in share])
        return out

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

        def mixed(c, k, q):
            def load(at, k=k):
                row = np.zeros((), np.int64)
                for a, i in zip(reversed(self.axes), reversed(at), strict=True):
                    row = row * a.count + i
                row, k = np.broadcast_arrays(row, k)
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
                return load([within(a, np.floor(p + 0.5)) for a, p in zip(self.axes, q, strict=True)])
            if c.between == "curve":
                return self._through(c, load, k.reshape(-1), [p.reshape(-1) for p in q]).reshape(*k.shape, c.width)
            low = [np.floor(p) for p in q]
            way = [(p - at)[..., None] for p, at in zip(q, low, strict=True)]
            ends = [(within(a, at), within(a, at + 1)) for a, at in zip(self.axes, low, strict=True)]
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


def wider(v: np.ndarray, at: int, axis: Axis) -> np.ndarray:
    """An array of doubles whose axis `at` goes along `axis`, with two more samples at either end: those that stand there, or, where
    the end is held, none (`curves.slopes`)."""
    if axis.past == "edge":
        return curves.with_none_past(v, at)
    return np.take(v, within(axis, np.arange(-2, axis.count + 2)), axis=at)


def _held(q):
    """A place in steps, no farther out than where a step still has a whole number (field_rule.h kFar)."""
    return np.clip(q, -1e15, 1e15)


def _between(x, y, w):
    return x + (y - x) * w


def within(axis: Axis, i: np.ndarray) -> np.ndarray:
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

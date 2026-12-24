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
    """A column of a field, as a shader's field takes it."""

    field: SampledField
    name: str

    @property
    def index(self) -> int:
        return next(i for i, c in enumerate(self.field.columns) if c.name == self.name)


class SampledField(tables.Table, Tracker):
    """`axes`: 1 to 3, x first, along which the values follow one another: an array of a column is z by y by x (by its width),
    and one of samples has the count of them before that. `step`: flicks from one sample to the next. `time`: seconds along
    the samples, a number or an expression; left out, the scene's time. It is the node's `value`, as a tracker's, which may be
    animated and read. `flow`: the name of the sampled column that says
    how fast the stuff moves along each axis, in its units a second."""

    KIND = fb.NodeKind.SampledField
    value = Prop(fb.PropertyId.SampleTime, 1)  # seconds along the samples
    read = Tracker.read  # of its properties, as any node's: a table's reads a row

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
        """The shaders it reads: none (`Shader.makers`)."""
        return []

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


def _refuse_drawn(n: SampledField) -> None:
    """Refuses a field that is moved, turned or faded as an object that draws: nothing of it would be seen, without a word."""
    from palladion.core.scene import SceneInvalid

    clip = next((c for c in n._clips if c.prop is not SampledField.value), None)
    stated = next((name for name in n.stated_properties() if name not in ("value", "visible")), None)
    if clip is not None or stated is not None:
        raise SceneInvalid(f"{n.type_name} has no {clip.prop.name if clip is not None else stated}: numbers on a grid draw nothing "
                           "and lie nowhere by themselves. What reads them says where: move or fade that",
                           clip.site if clip is not None else n.site)


def write(emitter, n: SampledField) -> tuple[int, int]:
    """The kind of a SampledField, by the scene's emitter."""
    _refuse_drawn(n)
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

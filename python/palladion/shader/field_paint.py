"""`FieldPaint`: the numbers of a field in colours, where a shape's colour goes (C3). It is a shader's paint (`field_paint.slang`);
a map lays the same numbers on the Earth by one of its own, which reads this one's fields (maps/ground.py)."""

from __future__ import annotations

from pathlib import Path

import numpy as np

from palladion.core.fields import FieldColumn
from palladion.expr import Expr
from palladion.field import Field, for_shader
from palladion.plot.regions import at_script
from palladion.theme.colors import color
from palladion.theme.palettes import DEFAULT_PALETTE, mixed, palette_stops

from .coarser import coarser, filled
from .effects import ShaderPaint, ShaderSampler

_FILE = Path(__file__).with_name("field_paint.slang")
#: What an author calls a field of the shader, where that is not its own name.
_SAID = {"color_range": "span", "line_color": "ink", "line_opacity": "ink_opacity", "line_width": "width"}


class FieldPaint(ShaderPaint):
    """The numbers of a field in colours, where a colour goes: a heat map, a height, a spectrum.

        heat = P.Field(numbers, y=(0, 10), x=(0, 20))
        plate = P.Rectangle(width=8, height=4, fill_color=P.FieldPaint(heat, palette="magma"), fill_opacity=1)
        sheet = axes.plot_field(heat, palette="magma", lines=5)            # where the axes have its places
        world = P.WorldMap(ground=P.FieldPaint(warming, palette="coolwarm", color_range=(-3, 3)))

    The field fills the shape's box, x from left to right and y upwards, whatever the shape is; one of a single axis is a band of
    colours along it. `x=(a, b)` and `y=(a, b)` say which part of it does. On a map x and y are degrees of longitude and
    latitude, and it lies on the Earth. It is `field`, or one column of several, `gas["heat"]`; one that changes goes by its
    `field.time`.

    `palette`: a name ("lagoon", "viridis", "magma", "coolwarm", "grey"), a list of colours, or of (colour, value) pairs.
    `color_range=(least, most)`: the numbers that its first and its last colour stand for; left out, those that the field reaches.
    Between its places it goes as the field does (`P.Field`). `steps=8` makes so many colours of it, `lines=5` draws a line at every fifth of its units. A class (`smooth=False`) keeps its
    own places, each in one colour. A colour of the palette that lets light through does so here.

    `shown=field["there"]`: a column that is 1 where there is a number and 0 where there is none; what lies below is seen there, or the
    colour `missing`. Up to the edge of a gap the numbers go on straight from those beside it. A number that is there at one moment and not at the next goes out in its own colour. All but the field, the palette and `shown` can be set and animated: `paint.animate.set(color_range=(0, 5))`."""

    def __init__(self, field, *, palette=DEFAULT_PALETTE, color_range=None, steps: float = 0, lines: float = 0, shown=None, missing=None,
                 line_color="#ffffff", line_opacity: float = .5, line_width: float = 1.5, x=None, y=None, key: str | None = None):
        whole_field, column = _column(field, "FieldPaint(...)")
        names = whole_field._axes
        node = column.field
        if len(node.axes) > 2:
            raise ValueError(f"FieldPaint({field!r}): it has {len(node.axes)} axes, and a surface has two. Give a cut through it, read on a grid: "
                             "`P.Field(gas(*np.meshgrid(xs, ys), z0), y=(ys[0], ys[-1]), x=(xs[0], xs[-1]))`")
        if "z" in names:
            raise ValueError(f"FieldPaint({field!r}): its axes are {' and '.join(names)}, and on a surface they are x, from left to right, and y, upwards: name them so in the field")
        own = node.columns[column.index]
        if own.width != 1 or own.kind == "color":
            raise ValueError(f"FieldPaint({field!r}): it has {'colours' if own.kind == 'color' else f'{own.width} numbers'} at each place, and a palette takes one "
                             "number: give a field of one, a part of a velocity or its length, `P.Field(np.linalg.norm(v, axis=-1), ...)`")
        gaps = None if shown is None else _column(shown, "FieldPaint(shown=...)")[1]
        if gaps is not None and (gaps.field is not node or node.columns[gaps.index].width != 1):
            raise ValueError(f"FieldPaint(shown={shown!r}): a column of the same field with one number at each place, `shown=field[\"there\"]`, "
                             "from `P.Field(dict(heat=..., there=...), ...)`")
        stops, pairs = palette_stops(palette)
        if pairs and color_range is not None:
            raise ValueError("FieldPaint: a palette of (colour, value) pairs says itself what its colours stand for, so color_range= would say it twice")
        span = (stops[0][1], stops[-1][1]) if pairs else tuple(color_range) if color_range is not None else _reach(column, gaps)
        said = dict(x=x, y=y)
        if odd := [n for n in "xy" if n not in names and said[n] is not None]:
            raise ValueError(f"FieldPaint({odd[0]}=...): the field has no axis {odd[0]}")
        whole = {n: _ends(node.axes[names.index(n)]) if n in names else (0.0, 1.0) for n in "xy"}
        part = {n: self._two(n, whole[n] if said[n] is None else said[n]) for n in "xy"}
        grids = {"numbers": field, "shown": field if shown is None else shown}
        if gaps is not None and own.kind != "whole":
            whole_field = filled(whole_field, column, gaps)
            grids = {n: whole_field[n] for n in grids}
            column, gaps = (whole_field.node.column(n) for n in grids)
        for by in (4, 16):  # a class has no mean
            less = None if own.kind == "whole" else coarser(whole_field, column, gaps, by)
            grids[f"numbers{by}"] = grids["numbers"] if less is None else less["numbers"]
            grids[f"shown{by}"] = grids["shown"] if less is None else less["shown" if gaps is not None else "numbers"]
        self.__dict__.update(_on=(grids, column), _names=names)
        if len(names) == 1:
            part["upright"] = float(names == "y")
        super().__init__(_FILE, f"FieldColours{len(node.axes)}", key=key, values={
            **grids, "palette": _row(stops), "s": ShaderSampler(),
            "span": self._two("color_range", span), "steps": steps, "lines": lines, "ink": _with_opacity(line_color), "ink_opacity": line_opacity, "width": self._width(line_width),
            "holes": float(gaps is not None), "missing": _with_opacity(missing), "nearest": float(own.kind == "whole"),
            "grain": _grain(_numbers(column, gaps)),
            "end": tuple(float(a.past == "edge") for a in (*node.axes, node.axes[0])[:2]), **part})

    file = _FILE

    def node_of(self):
        """The field's record."""
        return self._on[1].field

    def reaches(self) -> tuple:
        """The part of the field that it shows at this line of the script, along x and along y; None along an axis that it hasn't."""
        ends = at_script([v for n in "xy" for v in self.value(n)])
        if ends is None:
            raise ValueError("FieldPaint: x= and y= move here by what only the build knows, and are to be numbers")
        return tuple(tuple(map(float, e)) if n in self._names else None for n, e in zip("xy", (ends[:2], ends[2:])))

    def with_view(self, file: Path, type_name: str, view: dict) -> ShaderPaint:
        """The same numbers and colours by another shader of ours, which finds a pixel's place on the grid by `view`, or with other
        values in it; it follows this one."""
        own = {n: self.value(n) for n in self.fields if n not in ("upright", "end") or type_name != "EarthNumbers"}
        return ShaderPaint(file, type_name, values={**own, **self._on[0], "palette": self.node.textures["palette"],
                                                    "s": ShaderSampler(), **view})

    @staticmethod
    def _two(name: str, v) -> tuple:
        v = tuple(v)
        if len(v) != 2:
            raise ValueError(f"FieldPaint({name}={v!r}): two numbers, the first and the last")
        if not any(isinstance(n, Expr) for n in v):
            v = tuple(map(float, v))
            if not np.isfinite(v).all():
                raise ValueError(f"FieldPaint({name}={v!r}): two finite numbers")
            if v[0] == v[1]:
                v = v[0] - .5, v[1] + .5
        return v

    @staticmethod
    def _width(v):
        return v / 100  # as a stroke's

    def value(self, name: str):
        """What it was given under `name`, as it is at each instant (`_Shader.value`)."""
        return super().value("span" if name == "color_range" else name)

    @property
    def color_range(self):
        """What its first and its last colour stand for, at each instant."""
        return self.value("span")

    def copy(self):
        """One with values of its own that shows the same field."""
        new = super().copy()
        new.__dict__["_on"] = self._on
        return new

    def _set_field(self, name: str, value) -> None:
        if name in ("x", "y") and name not in self._names:
            raise ValueError(f"set({name}=...): the field has no axis {name}")
        if name in ("color_range", "x", "y"):
            value = self._two(name, value)
        elif name == "line_width":
            value = self._width(value)
        elif name in ("missing", "line_color"):
            value = _with_opacity(value)
        elif name in ("palette", "shown", "field"):
            raise ValueError(f"set({name}=...): it holds for the whole film; fade in another paint over it, on a copy of the shape")
        super()._set_field(_SAID.get(name, name), value)


def _column(field, what: str) -> tuple[Field, FieldColumn]:
    """The field and the record's column."""
    got = for_shader(field, what)
    if got is None:
        raise TypeError(f"{what}: a `P.Field`, or a column of one, `field[\"heat\"]`, not {type(field).__name__}. An array becomes one by "
                        "saying where it lies: `P.Field(numbers, y=(first, last), x=(first, last))`")
    return got


def _with_opacity(c) -> tuple:
    if c is None:
        return 0.0, 0.0, 0.0, 0.0
    return tuple(float(v) for v in color(c).to_rgba())


def _ends(axis) -> tuple:
    """From its first place to its last, from the lesser to the greater; one that goes round all the way."""
    ends = axis.first, axis.first + axis.step * (axis.count if axis.past == "repeat" else axis.count - 1)
    return min(ends), max(ends)


def _numbers(column: FieldColumn, gaps: FieldColumn | None) -> list[np.ndarray]:
    """Its numbers that are shown, of all moments, as they are kept."""
    def all_of(c):
        own = c.field.columns[c.index]
        return [own.values] if own.values is not None else [s.values[c.name] for s in c.field.samples]

    values = [np.asarray(v).ravel() for v in all_of(column)]
    if gaps is not None:
        there = [np.asarray(v).ravel() > 0 for v in all_of(gaps)]
        if len(there) == len(values):
            values = [v[t] for v, t in zip(values, there)]
        elif len(there) == 1:
            values = [v.reshape(-1, len(there[0]))[:, there[0]].ravel() for v in values]
    values = [v for v in values if len(v)]
    if not values:
        raise ValueError("FieldPaint: there is no number that is shown")
    return values


def _reach(column: FieldColumn, gaps: FieldColumn | None) -> tuple:
    """The least and the greatest of its numbers, over all moments."""
    values = _numbers(column, gaps)
    return min(float(v.min()) for v in values), max(float(v.max()) for v in values)


def _grain(values: list[np.ndarray]) -> float:
    """The step from the greatest of them to the next number that a shader's texture can hold, 16 bits where they are kept so and
    else 32: flat ground that was worked out is uneven by about that. None of whole numbers that it holds exactly."""
    kind, most = np.float16 if values[0].dtype == np.float16 else np.float32, max(float(np.abs(v).max()) for v in values)
    if most <= 2.0 ** (np.finfo(kind).nmant + 1) and all((v[:4096] == np.round(v[:4096])).all() and (v == np.round(v)).all() for v in values):
        return 0.0
    return float(np.spacing(kind(most)))


def _row(stops) -> np.ndarray:
    first, last = stops[0][1], stops[-1][1]
    shades = [mixed(first + (last - first) * i / 1023, stops) for i in range(1024)]
    through = np.interp(np.linspace(first, last, 1024), [p for _, p in stops], [getattr(c, "_alpha", 1.0) for c, _ in stops])
    return np.array([[[*(round(255 * v) for v in c), round(255 * float(a))] for c, a in zip(shades, through)]], np.uint8)


__all__ = ["FieldPaint"]

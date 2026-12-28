"""A table of rows, many of one kind under one record (package.fbs Table), as a node: its columns are arrays with a value a
row, samples along time, or formulas of the row, and it draws nothing. What a row is, a copy, a glyph, the edge of a
network, whoever reads it says: here `Copies`, whose rows are copies, and `Lines`, whose rows are the points of lines in
space. The engine checks what the arrays hold (TABLE_INVALID); here only shapes are checked."""

from __future__ import annotations

import math
from collections.abc import Mapping, Sequence
from dataclasses import dataclass, replace

import numpy as np

from palladion import expr as X
from palladion.expr import Expr, Op, Type, lift
from palladion.ir import schema_fb as fb

from .nodes import CAPS, LightColor, Node, Prop, Tracker

P = fb.PropertyId
KINDS = {"number": fb.ColumnKind.Number, "place": fb.ColumnKind.Place, "turn": fb.ColumnKind.Turn, "color": fb.ColumnKind.Color,
         "light": fb.ColumnKind.Light, "whole": fb.ColumnKind.Whole}
made = False  # whether this process has made a Table: until then no expression has a Column leaf to look for
ROW, NUMBER = 0xFFFFFFFE, 0xFFFFFFFF  # in place of a component: the row itself, the author's number of it


@dataclass(frozen=True, eq=False)
class Column:
    """A value of each row: `values`, rows by width; `formula`, an expression a component; or, with neither, of the samples.
    `rate`: the sampled column of its change per second. `maker`: the Shader node whose texture it is, its numbers held from
    `least` to `greatest`, one a component."""

    name: str
    kind: str
    width: int
    values: np.ndarray | None = None
    formula: tuple[Expr, ...] | None = None
    rate: str | None = None
    maker: Node | None = None
    least: tuple[float, ...] | None = None
    greatest: tuple[float, ...] | None = None


@dataclass(frozen=True, eq=False)
class Samples:
    """`count` samples one after another with the same rows: `rows`, those that are there (None: all), and by sampled column
    `values`, count by rows by width."""

    count: int
    rows: np.ndarray | None
    values: Mapping[str, np.ndarray]


@dataclass(frozen=True)
class ColumnTarget:
    """What a Column leaf reads (package.fbs ColumnRead), the table by identity; or a Field or ScaleColor leaf of its node."""

    table: Table
    column: int
    component: int

    def __eq__(self, other) -> bool:
        return (isinstance(other, ColumnTarget) and other.table is self.table and
                (other.column, other.component) == (self.column, self.component))

    def __hash__(self) -> int:
        return hash((id(self.table), self.column, self.component))

    def __repr__(self) -> str:
        what = {ROW: "the row", NUMBER: "the row's number"}.get(self.component)
        return f"{self.table.type_name}.{what or f'{self.table.columns[self.column].name}[{self.component}]'}"


def _frozen(values, width: int | None, what: str) -> np.ndarray:
    """The numbers of a column, a row each, in 16 or 32 bits where those hold the author's: a copy that nobody changes."""
    a = np.asarray(values)
    if a.dtype.kind not in "biuf":
        raise TypeError(f"{what} holds {a.dtype}, not numbers")
    a = np.array(a, dtype=np.float16 if a.dtype in (np.float16, np.uint8, np.int8, np.bool_) else
                 np.float32 if a.dtype in (np.float32, np.uint16, np.int16) else np.float64, order="C")
    if a.ndim == 1 and width in (None, 1):
        a = a.reshape(-1, 1)
    if a.ndim != 2 or (width is not None and a.shape[1] != width):
        raise ValueError(f"{what} is rows by {width or 'width'} numbers, not {np.shape(values)}")
    a.setflags(write=False)
    return a


def _rows(values, what: str) -> np.ndarray:
    a = np.array(values)
    if a.ndim != 1 or (a.size and (a.dtype.kind not in "iu" or a.min() < 0 or a.max() >= 1 << 32)):
        raise ValueError(f"{what} are whole numbers from 0, in one list")
    a = a.astype(np.uint32)
    a.setflags(write=False)
    return a


class Table(Tracker):
    """`rows` rows, all that there ever are. `numbers`: the author's own number of each. `step`: flicks from one sample to the
    next. `time`: seconds along the samples, a number or an expression; None, the scene's time. It is the node's `value`, as a
    tracker's, which may be animated and read."""

    KIND = fb.NodeKind.Table
    READS = True
    begins = None  # its formulas' values as the scene starts, where who made it has them (`flow/start.py`)
    value = Prop(fb.PropertyId.SampleTime, 1)  # seconds along the samples

    def __init__(self, rows: int, *, numbers=None, step: int = 0, time=None, **kw):
        global made
        made = True
        super().__init__(**kw)
        self.rows, self.step = int(rows), int(step)
        self.numbers = None if numbers is None else _rows(numbers, "a table's numbers")
        self.columns: tuple[Column, ...] = ()
        self.samples: tuple[Samples, ...] = ()
        if step:
            self.value = X.time() if time is None else time

    def constant(self, name: str, values, kind: str = "number") -> Column:
        """A column that never changes: an array with a row each."""
        values = _frozen(values, None, f"column {name!r}")
        if len(values) != self.rows:
            raise ValueError(f"column {name!r} has {len(values)} rows, and the table {self.rows}")
        return self._with(Column(name, kind, values.shape[1], values=values))

    def sampled(self, name: str, width: int = 1, kind: str = "number", rate: str | None = None) -> Column:
        """A column whose values `sample` gives."""
        return self._with(Column(name, kind, int(width), rate=rate))

    def formula(self, name: str, value, kind: str = "number") -> Column:
        """A column worked out at each instant: an expression, or one a component, of `row()`, `number()`, time, what other
        nodes are, and columns (`cell`)."""
        exprs = tuple(lift(v) for v in (value if isinstance(value, (tuple, list, np.ndarray)) else (value,)))
        return self._with(Column(name, kind, len(exprs), formula=exprs))

    def _with(self, c: Column) -> Column:
        if c.kind not in KINDS:
            raise ValueError(f"a column's kind is one of {', '.join(KINDS)}, not {c.kind!r}")
        if c.values is None and c.formula is None and c.maker is None and self.samples:
            raise ValueError(f"column {c.name!r} is sampled and the table has samples already: name the columns first")
        self.columns = (*self.columns, c)
        return c

    def sample(self, values: Mapping[str, Sequence], *, rows=None, count: int = 1) -> None:
        """The next `count` samples of every sampled column, by name: count by rows by width, or without the count where it is
        1. `rows`: those that are there, ascending; None: all."""
        rows = None if rows is None else _rows(rows, "the rows of a sample")
        there = self.rows if rows is None else len(rows)
        wanted = [c for c in self.columns if c.values is None and c.formula is None and c.maker is None]
        if sorted(values) != sorted(c.name for c in wanted):
            raise ValueError(f"a sample has a value for each sampled column ({', '.join(c.name for c in wanted) or 'none'}), "
                             f"not {', '.join(values) or 'none'}")
        got = {}
        for c in wanted:
            a = np.asarray(values[c.name])
            if a.size != count * there * c.width:
                raise ValueError(f"column {c.name!r} has {a.shape} numbers for {count} samples of {there} rows, {c.width} wide")
            got[c.name] = _frozen(a.reshape(count * there, c.width), c.width, f"column {c.name!r}")
        self.samples = (*self.samples, Samples(int(count), rows, got))

    @staticmethod
    def row() -> Expr:
        """In a formula: the row, from 0."""
        return X.param(0)

    @staticmethod
    def number() -> Expr:
        """In a formula: the author's number of the row."""
        return X.param(1)

    def cell(self, name: str | int, component: int = 0, *, row=None) -> Expr:
        """A value of the table: of the row that is worked out, in a formula of this table, or of the row nearest to `row`. In
        place of a column's name, ROW is the row itself and NUMBER the author's number of it."""
        if isinstance(name, int):
            target = ColumnTarget(self, 0, name)
        else:
            at = next((i for i, c in enumerate(self.columns) if c.name == name), None)
            if at is None:
                raise ValueError(f"the table has no column {name!r}: it has {', '.join(c.name for c in self.columns) or 'none'}")
            target = ColumnTarget(self, at, int(component))
        return Expr(Op.Column, Type.F64, () if row is None else (X.lift(row),), 0.0, 0, target)

    def expressions(self) -> list[Expr]:
        """Every expression of its columns."""
        return [e for c in self.columns if c.formula for e in c.formula]

    def with_formulas(self, formulas) -> tuple[Column, ...]:
        """Its columns with these formulas, one a column, None where it has none."""
        return tuple(c if f is c.formula else replace(c, formula=f) for c, f in zip(self.columns, formulas, strict=True))

    def taken_over(self, first: Table, column: int) -> int:
        """Where this copy of `first` has that column of it. One that came to `first` since (`SampledField.sums`: a play keeps a
        table as it was then, and a copy is made of that) it takes over, with its numbers."""
        if column >= len(first.columns):  # of a table without any: the row itself
            return column
        c = first.columns[column]
        if all(x.name != c.name for x in self.columns):
            self.columns = (*self.columns, c)
            self.samples = tuple(replace(x, values={**x.values, c.name: y.values[c.name]}) if c.name in y.values else x
                                 for x, y in zip(self.samples, first.samples, strict=True))
        return next(i for i, x in enumerate(self.columns) if x.name == c.name)

    def copied(self, made: Mapping[int, Node]) -> None:
        """Of a copy: what its formulas read of a table that was copied with it (`made`, by the id of what it is a copy of) is
        of that table's copy."""
        def moved(f):
            new = f and of_copies(f, made)
            return f if not f or all(a is b for a, b in zip(new, f, strict=True)) else new

        self.columns = self.with_formulas([moved(c.formula) for c in self.columns])

    def reading(self, leaf) -> Table:
        """This table, or where `leaf` (as of `expr.replace_leaves`) has another for what its formulas read or where it stands along
        its samples, a copy that reads that."""
        def told(t: Table) -> list[Expr]:
            return [*t.expressions(), *(v for v in (t.base("value"),) if isinstance(v, Expr))]

        if all(a is b for a, b in zip(told(self), X.replace_leaves(told(self), leaf), strict=True)):
            return self
        new = self.copy()  # whose formulas read its own columns
        now = {id(a): b for a, b in zip(told(new), X.replace_leaves(told(new), leaf), strict=True)}
        new.columns = new.with_formulas([c.formula and tuple(now[id(e)] for e in c.formula) for c in new.columns])
        new.value = now.get(id(new.base("value")), new.base("value"))
        return new


class Copies(Node):
    """What its children draw, once for each row of `table` that is there (package.fbs Copies). `place`, `turn`, `size`,
    `shown` and `which`: the names of the table's columns that say where a copy stands, how it is turned, how large it is,
    whether it is there and which child it is; None, no column does. A surface below it may have a base_color, metalness,
    roughness and emission of the copy's row (`table.cell(name)`)."""

    KIND = fb.NodeKind.Copies
    NAMES = ("table",)
    COLUMNS = ("place", "turn", "size", "shown", "which")

    def __init__(self, table: Table, *children: Node, place: str | None = None, turn: str | None = None, size: str | None = None,
                 shown: str | None = None, which: str | None = None, **kw):
        super().__init__(*children, **kw)
        self.table = table
        self.by = dict(zip(self.COLUMNS, (place, turn, size, shown, which), strict=True))


LINE_WIDTHS = {"frame": fb.LineWidth.Frame, "space": fb.LineWidth.Space}
LINE_GLOWS = {None: fb.LineGlow.None_, "own": fb.LineGlow.Own, "stated": fb.LineGlow.Stated, "alone": fb.LineGlow.Alone}


class Lines(Node):
    """Lines in a 3D scene, and points of light (package.fbs Lines): so thin that they have a width and a colour and no other
    shape. Each row of `table` is a point, and rows that follow one another are joined by straight pieces. A curve by
    formula is a table with a formula of the row for its place, points a constant column, a simulation a sampled one; ten
    thousand arcs are one table and one node. Where two pieces cross, the one whose middle is nearer lies over the other,
    so a long straight line that others pass behind and before takes several rows.

    It is one of two things, by its `domain`:

    - `domain="display"`: a drawing. `stroke_color` (encoded, as every 2D colour) times `stroke_opacity` is what is shown, and
      no lamp, look or haze changes it.
    - any other: light of its own, `emission`, linear and in a lit scene a luminance, so that values beyond 1 are brighter
      than white paper; none until it is stated, and it is black then. The scene's look develops it. The scene's lamps don't
      light it yet: those light `Strands`.

    Solids hide either. Of both, set on the node and animated as any node's:

    - `stroke_width`, in units of the frame unless `width_in` says otherwise, and multiplied by the `stroke_scale` of the node and
      of all above it. A line narrower than a pixel is drawn a pixel wide and as much fainter.
    - `opacity`.
    - `trim_start` and `trim_end`, from 0 to 1: the share of every line that is there.
    - `motion_blur`, from 1, as filmed, to 0, sharp: the share of the shutter, about its middle, that it is seen for. It sends as
      much light either way.
    - `glow_size`, in the units of stroke_width, `glow_strength` and `glow_color`: of its `glow`, below.

    The columns, by their names in the table. Only `place` has to be there; None for any other: no column says it.

    - `place`: where a row's point is, a "place" column 3 wide, in this node's space.
    - `line`: which line it belongs to, a "whole" column. Rows that follow one another and have the same number are one line.
      None: all rows are one. A row that is not there, by the table's samples or by `shown`, parts its line in two.
    - `shown`: at 0 the row is not there, a "number" or a "whole".
    - `width`: a "number" that multiplies stroke_width at that point; between two points it runs evenly.
    - `color`: a "color" (encoded) or a "light" (linear), 3 or 4 wide, that multiplies stroke_color or emission in linear light; the
      fourth is an opacity. Between two points it runs as its kind mixes two samples.
    - `light`: a "number" that multiplies emission; not of a drawing.
    - `start`, `end`: "number"s read at each line's first row, in place of trim_start and trim_end: lines that grow one after
      another.
    - `along`: how far along its line a point is, a "number" from 0 at the line's first row to 1 at its last, never falling: what
      trim_start, trim_end, start and end are counted in. None: by the rows, evenly, so that a curve whose rows lie unevenly
      grows unevenly. Give the share of the length wherever it is known.

    What holds for all of it, and does not change:

    - `dots`: no row is joined to another: stars, sparks. stroke_width is then how large each is.
    - `closed`: the last row of each line is joined to its first, where none of its rows is missing. Not with `dots`.
    - `width_in`: "frame", as wide on the screen wherever it stands and however it or a copy is scaled; "space", a round
      thread of that thickness in this node's own units, thinner farther away.
    - `cap`: how the ends look, "round", "butt" or "square".
    - `covers`: whether it hides what is behind it, by its opacity. False: it adds its light to that; a drawing then adds as the
      blend mode "screen" does.
    - `most_smear`: how far motion may smear it across itself, in its own widths, its light staying the same; 0: as far as it
      goes. A drawing that must stay readable while it moves takes about 3.
    - `glow`: light round it in the picture, as `P.Glow` is round what is drawn in 2D: "own", each row's in the line's own colour, light and
      opacity; "alone", the same with nothing of the line itself; or "stated", all of it in `glow_color`, which is said as the line's own is:
      encoded of a drawing, else linear, a light. None: it has none.
    - `casts_shadows`: refused by the build for now, as nothing draws it yet.

    A `Copies` may hold one, and copies the lines whole for each of its own rows. The build refuses, by LINES_INVALID, a column of
    another kind or width than it is said to be here, and more than 2 ** 20 rows, those of all copies counted; a frame that has
    more than that of all its lines together, or 2 ** 24 over all its shutter steps, is refused as it is drawn."""

    KIND = fb.NodeKind.Lines
    NAMES = ("table",)
    COLUMNS = ("place", "line", "width", "color", "light", "shown", "start", "end", "along", "ground")
    strand, scale_tilt = 0, 0.035  # what `Strands` has
    stroke_color = Prop(P.StrokeColor, 3)
    stroke_opacity = Prop(P.StrokeOpacity, 1)
    stroke_width = Prop(P.StrokeWidth, 1)
    emission = LightColor(P.Emission, 3)
    trim_start = Prop(P.TrimStart, 1)
    trim_end = Prop(P.TrimEnd, 1)
    motion_blur = Prop(P.MotionBlur, 1)
    glow_color = Prop(P.GlowColor, 3)
    glow_size = Prop(P.GlowSize, 1)
    glow_strength = Prop(P.GlowStrength, 1)

    def __init__(self, table: Table, *children: Node, place: str, line: str | None = None, width: str | None = None,
                 color: str | None = None, light: str | None = None, shown: str | None = None, start: str | None = None,
                 end: str | None = None, along: str | None = None, dots: bool = False, closed: bool = False,
                 width_in: str = "frame", cap: str = "round", covers: bool = True, casts_shadows: bool = False,
                 most_smear: float = 0.0, glow: str | None = None, ground: str | None = None, **kw):
        for what, stated, known in (("width_in", width_in, LINE_WIDTHS), ("cap", cap, CAPS), ("glow", glow, LINE_GLOWS)):
            if stated not in known:
                raise ValueError(f"Lines({what}={stated!r}): it is one of {', '.join(map(repr, known))}")
        if closed and dots:
            raise ValueError("Lines(closed=True, dots=True): dots are joined to nothing, so there is no line to close")
        if isinstance(most_smear, Expr) or not math.isfinite(most_smear) or most_smear < 0:
            raise ValueError(f"Lines(most_smear={most_smear!r}): a finite number of its own widths, 0 for no limit")
        super().__init__(*children, **kw)
        self.table = table
        self.by = dict(zip(self.COLUMNS, (place, line, width, color, light, shown, start, end, along, ground), strict=True))
        self.dots, self.closed, self.covers, self.casts_shadows = bool(dots), bool(closed), bool(covers), bool(casts_shadows)
        self.width_in, self.cap, self.most_smear, self.glow = LINE_WIDTHS[width_in], CAPS[cap], float(most_smear), LINE_GLOWS[glow]


class Strands(Lines):
    """A body of strands that the scene's light goes round and through: hair, fur, fibres (package.fbs Lines.strand). Its table holds
    one after the other, `strand` rows each, from the root of each to its tip; they are the lines, so there is no column for
    which row is of which.

    They come in no order: the first part of them has to be an even thinning of all, for a picture draws only so many, from the
    first on, as it can show, each wider by as much.

    `base_color` (linear), times each row's `color`, `roughness` and `specular` are what a `Surface`'s are, and so is their light:
    they have none of their own. `stroke_width` is how thick each is across, in this node's own units, times each row's `width`.
    `opacity` and `motion_blur` are what a `Lines`' are. Not drawn yet: strands of which a part shows (`shown`, `start`, `end`,
    `trim_start`, `trim_end`), copies of them, and a `most_smear`.

    - `scale_tilt`: by how much their glints lean from the mirrored way towards the root, in radians, as a hair's scales tilt.
    - `ground`: a "place" column 3 wide, read at each strand's first row: the way out of what it grows from, as long as that is deep
      there; what is solid to the light under them. Longer than a twentieth of the whole body is as good as endless. None: they
      grow from nothing.
    - `color`: a "color" or a "light", 3 wide.
    - `width`, `along`: as a `Lines`'.

    The build refuses, by LINES_INVALID, a table whose rows are no whole number of strands, and more than 2 ** 22 rows, those of all
    copies counted."""

    base_color = Prop(P.BaseColor, 3)
    roughness = Prop(P.Roughness, 1)
    specular = Prop(P.Specular, 1)
    shader = clear = color_by = color_scale = None  # what a surface may have in place of its base_color
    maps = ()

    def __init__(self, table: Table, *children: Node, strand: int, place: str, width: str | None = None, color: str | None = None,
                 ground: str | None = None, shown: str | None = None, start: str | None = None, end: str | None = None,
                 along: str | None = None, scale_tilt: float = 0.035, casts_shadows: bool = True, most_smear: float = 0.0, **kw):
        if isinstance(strand, bool) or not isinstance(strand, (int, np.integer)) or strand < 2:
            raise ValueError(f"Strands(strand={strand!r}): how many rows each has from its root to its tip, a whole number from 2")
        if isinstance(scale_tilt, Expr) or not abs(scale_tilt) < math.pi / 2:
            raise ValueError(f"Strands(scale_tilt={scale_tilt!r}): an angle in radians, less than a quarter turn")
        super().__init__(table, *children, place=place, width=width, color=color, shown=shown, start=start, end=end, along=along,
                         width_in="space", casts_shadows=casts_shadows, most_smear=most_smear, ground=ground, **kw)
        self.strand, self.scale_tilt = int(strand), float(scale_tilt)


def of_copies(exprs, made: Mapping[int, Node]) -> tuple[Expr, ...]:
    """`exprs` with every read of a table, a field or a scale that was copied (`made`, by the id of what each is a copy of) of its copy."""
    done: dict[int, Expr] = {}
    stack = [(e, False) for e in exprs]
    while stack:
        e, ready = stack.pop()
        if id(e) in done:
            continue
        if not ready:
            stack.append((e, True))
            stack.extend((a, False) for a in e.args)
            continue
        args, owner = tuple(done[id(a)] for a in e.args), e.owner
        if e.op in (Op.Column, Op.Field, Op.ScaleColor) and (new := made.get(id(owner.table))) is not None:
            owner = replace(owner, table=new, column=owner.column if e.op == Op.ScaleColor else new.taken_over(owner.table, owner.column))
        same = owner is e.owner and all(a is b for a, b in zip(args, e.args, strict=True))
        done[id(e)] = e if same else Expr(e.op, e.type, args, e.value, e.index, owner)
    return tuple(done[id(e)] for e in exprs)


def may_read(e: Expr) -> bool:
    """Whether a table's or a field's leaf may stand at `e` or under it. A read of a field that stands still has no time in it,
    and where a loop goes through its places, nothing that tells."""
    return e.has_time or made and bool(e.args)


def tables_in(exprs) -> list[Table]:
    """The tables and the fields that the distinct leaves under `exprs` read, and the scales whose colours are read there."""
    seen, stack, out = set(), list(exprs), []
    while stack:
        e = stack.pop()
        if id(e) not in seen and may_read(e):
            seen.add(id(e))
            if e.op in (Op.Column, Op.Field, Op.ScaleColor):
                out.append(e.owner.table)
            stack.extend(e.args)
    return out


def worked_out(exprs, tables=()) -> tuple[list[Table], list[Expr]]:
    """What `exprs`, or copies by `tables`, have rows of: the tables, and the formulas of their columns, which are worked out
    where they are read, at the reader's time."""
    met: dict[int, Table] = {}
    formulas: list[Expr] = []
    todo = [*tables, *tables_in(exprs)]
    while todo:
        t = todo.pop()
        if id(t) not in met:
            met[id(t)] = t
            formulas += (own := t.expressions())
            todo += tables_in(own)
    return list(met.values()), formulas


def _write_columns(b, n: Copies | Lines, adds) -> None:
    """The columns that `n` names, each by its place in the table and the function of `adds` for it."""
    names = [c.name for c in n.table.columns]
    if missing := [name for name in n.by.values() if name is not None and name not in names]:
        raise ValueError(f"the table has no column {missing[0]!r}: it has {', '.join(names) or 'none'}")
    for add, name in zip(adds, n.by.values(), strict=True):
        if name is not None:
            add(b, names.index(name))


def _write_copies(emitter, n: Copies) -> tuple[int, int]:
    b = emitter.b
    fb.CopiesStart(b)
    fb.CopiesAddTable(b, emitter.node_index[id(n.table)])
    _write_columns(b, n, (fb.CopiesAddPlace, fb.CopiesAddTurn, fb.CopiesAddSize, fb.CopiesAddShown, fb.CopiesAddWhich))
    return n.KIND, fb.CopiesEnd(b)


def _write_lines(emitter, n: Lines) -> tuple[int, int]:
    b = emitter.b
    fb.LinesStart(b)
    fb.LinesAddTable(b, emitter.node_index[id(n.table)])
    _write_columns(b, n, (fb.LinesAddPlace, fb.LinesAddLine, fb.LinesAddWidth, fb.LinesAddColor, fb.LinesAddLight, fb.LinesAddShown,
                          fb.LinesAddStart, fb.LinesAddEnd, fb.LinesAddAlong, fb.LinesAddGround))
    # Each only where it is not what the schema says anyway: the builder stores defaults.
    for add, value, usual in ((fb.LinesAddDots, n.dots, False), (fb.LinesAddClosed, n.closed, False),
                              (fb.LinesAddWidthIn, n.width_in, fb.LineWidth.Frame), (fb.LinesAddCap, n.cap, fb.LineCap.Round),
                              (fb.LinesAddCovers, n.covers, True), (fb.LinesAddCastsShadows, n.casts_shadows, False),
                              (fb.LinesAddMostSmear, n.most_smear, 0.0), (fb.LinesAddGlow, n.glow, fb.LineGlow.None_),
                              (fb.LinesAddStrand, n.strand, 0), (fb.LinesAddScaleTilt, n.scale_tilt, 0.035)):
        if value != usual:
            add(b, value)
    return n.KIND, fb.LinesEnd(b)


def _row_list(emitter, a: np.ndarray) -> int:
    return emitter.resource(emitter._flat_resource(fb.RowListStart, [(fb.RowListAddRows, a)], fb.RowListEnd))


def columns_and_samples(emitter, n: Table) -> tuple[list, list]:
    """What a Table and a SampledField write of their columns and samples."""
    b = emitter.b
    names = [c.name for c in n.columns]

    def data(a: np.ndarray) -> int:
        add = {np.dtype(np.float16): fb.ColumnDataAddHalves, np.dtype(np.float32): fb.ColumnDataAddSingles}.get(a.dtype, fb.ColumnDataAddDoubles)
        a = a.view(np.uint16) if a.dtype == np.float16 else a
        return emitter.resource(emitter._flat_resource(fb.ColumnDataStart, [(add, a.reshape(-1))], fb.ColumnDataEnd))

    columns = []
    for c in n.columns:
        if c.rate is not None and c.rate not in names:
            raise ValueError(f"column {c.name!r} has the rate {c.rate!r}, and the table no such column")
        name = emitter.string(c.name)
        formula = None if c.formula is None else emitter.expr_ref(c.formula)
        values = None if c.values is None else data(c.values)
        between = None if c.maker is None else [b.CreateNumpyVector(np.asarray(v, np.float64)) for v in (c.least, c.greatest)]
        fb.ColumnStart(b)
        fb.ColumnAddName(b, name)
        fb.ColumnAddKind(b, KINDS[c.kind])
        fb.ColumnAddWidth(b, c.width)
        fb.ColumnAddSource(b, fb.ColumnSource.Made if c.maker is not None else fb.ColumnSource.Constant if values is not None else
                           fb.ColumnSource.Sampled if formula is None else fb.ColumnSource.Formula)
        if values is not None:
            fb.ColumnAddData(b, fb.CreateResourceRef(b, values))
        if formula is not None:
            fb.ColumnAddFormula(b, formula)
        if c.maker is not None:
            fb.ColumnAddMaker(b, emitter.node_index[id(c.maker)])
            fb.ColumnAddLeast(b, between[0])
            fb.ColumnAddGreatest(b, between[1])
        if c.rate is not None:
            fb.ColumnAddRate(b, names.index(c.rate))
        columns.append(fb.ColumnEnd(b))
    samples = []
    for s in n.samples:
        there = None if s.rows is None else _row_list(emitter, s.rows)
        held = [data(s.values[c.name]) for c in n.columns if c.name in s.values]
        fb.TableSamplesStartValuesVector(b, len(held))
        for r in reversed(held):
            fb.CreateResourceRef(b, r)
        values = b.EndVector()
        fb.TableSamplesStart(b)
        if there is not None:
            fb.TableSamplesAddRows(b, fb.CreateResourceRef(b, there))
        fb.TableSamplesAddValues(b, values)
        fb.TableSamplesAddCount(b, s.count)
        samples.append(fb.TableSamplesEnd(b))
    return columns, samples


def refuse_drawn(n: Table, what: str) -> None:
    """Refuses a table or a field (`what` it is, and what to move in its place) that is moved, turned or faded as an object that
    draws: nothing of it would be seen, without a word."""
    from palladion.core.scene import SceneInvalid

    clip = next((c for c in n._clips if c.prop is not Table.value), None)
    stated = next((name for name in n.stated_properties() if name not in ("value", "visible")), None)
    if clip is not None or stated is not None:
        raise SceneInvalid(f"{n.type_name} has no {clip.prop.name if clip is not None else stated}: {what}",
                           clip.site if clip is not None else n.site)


def write(emitter, n: Table | Copies | Lines) -> tuple[int, int]:
    """The kind of a Table, of a Copies or of a Lines, by the scene's emitter."""
    if isinstance(n, Copies):
        return _write_copies(emitter, n)
    if isinstance(n, Lines):
        return _write_lines(emitter, n)
    refuse_drawn(n, "rows draw nothing by themselves. What stands by them, `P.Copies(thing, rows)`, is what moves and fades as one")
    b = emitter.b
    columns, samples = columns_and_samples(emitter, n)
    columns = emitter.vector(fb.TableStartColumnsVector, columns)
    samples = emitter.vector(fb.TableStartSamplesVector, samples)
    numbers = None if n.numbers is None else _row_list(emitter, n.numbers)
    fb.TableStart(b)
    fb.TableAddRows(b, n.rows)
    if numbers is not None:
        fb.TableAddNumbers(b, fb.CreateResourceRef(b, numbers))
    fb.TableAddColumns(b, columns)
    fb.TableAddSamples(b, samples)
    fb.TableAddSampleStep(b, n.step)
    return n.KIND, fb.TableEnd(b)

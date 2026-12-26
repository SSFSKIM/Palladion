"""A table of rows, many of one kind under one record (package.fbs Table), as a node: its columns are arrays with a value a
row, samples along time, or formulas of the row, and it draws nothing. What a row is, a copy, a glyph, the edge of a
network, whoever reads it says. The engine checks what the arrays hold (TABLE_INVALID); here only shapes are checked."""

from __future__ import annotations

from collections.abc import Mapping, Sequence
from dataclasses import dataclass, replace

import numpy as np

from palladion import expr as X
from palladion.expr import Expr, Op, Type, lift
from palladion.ir import schema_fb as fb

from .nodes import Node, Prop, Tracker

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
    """What a Column leaf reads (package.fbs ColumnRead), the table by identity."""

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


def of_copies(exprs, made: Mapping[int, Node]) -> tuple[Expr, ...]:
    """`exprs` with every read of a table or a field that was copied (`made`, by the id of what each is a copy of) of its copy."""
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
        if e.op in (Op.Column, Op.Field) and (new := made.get(id(owner.table))) is not None:
            owner = replace(owner, table=new, column=new.taken_over(owner.table, owner.column))
        same = owner is e.owner and all(a is b for a, b in zip(args, e.args, strict=True))
        done[id(e)] = e if same else Expr(e.op, e.type, args, e.value, e.index, owner)
    return tuple(done[id(e)] for e in exprs)


def may_read(e: Expr) -> bool:
    """Whether a table's or a field's leaf may stand at `e` or under it. A read of a field that stands still has no time in it,
    and where a loop goes through its places, nothing that tells."""
    return e.has_time or made and bool(e.args)


def tables_in(exprs) -> list[Table]:
    """The tables and the fields that the distinct leaves under `exprs` read."""
    seen, stack, out = set(), list(exprs), []
    while stack:
        e = stack.pop()
        if id(e) not in seen and may_read(e):
            seen.add(id(e))
            if e.op in (Op.Column, Op.Field):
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


def _write_copies(emitter, n: Copies) -> tuple[int, int]:
    names = [c.name for c in n.table.columns]
    if missing := [name for name in n.by.values() if name is not None and name not in names]:
        raise ValueError(f"the table has no column {missing[0]!r}: it has {', '.join(names) or 'none'}")
    b = emitter.b
    fb.CopiesStart(b)
    fb.CopiesAddTable(b, emitter.node_index[id(n.table)])
    for add, name in zip((fb.CopiesAddPlace, fb.CopiesAddTurn, fb.CopiesAddSize, fb.CopiesAddShown, fb.CopiesAddWhich), n.by.values(), strict=True):
        if name is not None:
            add(b, names.index(name))
    return n.KIND, fb.CopiesEnd(b)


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


def write(emitter, n: Table | Copies) -> tuple[int, int]:
    """The kind of a Table or of a Copies, by the scene's emitter."""
    if isinstance(n, Copies):
        return _write_copies(emitter, n)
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

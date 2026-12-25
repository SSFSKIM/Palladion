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

from .nodes import Node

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


class Table(Node):
    """`rows` rows, all that there ever are. `numbers`: the author's own number of each. `step`: flicks from one sample to the
    next. `along`: seconds along the samples, an expression; None, the scene's time."""

    KIND = fb.NodeKind.Table
    READS = True

    def __init__(self, rows: int, *, numbers=None, step: int = 0, along=None, **kw):
        global made
        made = True
        super().__init__(**kw)
        self.rows, self.step = int(rows), int(step)
        self.numbers = None if numbers is None else _rows(numbers, "a table's numbers")
        self.along: Expr | None = None if along is None else lift(along)
        self.columns: tuple[Column, ...] = ()
        self.samples: tuple[Samples, ...] = ()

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
        nodes are, and columns (`read`)."""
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

    def read(self, name: str | int, component: int = 0, *, row=None) -> Expr:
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
        """Every expression of the table."""
        return [*([] if self.along is None else [self.along]), *(e for c in self.columns if c.formula for e in c.formula)]

    def copied(self, made: Mapping[int, Node]) -> None:
        """Of a copy: what its formulas read of a table that was copied with it (`made`, by the id of what it is a copy of) is
        of that table's copy."""
        done: dict[int, Expr] = {}

        def told(root: Expr) -> Expr:
            stack = [(root, False)]
            while stack:
                e, ready = stack.pop()
                if id(e) in done:
                    continue
                if not ready:
                    stack.append((e, True))
                    stack.extend((a, False) for a in e.args)
                    continue
                args, owner = tuple(done[id(a)] for a in e.args), e.owner
                if e.op == Op.Column and (new := made.get(id(owner.table))) is not None:
                    owner = replace(owner, table=new)
                same = owner is e.owner and all(a is b for a, b in zip(args, e.args, strict=True))
                done[id(e)] = e if same else Expr(e.op, e.type, args, e.value, e.index, owner)
            return done[id(root)]

        self.along = None if self.along is None else told(self.along)

        def moved(c: Column) -> Column:
            formula = c.formula and tuple(told(e) for e in c.formula)
            return replace(c, formula=formula) if formula and any(a is not b for a, b in zip(formula, c.formula, strict=True)) else c

        self.columns = tuple(moved(c) for c in self.columns)


class Copies(Node):
    """What its children draw, once for each row of `table` that is there (package.fbs Copies). `place`, `turn`, `size`,
    `shown` and `which`: the names of the table's columns that say where a copy stands, how it is turned, how large it is,
    whether it is there and which child it is; None, no column does. A surface below it may have a base_color, metalness,
    roughness and emission of the copy's row (`table.read(name)`)."""

    KIND = fb.NodeKind.Copies
    NAMES = ("table",)
    COLUMNS = ("place", "turn", "size", "shown", "which")

    def __init__(self, table: Table, *children: Node, place: str | None = None, turn: str | None = None, size: str | None = None,
                 shown: str | None = None, which: str | None = None, **kw):
        super().__init__(*children, **kw)
        self.table = table
        self.by = dict(zip(self.COLUMNS, (place, turn, size, shown, which), strict=True))


def tables_in(exprs) -> list[Table]:
    """The tables of the distinct Column and Field leaves under `exprs`."""
    seen, stack, out = set(), list(exprs), []
    while stack:
        e = stack.pop()
        if e.args or e.op == Op.Column:
            if id(e) in seen:
                continue
            seen.add(id(e))
            if e.op in (Op.Column, Op.Field):
                out.append(e.owner.table)
            stack.extend(e.args)
    return out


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


def write(emitter, n: Table | Copies) -> tuple[int, int]:
    """The kind of a Table or of a Copies, by the scene's emitter."""
    if isinstance(n, Copies):
        return _write_copies(emitter, n)
    b = emitter.b
    columns, samples = columns_and_samples(emitter, n)
    columns = emitter.vector(fb.TableStartColumnsVector, columns)
    samples = emitter.vector(fb.TableStartSamplesVector, samples)
    numbers = None if n.numbers is None else _row_list(emitter, n.numbers)
    along = None if n.along is None else emitter.expr_ref((n.along,))
    fb.TableStart(b)
    fb.TableAddRows(b, n.rows)
    if numbers is not None:
        fb.TableAddNumbers(b, fb.CreateResourceRef(b, numbers))
    fb.TableAddColumns(b, columns)
    fb.TableAddSamples(b, samples)
    fb.TableAddSampleStep(b, n.step)
    if along is not None:
        fb.TableAddSampleTime(b, along)
    return n.KIND, fb.TableEnd(b)

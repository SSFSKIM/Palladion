"""`Rows`: a table with a row for each of many things of one kind, whatever reads it (C5; `core/tables.py`)."""

from __future__ import annotations

import contextlib
from fractions import Fraction
from typing import NamedTuple

import numpy as np

from palladion import claims
from palladion import expr as X
from palladion.core.tables import NUMBER, ROW, Table
from palladion.core.timing import FLICKS_PER_SECOND
from palladion.expr import Expr, SampledTable, Type, call_site
from palladion.mobject.samples import AlongSamples
from palladion.mobject.values import as_point, point
from palladion.theme.colors import Color, LiveColor, ManimColor
from palladion.theme.colors import color as _color
from palladion.turns import Turns, as_turn
from palladion.turns import turn as _turn

# The kinds that go with a name; every other column holds numbers or colours, by what it is given.
_KINDS = {"place": "place", "turn": "turn", "shown": "whole", "which": "whole", "line": "whole"}
_TAKEN = ("row", "number", "count", "source", "unit", "random")
_RATES = {"velocity": "place", "spin": "turn"}  # of samples: what each is the change per second of


_working = 0  # how many functions of a row are being asked: what they read of a table stays a read of it


@contextlib.contextmanager
def of_a_row():
    """While a function of a row is asked: the engine works what it reads out for every row."""
    global _working
    _working += 1
    try:
        yield
    finally:
        _working -= 1


def chances(count: int, seed: int, name: str) -> np.ndarray:
    """A number from 0 to 1 for each row, the first ones the same however many there are."""
    return np.random.Generator(np.random.PCG64([seed, *name.encode()])).random(count).astype(np.float32)


def _refuse(message: str, fix: str | None = None):
    from palladion.ir.diagnostics import DiagnosticError

    raise DiagnosticError("TABLE_INVALID", message, *call_site(), fix=fix)


def _is_color(v) -> bool:
    return isinstance(v, (str, Color, ManimColor, LiveColor))


_CLEAR = ("has a colour that lets light through, and a row's colour does not say how much yet.",
          "Give the colours without an opacity and that as a column of its own, `opacity=r.share` on the thing, or leave a copy out by `shown`.")


def _array(name: str, given) -> tuple[str, np.ndarray]:
    """A column's kind and its numbers, a row each; one value for all rows has no first axis."""
    listed = isinstance(given, (list, tuple)) or isinstance(given, np.ndarray) and given.dtype.kind in "OU"
    if _is_color(given) or listed and len(given) and _is_color(given[0]):
        rgba = np.array([ManimColor(c).to_rgba() for c in ([given] if _is_color(given) else given)])
        if (rgba[:, 3] < 1).any():
            _refuse(f"Rows({name}=...) {_CLEAR[0]}", _CLEAR[1])
        a = rgba[:, :3].astype(np.float32)
        return "color", a[0] if _is_color(given) else a
    if isinstance(given, Turns) and given.shape == (4,):
        return _KINDS.get(name, "number"), np.asarray(given)[None]
    try:
        a = np.asarray(given)
        a = a if a.dtype.kind in "biuf" else a.astype(float)
    except (TypeError, ValueError):
        _refuse(f"Rows({name}=...): numbers or colours, one for each row, or a function of the row; not {type(given).__name__}")
    return _KINDS.get(name, "number"), a


def _formed(name: str, a: np.ndarray) -> np.ndarray:
    """What a named column takes in a short form: a place on the plane, a turn as an angle about z."""
    if name == "place" and a.ndim and a.shape[-1] == 2:
        return np.concatenate([a, np.zeros((*a.shape[:-1], 1))], axis=-1)
    return a


def _told(table: Table, column: int, component: int, at) -> Expr | float:
    """One value of one row as an expression of its own, which any object of the scene may follow: `at` is the row, a whole
    number or an expression."""
    if component == ROW:
        return at
    if component == NUMBER:
        return at if table.numbers is None else float(table.numbers[at])
    c = table.columns[column]
    if c.values is not None:
        if not isinstance(at, Expr):
            return float(c.values[at, component])
        return float(c.values[0, component]) if table.rows == 1 else X.sampled(SampledTable(0, table.rows - 1, c.values), at, component)
    if c.formula is None:
        if not table.samples and c.maker is None:  # the solver gives these as the package is made (a loose rope's rods)
            return table.cell(c.name, component, row=at)
        return _over_time(table, c, component, at)
    return _without_columns(X.substitute((c.formula[component],), {0: at, 1: _told(table, 0, NUMBER, at)})[0], table, at)


def _without_columns(root: Expr, table: Table, at) -> Expr:
    """`root` with every value of a table put in as what it is; one without a row is of the row `at` of `table`."""
    done: dict[int, Expr] = {}
    stack = [(root, False)]
    while stack:
        e, ready = stack.pop()
        if id(e) in done:
            continue
        if not ready:
            stack.append((e, True))
            stack.extend((a, False) for a in e.args)
            continue
        args = tuple(done[id(a)] for a in e.args)
        if e.op == X.Op.Column and not any(a.has_loop for a in args):
            row = at
            if args:
                row = X.floor(args[0] + 0.5)
                row = row if row.has_time or row.has_param else int(float(row))
            done[id(e)] = X.lift(_told(e.owner.table, e.owner.column, e.owner.component, row))
        else:
            same = all(a is b for a, b in zip(args, e.args, strict=True))
            done[id(e)] = e if same else Expr(e.op, e.type, args, e.value, e.index, e.owner)
    return done[id(root)]


def _over_time(table: Table, c, component: int, at) -> Expr | float:
    if isinstance(at, Expr):
        _refuse(f"rows[...].{c.name}: samples are read of a row that a whole number names, not an expression.")
    y, slope, turns = [], [], []
    for s in table.samples:  # a row that is not there stays where it last was
        k = at if s.rows is None else int(np.searchsorted(s.rows, at))
        there = s.rows is None or k < len(s.rows) and s.rows[k] == at
        n = table.rows if s.rows is None else len(s.rows)
        for name, out, width in ((c.name, y, c.width), (c.rate, slope, c.width)):
            if name is not None and not (out is slope and c.kind == "turn"):
                got = s.values[name].reshape(s.count, n, width)[:, k, component] if there else np.full(s.count, np.nan)
                out.extend(got.astype(float))
                if c.kind == "turn":
                    turns.append(s.values[name].reshape(s.count, n, width)[:, k] if there else np.full((s.count, width), np.nan))
    y = np.array(y)
    known = np.flatnonzero(np.isfinite(y))
    if not len(known):
        _refuse(f"rows[{at}].{c.name}: that row is there at no moment.")
    held = known[np.clip(np.searchsorted(known, np.arange(len(y)), "right") - 1, 0, None)]
    y, last = y[held], len(y) - 1
    if turns and last:  # a turn and its opposite are one: each the way that is nearer to the one before
        q = np.concatenate(turns)[held]
        y = y * np.cumprod(np.concatenate([[1.], np.where((q[1:] * q[:-1]).sum(1) < 0, -1., 1.)]))
    if last == 0:
        return float(y[0])
    x = table.read("value") * (FLICKS_PER_SECOND / table.step)
    if c.kind == "whole":
        x = X.floor(x + 1e-6)
    elif c.rate is not None and c.kind != "turn":  # the curve that its rate gives, by eight straight pieces
        d = np.where(held == np.arange(len(y)), np.array(slope), 0.0) * (table.step / FLICKS_PER_SECOND)
        t = np.linspace(0, last, 8 * last + 1)
        i = np.minimum(t.astype(int), last - 1)
        t = t - i
        y = ((2 * t**3 - 3 * t**2 + 1) * y[i] + (t**3 - 2 * t**2 + t) * d[i] + (3 * t**2 - 2 * t**3) * y[i + 1] + (t**3 - t**2) * d[i + 1])
    return X.sampled(SampledTable(0, last, y), x)


class Row:
    """A row of a table: each column by its name, `row.tint`; `row.number`, the number it goes by; `row.count`, how many
    there are. Each is an expression, or a point or a colour of them."""

    def __init__(self, rows: Rows, at=None):
        self._rows, self._at = rows, at  # at None: the row that is worked out, or that a copy stands for

    @property
    def number(self) -> Expr:
        """Its number: its place in the arrays, from 0, unless `numbers=` says another."""
        return self._read(ROW if self._rows.numbers is None else NUMBER)

    @property
    def row(self) -> Expr:
        """Its place in the arrays, from 0."""
        return self._read(ROW)

    @property
    def count(self) -> int:
        return len(self._rows)

    def random(self, name: str = "") -> Expr:
        """A number of its own from 0 to 1, another for every name: `r.random("tilt")`. The first rows of a longer table have
        the same ones."""
        return self._read(self._rows._random(name))

    @property
    def on(self):
        """`r.on(x, y, z)`: from the row's place, x and y along its surface and z off it, in the copy's own space
        (before the row's place, turn and size). So `P.Copies(lambda r: scale.bent_by(r.on), rows)` lays each scale
        along what its row stands on. Its size counts: two of them twice as wide go twice as far.

        On a formula's surface the steps are along its u and v at the rates there. On a mesh the bend is by how the
        normals turn there: a circle on a ball or across a cylinder, an approximation on a changing curve. Use short
        pieces where the curvature changes quickly. Between samples it mixes the edges and how their normals turn:
        give closely spaced samples where the shape changes quickly. The host's own `bent_by` then bends each point.
        Choose where it stands with `uv=`, `at=` or `offset=`, not `place=`, which moves it off the surface.
        Of `P.Rows.on`; an explicit column named `on` keeps that name instead."""
        return self.__getattr__("on") if "on" in self._rows.columns() else self._on

    def _on(self, x, y, z):
        from palladion.three_d.lay import laid

        return laid(self, x, y, z)

    @property
    def image(self):
        """`row.image(picture)`: what `_image` says, but for rows that have a column of that name, which it then is."""
        return self.__getattr__("image") if "image" in self._rows.columns() else self._image

    def _image(self, picture, *, alpha: bool = False):
        """The colour that `picture`, a file, an array of pixels or an `ImagePaint`, has at the row's own u and v, as it would lie on
        the thing: `r.image("spots.png")`. `alpha=True`: how opaque it is there, from 0 to 1. Of rows on a thing (`Rows.on`)."""
        name = self._rows._pictured(picture, alpha)
        return self._read(name) if alpha else LiveColor([self._read(name, k) for k in range(3)])

    def _read(self, name, component: int = 0) -> Expr:
        read = self._rows.table.cell(name, component, row=self._at)
        return read if self._at is None or _working else X.lift(_told(read.owner.table, read.owner.column, read.owner.component, self._at))

    def __getattr__(self, name: str):
        if name.startswith("_"):
            raise AttributeError(name)
        name = self._rows._by_name(name)
        kind, width = self._rows._column(name)
        values = [self._read(name, k) for k in range(width)]
        if kind == "color":
            return LiveColor(values)
        return values[0] if width == 1 else point(values) if width == 3 else tuple(values)


class RowsColumn(NamedTuple):
    """`rows["depth"]`: a column by name, to say something about it (`Scene.claim`); its values are read from a row."""

    rows: Rows
    column: int

    def __repr__(self) -> str:
        return f"{self.rows!r}[{self.rows.table.columns[self.column].name!r}]"


class Rows(AlongSamples):
    """Many of one kind, a row each: `Rows(place=points, size=sizes, tint=colors)`, each an array with a value a row. What a
    row is, a rock, a bird, a dot of a plot, is said by what reads it: `Copies(P.Model("rock.glb"), rocks)`.

    A column is any name you like. It takes an array of numbers (a row each, or rows by 2, 3 or 4), a list of colours, one
    value for all rows, or a function of the row that is worked out at every moment:
    `Rows(4000, place=lambda bird: path(P.expr.time() - 0.01*bird.number))`. Of a row it reads `row.number`, `row.count` and
    the other columns by name. Only a table without any array needs the number of rows.

    A hole in the data, nan or None in a column of your own, is no value: `heat(row.depth)` has the `missing=` colour of its scale
    there, and a copy that is placed or sized by it isn't drawn.

    Copies take some names by themselves: `place`; `turn`, an angle about z, what `P.turn` gives, or a 3 by 3 rotation matrix;
    `size`, one number or one along each axis; `shown`; `which`, of several things, from 0.

    `row.random("tilt")` is a number of its own from 0 to 1, another for every name.

    `rows[17]` is one row, to read from anywhere: `rows[17].place`. In a function of an edge between two things it is
    `nodes[edge.start].place`. `numbers=` gives the rows numbers of your own, by which they are then named.

    `source="USGS Earthquake Catalog"`, or a `P.Source`, says where the numbers are from, and `unit=dict(depth="km")` what
    columns are in: the storyboard lists them, and nothing drawn depends on them. `rows["depth"]` names a column, for
    `scene.claim(..., about=rows["depth"])`."""

    _draws_nothing = ("rows draw nothing by themselves: `P.Copies(thing, rows)` draws a thing for each, and `rows[17].place` reads one")
    _rates = _RATES
    _seed = 0
    lies_on: tuple = ()  # the surfaces that its places are on (`on`)

    def __init__(self, count: int | None = None, *, numbers=None, source=None, unit=None, **columns):
        self._make(count, numbers, columns, None, source, unit)

    @classmethod
    def from_samples(cls, fps, samples: dict, *, there=None, time=None, numbers=None, source=None, unit=None, **columns) -> Rows:
        """Rows that a simulation moved: `Rows.from_samples(24, dict(place=positions, turn=turns), size=sizes)`. Each array of
        `samples` is moments by rows by numbers, `fps` moments a second from the scene's start on; between two moments values
        go evenly, a turn the shorter way. With `velocity` (of `place`, a second) or `spin` (of `turn`: the angular velocity)
        among them the way between is curved as they say, which slow motion shows. After the last moment things stay.

        `there`: which rows are there, moments by rows of true and false. The other columns are as in `Rows`.

        `time`: the seconds along the samples; left out, the scene's time up to the last of them. It is the rows' own quantity: a
        number, a value (`time=.25*P.time()` for slow motion), `birds.set(time=2)`, `birds.animate.set(time=3)`, and `birds.time`
        for others to follow."""
        self = cls.__new__(cls)
        self._make(None, numbers, columns, (fps, samples, there, time), source, unit)
        return self

    @staticmethod
    def on(thing, count=None, *, gap=None, clear_of=None, where=None, at=None, up=None, along=None, offset=0.0, side=None, seed: int = 0, source=None,
           unit=None, **columns) -> Rows:
        """Rows that lie on a thing, strewn over it by its area, and stay on it as it moves, turns, grows and bends:

            hairs = P.Rows.on(bear, 60_000, tint=lambda r: P.interpolate_color(LIGHT, DARK, r.chance))
            fur = P.Copies(lambda r: P.Mesh(*blade, color=r.tint), hairs)
            grass = P.Rows.on(hill, gap=.03, where=lambda r: r.normal[2] > .8)   # as many as fit, none on the cliffs
            trees = P.Rows.on(hill, 400, gap=2, up=P.OUT)                        # upright on a slope
            scales = P.Copies(lambda r: scale.bent_by(r.on), P.Rows.on(back, 900))  # each bends along the back

        `thing` is a solid, a mesh, a model or a part of it, a formula's surface, or a group of them, as it stands at this line.
        `gap`: how near two may come; without a count as many as fit. With `clear_of=other_rows` they keep that gap from
        the other rows too, as they stand at this line. `where`: a condition, or a share from 0 to 1.
        Places that you have take the count's place: `at=points`, the nearest on the thing to points of the scene, or `uv=pairs`,
        by the surface's own u and v, as `r.uv` has them.
        By itself each stands along the normal, turned at random about it. `up=` is another way to stand, a direction of the scene:
        `up=P.OUT` stays upright. `along=` is the way its x lies: a direction as the thing stands at this line, `along=P.IN` combs
        downwards, a function of the row, or `along="u"` or `"v"`, the way in which the surface's own grows. It is laid in and goes
        with the thing; one that reads the time, or another thing, is of the scene at each moment, and so is `up=`.
        `offset=.02` lifts them off it, along the normal. Of a sheet that both sides are seen of, `side=scene.camera` has the normals,
        and what stands along them, on the side that the camera is on. `seed` deals anew; the first of a larger count are always
        the same ones.

        A row has `place`, `turn`, `normal`, `uv`, `chance` (its own number from 0 to 1) and more of them by names of yours,
        `r.random("tilt")`, `grown` (how much the thing has grown since this line), `part` (which of a group's things it lies on,
        from 0), `own` (its place in that thing's own space), the `value` and `color` that the thing has there, and the values of
        a `P.Mesh.from_samples` by their names, `r.foam`. `where=` may ask `r.inside`, whether it lies within another of the
        group's things. The other columns are as in `Rows`. `size=` says how large each is on the thing as it stands now: it
        grows with it. A `place=`, `turn=` or `normal=` of yours takes the place of ours, which it may read:
        `place=lambda r: r.place + r.chance * r.normal`."""
        from palladion.three_d.strewn import on

        return on(thing, count, gap=gap, clear_of=clear_of, where=where, at=at, up=up, along=along, offset=offset, side=side, seed=seed, source=source, unit=unit, **columns)

    @staticmethod
    def along(thing, count=None, *, gap=None, edges=None, corners=False, inset=0., where=None, up=None, along=None, offset=0., seed: int = 0,
              source=None, unit=None, **columns) -> Rows:
        """Evenly spaced along a line, staying there as it moves or bends:

            bulbs = P.Rows.along(cable, 15, up=P.OUT)
            rivets = P.Rows.along(sheet, gap=.12, inset=.04, corners=True)
            beads = P.Rows.along(box, gap=.1, edges=45 * P.DEGREES)

        A Curve3D, Line3D or Rope gives its centre line, a drawing its outline. A mesh, solid, model or group gives its open
        rims and edges sharper than 30 degrees. Say `edges="rim"` for just the rims, an angle in radians for just the sharp
        edges, or `edges=lambda e: e.place[2] > 2`: e has its middle, direction, length, angle and normals (one or two).
        Edges run on into one line until a fork. `inset=` moves a rim in onto the sheet, in metres. A drawing may move and
        turn; to change its outline under the rows use a Curve3D of a function that follows a value.

        Give a total count, or `gap=` for as many as fit. Steps go by length at this line of the script, adjusted equally to
        meet the ends or come round to the start. An open line with one row gets it in the middle. `corners=True` meets turns
        of 30 degrees or more too. A junction gets just one row. `where=` leaves holes rather than moving the neighbours.

        Each x lies along the line and z along the face normal (between the two on a ridge), or carried without twist along a
        free line. `up=`, `along=`, `offset=`, `size=`, `seed=` and further columns are as in Rows.on. A row has `r.line`
        (from zero), `r.length` (the length of that line), `r.along` (how far along it from 0 to 1), and what Rows.on gives.
        A free line's u and v are that share and zero. A different count spaces the rows anew, with the same first chances."""
        from palladion.three_d.along import along as lay

        return lay(thing, count, gap=gap, edges=edges, corners=corners, inset=inset, where=where, up=up, along=along, offset=offset,
                   seed=seed, source=source, unit=unit, columns=columns)

    @staticmethod
    def inside(thing, count=None, *, gap=None, where=None, at=None, up=None, along=None, seed: int = 0, source=None, unit=None, **columns) -> Rows:
        """Rows that are inside a closed thing, spread evenly through its volume, and go along with it as it moves, turns, grows and bends:

            seeds = P.Copies(P.Sphere(radius=.03), P.Rows.inside(fruit, 90, gap=.08, where=lambda r: r.depth > .1))

        `thing`, `gap`, `where`, `up`, `along` and `seed` are as in `Rows.on`, but that there is no "u" or "v" to lie along; by itself each is
        turned any way. Surfaces that only together shut a room are one closed thing, and what lies within two is filled once. `at=points` takes points
        of the scene that lie within it. A row has `place`, `turn`, `chance`, `r.random(...)`, `grown`, `part`, `own` and `depth`, how far
        below the skin it is as the thing stands at this line."""
        from palladion.three_d.strewn import inside

        return inside(thing, count, gap=gap, where=where, at=at, up=up, along=along, seed=seed, source=source, unit=unit, **columns)

    def _make(self, count, numbers, columns: dict, sampled, source, unit) -> None:
        given = dict(columns)
        if bad := [n for n in (*given, *(sampled[1] if sampled else ())) if n in _TAKEN or n.startswith("_")]:
            _refuse(f"Rows({bad[0]}=...): that name is taken already: a row's place or number, or where the numbers are from.", "Give the column another name.")
        if not callable(turn := given.get("turn", 0)) and np.shape(turn)[-2:] == (3, 3):
            given["turn"] = as_turn(turn, "Rows(turn=...)", _refuse)
        arrays = {n: _array(n, v) for n, v in given.items() if not callable(v)}
        moved: dict[str, np.ndarray] = {}
        if sampled:
            moved = {n: np.asarray(v) for n, v in sampled[1].items()}
            if "turn" in moved and moved["turn"].ndim == 4 and moved["turn"].shape[-2:] == (3, 3):
                moved["turn"] = np.asarray(as_turn(moved["turn"], "Rows.from_samples(turn=...)", _refuse))
            if not moved or any(a.ndim not in (2, 3) or a.dtype.kind not in "biuf" for a in moved.values()):
                _refuse("Rows.from_samples(fps, samples): a dict of arrays of numbers, each moments by rows, or moments by rows "
                        "by numbers.")
            if len({a.shape[:2] for a in moved.values()}) > 1:
                _refuse("Rows.from_samples: its arrays disagree on how many moments and rows there are: "
                        + ", ".join(f"{n} {a.shape[0]} by {a.shape[1]}" for n, a in moved.items()) + ".")
        lengths = {n: len(a) for n, (kind, a) in arrays.items()
                   if not isinstance(given[n], Turns) or given[n].ndim > 1 if a.ndim == 2 or a.ndim == 1 and not self._one(n, kind, a, count)}
        lengths |= {n: a.shape[1] for n, a in moved.items()}
        if numbers is not None:
            lengths["numbers"] = len(numbers)
        if count is not None:
            lengths = {"its count": int(count), **lengths}
        if (size := next((n for n in lengths if self._word(n) == "size" and n in arrays and arrays[n][1].shape == (3,)), None)) and len(lengths) > 1:
            if 3 not in [k for n, k in lengths.items() if n != size]:  # one size for all, along x, y and z
                del lengths[size]
            elif isinstance(given[size], tuple):
                _refuse("Rows(size=...): three numbers for three rows are a size for each, or one size along x, y and z.",
                        "Write a list for a size each, [1, 2, 3]; three times the same for one along x, y and z, [(1, .1, 1)] * 3.")
        if len(set(lengths.values())) > 1:
            _refuse("Rows: its columns disagree on how many rows there are: " + ", ".join(f"{self._word(n)} {k}" for n, k in lengths.items()) + ".")
        if not lengths:
            _refuse("Rows: nothing says how many rows there are.", "Give the number first, Rows(4000, place=lambda r: ...), or a "
                    "column as an array.")
        count = next(iter(lengths.values()))
        if count < 1:
            _refuse("Rows: there are no rows.")
        by_number = None if numbers is None else {int(n): i for i, n in enumerate(numbers)}
        step = 0
        if sampled:
            fps = Fraction(sampled[0]).limit_denominator(1001)
            if not fps > 0:
                raise ValueError(f"Rows.from_samples({sampled[0]!r}, ...): how many moments there are a second, above 0")
            step = round(FLICKS_PER_SECOND / fps)
        super().__init__(Table(count, numbers=numbers, step=step))
        self.count, self.numbers = count, by_number
        self._formulas = {n: v for n, v in given.items() if callable(v)}
        self._making: list[str] = []
        for name, (kind, a) in arrays.items():
            self._constant(name, kind, a)
        if sampled:
            self._sampled(moved, sampled[2], arrays)
            self._stand(sampled[3])
        for name in list(self._formulas):
            self._column(name)
        if source is not None or unit is not None:
            there = {c.name: k for k, c in enumerate(self.table.columns) if " " not in c.name}
            plain = [n for n, k in there.items() if n not in _KINDS and self.table.columns[k].kind == "number"]
            self.table.claims = claims.of_columns("Rows(...)", source, unit, there, plain)

    def _hole(self, name: str, a: np.ndarray) -> bool:
        """Whether some rows have no number there (nan), which a column of the author's own may leave open."""
        if a.dtype.kind != "f" or np.isfinite(a).all():
            return False
        at, own = tuple(np.argwhere(~np.isfinite(a))[0]), name not in (*_KINDS, "size")
        if not own or np.isinf(a).any():
            _refuse(f"Rows({name}=...): row {at[0]} has {a[at]:g} there, " +
                    ("and a column holds numbers, or nan where a row has none." if own else f"and what is drawn for it needs its {name}."),
                    "Leave those rows out, by `shown=` or in the arrays, or give them a number.")
        return True

    @property
    def table(self) -> Table:
        """The record."""
        return self.node

    def of(self, table: Table) -> Rows:
        """These rows by `table`, a copy of theirs."""
        if table is self.table:
            return self
        new = object.__new__(type(self))
        vars(new).update(vars(self), node=table)
        return new

    @staticmethod
    def _one(name: str, kind: str, a: np.ndarray, count) -> bool:
        """Whether one list of numbers is one value for all rows: a point, a colour, a turn, where its length says no count."""
        return kind == "color" or name == "place" and len(a) in (2, 3) or name == "turn" and len(a) == 4 and count != 4

    def _constant(self, name: str, kind: str, a: np.ndarray) -> None:
        a = _formed(name, a)
        if name == "turn" and a.shape == (4,) and self.count == 4 and abs(np.linalg.norm(a) - 1) < 1e-3:
            _refuse("Rows(turn=...): four numbers for four rows are four angles or one turn's x, y, z, w.",
                    "Give the angles as rows by 1, np.c_[angles]; one turn for all by P.turn(angle, axis).")
        if a.shape == (1, 4) and name == "turn":
            a = np.broadcast_to(a, (self.count, 4))
        elif a.ndim == 0 or a.ndim == 1 and (kind == "color" or len(a) != self.count or name == "place"):
            a = np.broadcast_to(a.reshape(1, -1), (self.count, a.size))
        elif a.ndim > 2:
            _refuse(f"Rows({name}=...): {a.shape} numbers; an array is a row each, or rows by 2, 3 or 4.")
        if name == "turn" and a.reshape(len(a), -1).shape[1] == 1:
            a = _turn(a.reshape(-1))
        a = a.reshape(self.count, -1)
        if not 1 <= a.shape[1] <= 4:
            _refuse(f"Rows({name}=...): {a.shape[1]} numbers a row; at most 4.", "Give the rest a column of its own.")
        if self._hole(name, a):  # a table holds numbers: where there is none it has a 0, and beside it whether there is one
            of, wide, cell = name, a.shape[1], self.table.cell
            self.table.constant(f"{of} there", np.isfinite(a))
            self.table.holes = {*getattr(self.table, "holes", ()), of}
            self._formulas[of] = lambda _: [X.where(cell(f"{of} there", k) > 0.5, cell(f"{of} known", k), np.nan) for k in range(wide)]
            name, a = f"{of} known", np.nan_to_num(a, nan=0.0)
        self.table.constant(name, a.astype(np.float32) if kind in ("turn", "color") or name == "size" else a, kind)

    def _sampled(self, moved: dict, there, arrays: dict) -> None:
        if both := [n for n in moved if n in arrays or n in self._formulas]:
            _refuse(f"Rows.from_samples: {both[0]!r} is among the samples and a column beside them.")
        moments, table, values = len(next(iter(moved.values()))), self.table, {}
        rate_of = {of: name for name, of in self._rates.items() if name in moved and of in moved}
        for name, a in moved.items():
            a = _formed("place" if rate_of.get("place") == name else name, a.reshape(moments, self.count, -1))
            if rate_of.get("turn") == name and moved["turn"].reshape(moments, self.count, -1).shape[2] == 1:
                a = a[..., -1:]  # of an angle about z, what the angular velocity has about it
            width, to = a.shape[2], name
            kind = _KINDS.get(name, "whole" if a.dtype.kind in "biu" and name not in rate_of.values() else "number")
            if name == "turn" and width == 1:  # an angle, which goes round as often as it says
                to, kind = "turn angle", "number"
                self._formulas["turn"] = lambda _: self.table.cell("turn angle")
            table.sampled(to, width, kind, rate_of.get(name))
            values[to] = a
        there = None if there is None else np.asarray(there, bool)
        if there is not None and there.shape != (moments, self.count):
            _refuse(f"Rows.from_samples(there=...): {there.shape}, and there are {moments} moments of {self.count} rows.")
        for name, a in values.items():
            lost = ~np.isfinite(a).all(axis=2) if a.dtype.kind == "f" else np.zeros(1, bool)
            if there is not None:
                lost = lost & there
            if lost.any():
                k, row = np.argwhere(lost)[0]
                _refuse(f"Rows.from_samples: {name.split()[0]} of row {row} at moment {k} is not a finite number.",
                        "Say which rows are there at which moments: there=np.isfinite(...).")
        first = 0
        while first < moments:  # those that follow one another and have the same rows, together
            end = first + 1
            while end < moments and (there is None or (there[end] == there[first]).all()):
                end += 1
            rows = None if there is None or there[first].all() else np.flatnonzero(there[first])
            table.sample({n: a[first:end] if rows is None else a[first:end][:, rows] for n, a in values.items()}, rows=rows, count=end - first)
            first = end

    def _column(self, name: str) -> tuple[str, int]:
        """The kind and the width of a column; one that a function gives is worked out here, where another reads it first."""
        if (fn := self._formulas.pop(name, None)) is not None:
            self._making.append(name)
            try:
                with of_a_row():
                    self._formula(name, fn(Row(self)))
            finally:
                self._making.pop()
        if name in self._making:
            _refuse(f"Rows({self._making[0]}=...) is worked out from itself: {' reads '.join([*self._making[self._making.index(name):], name])}.")
        c = next((c for c in self.table.columns if c.name == name), None)
        if c is None:
            _refuse(f"these rows have no column {name!r}: they have {', '.join(self.columns()) or 'none'}."
                    + (f' Another random number is r.random("{name}").' if name.startswith(("chance", "random", "rand", "noise")) else ""))
        return c.kind, c.width

    def _random(self, name: str) -> str:
        """The column of the random numbers of that name, made where it is first read."""
        column = f"random {name}"
        if all(c.name != column for c in self.table.columns):
            self.table.constant(column, chances(self.count, self._seed, name)[:, None], "number")
        return column

    def _pictured(self, picture, alpha: bool) -> str:
        _refuse("r.image(...): a picture is read where a row lies on a thing, by the thing's u and v, and these rows lie on none.",
                "Make them by P.Rows.on(thing, ...), or read the array where the columns are made: tint=pixels[y, x] / 255.")

    def _by_name(self, name: str) -> str:
        """The column that a row reads by `name`."""
        return name

    def columns(self) -> list[str]:
        """The names of its columns."""
        return [c.name for c in self.table.columns if " " not in c.name] + [n for n in self._formulas if n not in self._making]

    def _word(self, name: str) -> str:
        """The word that says what is in the column `name`."""
        return name

    def _formula(self, name: str, v) -> None:
        word = self._word(name)
        kind = _KINDS.get(word, "number")
        if _is_color(v):
            v = _color(v)
            if isinstance(v, ManimColor) and v.to_rgba()[3] < 1:
                _refuse(f"Rows({name}=...) {_CLEAR[0]}", _CLEAR[1])
            kind, v = "color", tuple(v)[:3]
        elif not isinstance(v, (tuple, list, np.ndarray)):
            v = (v,)
        elif word == "turn" and (as_four := as_turn(v, "Rows(turn=...)", _refuse)) is not None:
            v = as_four
        v = [X.lift(x) for x in (as_point(v, f"Rows({name}=...)") if word == "place" else v)]
        v = [X.where(x, 1.0, 0.0) if x.type == Type.Bool else x for x in v]
        if word == "turn" and len(v) == 1:
            v = list(_turn(v[0]))
        if not 1 <= len(v) <= 4:
            _refuse(f"Rows({name}=...) gives {len(v)} numbers for a row; at most 4.")
        self.table.formula(name, v, kind)

    def __len__(self) -> int:
        return self.count

    def __getitem__(self, number) -> Row | RowsColumn:
        """The row of that number, or of one that an expression names; by a name, that column of all rows, to say something about it."""
        if isinstance(number, str):
            self._column(number)
            return RowsColumn(self, next(k for k, c in enumerate(self.table.columns) if c.name == number))
        return Row(self, self._row(number))

    def _row(self, number):
        if isinstance(number, Expr):
            if self.numbers is not None:
                _refuse("rows[...] by an expression: these rows go by numbers of their own, and an expression names a row by its "
                        "place in the arrays.", "Leave numbers= out, or work the rows out in the script.")
            return number if _working else X.floor(number + 0.5)
        at = int(number)
        if self.numbers is not None:
            at = self.numbers.get(at, -1)
        elif at < 0:
            at += self.count
        if not 0 <= at < self.count:
            raise IndexError(f"rows[{number}]: " + ("no row has that number" if self.numbers is not None else f"there are {self.count} rows"))
        return at

    def __iter__(self):
        raise TypeError("Rows are not gone through one by one in a script: a column is an array, or a function of the row, "
                        "Rows(4000, size=lambda r: 0.1 + 0.01*r.number); one row is rows[17]")

    def __repr__(self) -> str:
        return f"Rows({self.count}: {', '.join(self.columns())})"


__all__ = ["Rows"]

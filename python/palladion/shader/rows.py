"""A shader that makes a table: the shader owns the inputs, the table names its outputs."""

from __future__ import annotations

from collections.abc import Mapping
from dataclasses import replace

import numpy as np

from palladion import rows as host
from palladion.core import BentSurface, Node, Surface, Tracker
from palladion.core.tables import KINDS
from palladion.mobject import along
from palladion.mobject.handle import Mobject, is_view

from .effects import _field_names, _Shader

_NAMED = {**host._KINDS, "there": "whole", "color": "color", "light": "light"}  # what an output is by its name alone, as in Rows
_WIDTHS = {"place": (2, 3), "color": (3, 4), "light": (3, 4), "turn": (4,)}


def _thing(value) -> bool:
    """Whether it is a thing of the scene, and not a value that a field of numbers follows, a texture or a sampler."""
    return isinstance(value, (Mobject, Node)) and not isinstance(getattr(value, "node", value), Tracker)


def _surface(value, what: str):
    """The mesh that a field of Points reads, or None: `value` is for a field of another type."""
    if isinstance(value, (list, tuple)) and any(map(_thing, value)):
        raise TypeError(f"{what}: one mesh for a field; declare a Points for each")
    if not _thing(value):
        return None
    if is_view(value):
        raise TypeError(f"{what}: give the mesh itself; the shader reads it as it is drawn at each moment")
    node = getattr(value, "node", value)
    if isinstance(node, BentSurface):
        if node.bent.mesh is None:
            raise ValueError(f"{what}: the faces of {value!r} are divided as it is drawn, so its points are not its author's: "
                             "P.Figure(..., levels=0) draws them as they are")
        return node
    if isinstance(node, Surface) and node.shape is not None:
        return node
    if names := getattr(value, "meshes", None):  # an actor
        raise TypeError(f"{what}: one mesh of {value!r}, " + " or ".join(f'.mesh("{n}")' for n in names))
    raise TypeError(f"{what}: one mesh that moves by its points, P.Mesh.from_samples(...) or actor.mesh(name), not {value!r}")


def _table(count, spans, kinds, maker, line) -> host.Rows:
    if isinstance(count, bool) or not isinstance(count, (int, np.integer)) or not 1 <= count < 2**32:
        raise ValueError(f"ShaderRows(count={count!r}): how many rows, one whole number, a multiple of the shader's run")
    if not isinstance(spans, Mapping) or not spans:
        raise ValueError(f"ShaderRows(range={spans!r}): for each field of Row, in its order, its least and its greatest: "
                         "{'place': ((-1, -1, -1), (1, 1, 1)), 'there': (0, 1)}")
    if not isinstance(kinds, Mapping):
        raise ValueError(f"ShaderRows(kinds={kinds!r}): what outputs with names of your own are: {{'tip': 'place'}}")
    for name, kind in kinds.items():
        if name not in spans:
            raise ValueError(f"ShaderRows(kinds=...): {name!r} is not in range=, which has {', '.join(map(str, spans))}")
        if not isinstance(kind, str) or kind not in KINDS:
            raise ValueError(f"ShaderRows(kinds=...): {name!r} is one of {', '.join(map(repr, KINDS))}, not {kind!r}")
    rows = host.Rows(int(count))
    for output, (name, span) in enumerate(spans.items()):
        what = f"ShaderRows(range=...): {name!r}"
        if not isinstance(name, str) or not name.isidentifier():
            raise ValueError(f"{what} is not the name of a field of Row")
        try:
            low, high = span
        except (TypeError, ValueError):
            raise ValueError(f"{what}: (the least, the greatest), each a number or a tuple of one for each component, not {span!r}") from None
        kind = kinds.get(name, _NAMED.get(name, "number"))
        c = rows.table.made(name, maker, low, high, kind, output=output)
        if kind in _WIDTHS and c.width not in _WIDTHS[kind]:
            raise ValueError(f"{what}: a {kind!r} takes {' or '.join(map(str, _WIDTHS[kind]))} numbers, "
                             f"(({'0, ' * (_WIDTHS[kind][-1] - 1)}0), ({'1, ' * (_WIDTHS[kind][-1] - 1)}1)), not {c.width}")
        if name == "there" and (kind, c.least, c.greatest) != ("whole", (0,), (1,)):
            raise ValueError(f"{what} says whether the row is there: a uint, 0 or 1, so its range is (0, 1)")
        if kind == "whole" and not all(x.is_integer() for x in (*c.least, *c.greatest)):
            raise ValueError(f"{what}: its least and greatest are whole numbers, as it is")
    if line is not None:
        if "line" in spans:
            raise ValueError("ShaderRows: 'line' is given twice, as an output in range= and as line=, one number for each row")
        ids = np.asarray(line)
        if ids.shape != (count,) or ids.dtype.kind not in "iu" or ids.min() < 0 or ids.max() >= 2**32:
            raise ValueError(f"ShaderRows(line=...): one whole number for each of the {count} rows, from 0")
        rows.table.constant("line", ids, "whole")
    return rows


class ShaderRows(_Shader):
    """Rows that a shader works out at each moment, for `Lines` to draw: `type_name`, an IDataRow of the Slang file `file`.

        ink = P.ShaderRows("ink.slang", "Crease", count=4, range={"place": ((-1, -1, -1), (1, 1, 1)), "there": (0, 1)},
                           skin=actor.mesh("face"), frame=actor, smile=0, line=[0, 0, 1, 1])
        drawing = P.Lines(ink, stroke_width=2, color=P.BLACK)
        scene.play(ink.animate.set(smile=1))

    Each field of the type's `Params` is given by its name, as a `ShaderEffect`'s are, and for a `Points` a mesh that moves by its
    points: `P.Mesh.from_samples(...)` or `actor.mesh(name)`. The shader reads them by the author's number of each, as they are
    drawn. An `Eye` is the view's to give. A field that has the name of a word below goes in `values={"frame": 2}`.

    `count`: how many rows, a multiple of the shader's `run`. `range`: for each field of `Row`, in its order, what its values lie
    between, a number or a tuple of one for each component; the engine holds them to it. An output means what a column of `P.Rows`
    of that name does (`place`, `turn`, `shown`, `which`), `there` is 1 where the row is there and 0 in a gap, `color` is as a
    colour is written and `light` linear, and any other holds numbers; `kinds={"tip": "place"}` says otherwise.

    `line`: which line each row is of, a whole number a row. A row is one point of one line for the whole film: where a drawing
    goes over from one line to another, give both rows of their own and let `there` choose.

    `frame`: the thing in whose space the shader works, else the scene's. The `Lines` that draws the rows goes along with it, and
    it need not be seen. A mesh given to a `Points` has to be: its points are those it is drawn with, so for as long as the lines are
    drawn it stays in the scene, neither hidden nor at opacity 0, or it is refused, also where it is the `frame` or a part of that.

    Only the frame's own drawing knows the values: no script can ask one."""

    _draws_nothing = "ShaderRows draws nothing by itself: add P.Lines(rows)"

    def __init__(self, file, type_name: str, *, count: int, range: Mapping, kinds: Mapping | None = None, frame=None, line=None,
                 values=None, key: str | None = None, **fields):
        from palladion.three_d.camera import Camera

        words = {"count": count, "range": range, "kinds": kinds, "frame": frame, "line": line, "key": key}
        for word in sorted(_field_names("ShaderRows", file, type_name, values, {k: v for k, v in words.items() if v is not None})):
            if word != "key":
                raise ValueError(f"ShaderRows({word}=...): {type_name} declares a field `{word}` too. Give that one in values={{'{word}': ...}}; "
                                 f"{word}= is the table's")
            fields["key"], key = key, None
        given, points = {**(values or {}), **fields}, {}
        for name in fields.keys() & (values or {}).keys():
            raise ValueError(f"ShaderRows: {name!r} is given twice, in values= and by its name")
        for name, value in given.items():
            what = f"ShaderRows({name}=...)"
            if isinstance(value, Camera):
                raise TypeError(f"{what}: declare Eye in Params instead; the view supplies it")
            if (surface := _surface(value, what)) is not None:
                points[name] = surface
        if frame is not None:
            node = getattr(frame, "node", frame)
            if is_view(frame) or not isinstance(node, Node) or isinstance(node, Tracker):
                raise TypeError(f"ShaderRows(frame={frame!r}): one thing with a place of its own, not a collection, a view or a value")
            frame = node
        super().__init__(file, type_name, None, {k: v for k, v in given.items() if k not in points}, key=key, data_row=True,
                         points=dict(sorted(points.items())), frame=frame)
        self.__dict__["_field_names"] |= points.keys()
        along.ANY[0] = True  # whoever draws the rows, `P.Lines` or a node of the core
        self.__dict__["rows"] = _table(count, range, {} if kinds is None else kinds, self.node, line)

    def __getitem__(self, name):
        return self.rows[name]

    def __len__(self):
        return len(self.rows)

    def __iter__(self):
        return iter(self.rows)

    def _copied(self):
        super()._copied()
        table = self.rows.table
        table.columns = tuple(replace(c, maker=self.node) if c.maker is not None else c for c in table.columns)

"""A shader that makes a table: the shader owns the inputs, the table names its outputs."""

from __future__ import annotations

from collections.abc import Mapping
from dataclasses import replace

import numpy as np

from palladion.core import BentSurface, Node, Surface, Tracker
from palladion.rows import Rows

from .effects import _Shader

_WIDTHS = {"place": (2, 3), "color": (3, 4), "light": (3, 4), "turn": (4,)}


def _points(given, fields, values):
    if given is None:
        return {}
    if not isinstance(given, Mapping):
        raise TypeError("ShaderRows(points=...): a mapping from Params field names to meshes")
    out = {}
    for name, source in given.items():
        what = f"ShaderRows(points[{name!r}])"
        if not isinstance(name, str) or not name.isidentifier():
            raise ValueError(f"{what}: a field name of Params")
        if name in fields or name in (values or {}):
            raise ValueError(f"{what}: the field is given twice")
        node = getattr(source, "node", source)
        if not (isinstance(node, BentSurface) or isinstance(node, Surface) and node.shape is not None):
            raise TypeError(f"{what}: a sampled or skinned mesh, P.Mesh.from_samples(...) or actor.mesh(name)")
        out[name] = node
    return dict(sorted(out.items()))


def _table(count, columns, maker, line) -> Rows:
    if isinstance(count, bool) or not isinstance(count, (int, np.integer)) or not 1 <= count < 2**32:
        raise ValueError(f"ShaderRows(count={count!r}): a positive whole number of rows, a multiple of the shader's run")
    if not isinstance(columns, Mapping) or not columns:
        raise ValueError("ShaderRows(columns=...): a nonempty mapping in Row order, each field's name to (kind, least, greatest)")
    rows = Rows(int(count))
    for output, (name, spec) in enumerate(columns.items()):
        if not isinstance(name, str) or not name.isidentifier():
            raise ValueError(f"ShaderRows(columns=...): {name!r} is not a Row field name")
        if not isinstance(spec, (tuple, list)) or len(spec) != 3 or not isinstance(spec[0], str):
            raise ValueError(f"ShaderRows column {name!r}: (kind, least, greatest)")
        kind, low, high = spec
        c = rows.table.made(name, maker, low, high, kind, output=output)
        if kind in _WIDTHS and c.width not in _WIDTHS[kind]:
            raise ValueError(f"ShaderRows column {name!r}: {kind!r} takes {' or '.join(map(str, _WIDTHS[kind]))} numbers")
        if name == "there" and (kind, c.least, c.greatest) != ("whole", (0,), (1,)):
            raise ValueError("ShaderRows column 'there' is presence: a uint, ('whole', 0, 1)")
        if kind == "whole" and not all(x.is_integer() for x in (*c.least, *c.greatest)):
            raise ValueError(f"ShaderRows column {name!r}: the bounds of a 'whole' are whole numbers")
    if line is not None:
        if "line" in columns:
            raise ValueError("ShaderRows: 'line' is given twice, as a shader output and as a constant column")
        ids = np.asarray(line)
        if ids.shape != (count,) or ids.dtype.kind not in "iu" or ids.min() < 0 or ids.max() >= 2**32:
            raise ValueError("ShaderRows(line=...): one whole number per row, from 0")
        rows.table.constant("line", ids, "whole")
    return rows


class ShaderRows(_Shader):
    """A table made at each moment by an IDataRow shader. Its inputs are given and animated as a ShaderField's.

        ink = P.ShaderRows("ink.slang", "Crease", count=4, points={"skin": actor.mesh("face")}, frame=actor,
                           columns={"place": ("place", (-1, -1, -1), (1, 1, 1)), "there": ("whole", 0, 1)},
                           line=[0, 0, 1, 1], smile=0)
        drawing = P.Lines(ink, stroke_width=2, color=P.BLACK)
        scene.play(ink.animate.set(smile=1))

    Give the fields of Row in declaration order, with bounds for each component. The build checks the types
    and that count is a multiple of run. Each slot follows one continuous branch; give alternatives separate
    slots and constant line numbers. For gaps declare uint there (0 absent, 1 present).
    Points reads a sampled or skinned mesh by the author's vertex number. Its map goes to the space of frame
    (default: the scene); for attachment place the Lines in that frame or give them the equivalent transform.
    An Eye declared in Params is supplied by the view; give no camera. Only the renderer can read made values.
    """

    _draws_nothing = "ShaderRows draws nothing by itself: add P.Lines(rows)"

    def __init__(self, file, type_name: str, *, count: int, columns: Mapping, points=None, frame=None, line=None,
                 values=None, key: str | None = None, **fields):
        from palladion.three_d.camera import Camera

        for name, value in {**(values or {}), **fields}.items():
            if isinstance(value, Camera):
                raise TypeError(f"ShaderRows({name}=...): declare Eye in Params instead; the view supplies it")
        points = _points(points, fields, values)
        if frame is not None:
            frame = getattr(frame, "node", frame)
            if not isinstance(frame, Node) or isinstance(frame, Tracker):
                raise TypeError("ShaderRows(frame=...): one object with a coordinate frame, not a collection or a value")
        super().__init__(file, type_name, values, fields, key=key, data_row=True, points=points, frame=frame)
        self.__dict__["rows"] = _table(count, columns, self.node, line)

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

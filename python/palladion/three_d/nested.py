"""Copies inside other copies (C5). Only the outer rows are drawn by the frame. Work from the leaves in, once per
surface, after the camera has said how many sides it needs. Where a mesh cannot say it, write out the inner rows alone."""

from __future__ import annotations

import numpy as np

from palladion import expr as X
from palladion.core import LINEAR, PLACING, Copies, Group, ImagePaint, Surface, Tracker
from palladion.core.lighting import preorder
from palladion.core.nodes import SurfaceMark
from palladion.core.properties import linear_part
from palladion.core.tables import NUMBER, ROW
from palladion.ir.diagnostics import DiagnosticError
from palladion.layout.ink import _Over
from palladion.rows import _told

from .copies import _both, _is, _there

_MOST_NODES = 4096  # written out, not counting the outer copies
_MOST_BYTES = 256 << 20  # of new meshes, before the wire and package are made


def _refuse(n, why, fix="Give that part its own Copies beside the others, with one row for every place."):
    raise DiagnosticError("NOT_DRAWN_YET", f"Copies inside Copies: {why}.", *n.site[:2], fix=fix)


class _Apart(Exception):
    """What cannot be said by one mesh."""


def _fixed(n):
    """A node's matrix in its parent, if nothing can change it."""
    if any(n.clips(name) for name in PLACING) or any(name in PLACING for name, _ in n.authored_exprs()):
        raise _Apart(f"the {n.type_name}'s place, turn or size changes")
    m = np.eye(4)
    m[:3, :3] = linear_part(*(n.base(k) for k in LINEAR))
    m[:3, 3] = n.base("translation")
    return m


def _in(n, top):
    m = np.eye(4)
    while n is not None and n is not top:
        m = _fixed(n) @ m
        n = n.parent
    return m


class _Rows(_Over):
    """The numbers of one table, in arrays, only where they stay the same for the whole film."""

    def __init__(self, n, outer):
        t = n.table
        row = np.arange(t.rows, dtype=float)
        super().__init__([row, row if t.numbers is None else t.numbers.astype(float)], {})
        self.table, self.by, self.outer = t, n.by, outer
        self.places = {}
        if any(s.rows is not None for s in t.samples):
            raise _Apart("which rows are there changes")

    def value(self, e, frame):
        r = e.owner
        if e.op == X.Op.Column:
            if e.args or r.table is not self.table:
                raise _Apart("a formula reads another row")
            if r.component in (ROW, NUMBER):
                return self.params[r.component == NUMBER]
            c = self.table.columns[r.column]
            if c.values is not None:
                return c.values[:, r.component].astype(float, copy=False)
            if c.formula is None:
                raise _Apart(f"the rows' {c.name} changes")
            return self.value(c.formula[r.component], None)
        if e.op == X.Op.Read and r.channel == "world" and not r.captured and r.frame is None:
            if r.node not in self.places:
                self.places[r.node] = _in(r.node, self.outer)
            return self.places[r.node][r.component % 4, r.component // 4]
        if e.op in (X.Op.Time, X.Op.Read, X.Op.Random, X.Op.Field, X.Op.ScaleColor, *X.MOMENTS):
            raise _Apart("a formula needs the frame")
        return super().value(e, frame)

    def array(self, values):
        return np.stack([np.broadcast_to(self.value(X.lift(v), None), self.table.rows) for v in values], axis=1)

    def of(self, name, default):
        if (key := self.by[name]) is None:
            return np.broadcast_to(default, (self.table.rows, len(default)))
        c = next(c for c in self.table.columns if c.name == key)
        if c.values is not None:
            return c.values.astype(float, copy=False)
        if c.formula is None:
            raise _Apart(f"the rows' {name} changes")
        return self.array(c.formula)

    def matrices(self, n):
        """The frame's rowsPlace, including its choice and what is absent (rows.slang)."""
        place = self.of("place", (0., 0., 0.))
        x, y, z, w = self.of("turn", (0., 0., 0., 1.)).T
        size = self.of("size", (1.,))
        shown = self.of("shown", (1.,))[:, 0]
        which = np.floor(self.of("which", (0.,))[:, 0] + .5)
        m = np.zeros((self.table.rows, 4, 4))
        m[:, :3, :3] = np.array([
            [1 - 2 * (y*y + z*z), 2 * (x*y - z*w), 2 * (x*z + y*w)],
            [2 * (x*y + z*w), 1 - 2 * (x*x + z*z), 2 * (y*z - x*w)],
            [2 * (x*z - y*w), 2 * (y*z + x*w), 1 - 2 * (x*x + y*y)],
        ]).transpose(2, 0, 1) * size[:, None, :]
        m[:, :3, 3], m[:, 3, 3] = place, 1.
        if n.lies_on:  # its rows already include what holds it, up to the next Copies
            m = np.linalg.inv(_in(n.parent, self.outer)) @ m
        there = np.isfinite(m).all((1, 2)) & np.isfinite(shown) & (shown != 0) & (size != 0).all(1)
        return m, np.where(there, which, -1)


def _own(n, table):
    """The properties of this node that read the current row of this table."""
    return [name for name, es in n.authored_exprs() if any(e.op == X.Op.Column and e.owner.table is table for e in X.leaves(*es))]


def _plan(n, outer, parts):
    rows = _Rows(n, outer)
    m, which = rows.matrices(n)
    out = []
    for k, family in enumerate(parts):
        at = np.flatnonzero(which == k)
        for node in family:
            own = _own(node, n.table)
            if not isinstance(node, Surface):
                if own:
                    raise _Apart(f"each row gives {node.type_name} its own {own[0]}")
                continue
            if node.shader is not None or node.inside is not None:
                raise _Apart(f"the material on {node.type_name} has its own space")
            if node.color_by is not None and node.color_by.value != "vertex":
                raise _Apart(f"{node.type_name} is coloured by where it is")
            tint = None
            if own:
                if own != ["base_color"] or node.clips("base_color") or node.color_by is not None:
                    raise _Apart(f"each row gives {node.type_name} its own {own[-1]}")
                tint = rows.array(node.base("base_color"))[at]
            # Leave every transform in place, including what another object reads of it. Put the row into the surface's space.
            local = _in(node, n)
            out.append((node, np.linalg.inv(local) @ m[at] @ local, tint))
    return out


def _unit(a):
    lengths = np.linalg.norm(a, axis=2, keepdims=True)
    return a / np.where(lengths > 0, lengths, 1.)


def _join(node, m, tint):
    """Each row gets the same corners, in the other order where it turns the surface over."""
    count = len(m)
    if tint is not None:
        node.base_color = (1., 1., 1.)
    if not count:
        for clip in node.clips("visible"):
            node.drop_clip(clip)
        node.visible = 0.
        return
    points, faces, normals = node.mesh
    p = points.reshape(-1, 3)
    a = m[:, :3, :3]
    turned = np.linalg.det(a) < 0
    q = p @ a.transpose(0, 2, 1) + m[:, None, :3, 3]
    indices = faces.reshape(1, -1, 3) + np.arange(count, dtype=np.uint32)[:, None, None] * len(p)
    indices[turned] = indices[turned, :, ::-1]
    if normals.size:
        normals = _unit(normals.reshape(-1, 3) @ np.linalg.inv(a)).reshape(-1)
    node.mesh = q.reshape(-1), indices.reshape(-1), normals
    node.rounder, node.closed_box = None, ()
    for name in ("uvs", "uvs2", "values"):
        if (v := getattr(node, name)) is not None:
            setattr(node, name, np.tile(v, count))
    if node.tangents is not None:
        way = node.tangents.reshape(-1, 4)
        t = np.empty((count, len(p), 4))
        t[:, :, :3] = _unit(way[:, :3] @ a.transpose(0, 2, 1))
        t[:, :, 3] = np.where(turned, -1., 1.)[:, None] * way[:, 3]
        node.tangents = t.reshape(-1)
    if node.colors is not None:
        colors = np.tile(node.colors.reshape(1, len(p), -1), (count, 1, 1))
        if tint is not None:
            colors[:, :, :3] *= tint[:, None]
        node.colors = colors.reshape(-1)
    elif tint is not None:
        node.colors = np.repeat(tint, len(p), axis=0).reshape(-1)
    for data in (*node.mesh, node.uvs, node.uvs2, node.values, node.tangents, node.colors):
        if data is not None:
            data.flags.writeable = False  # also shared by an enclosing set that must be written out


def _bytes(node, m, tint):
    arrays = (*node.mesh, node.uvs, node.uvs2, node.values, node.tangents, node.colors)
    return len(m) * (sum(a.nbytes for a in arrays if a is not None) + (node.mesh[0].nbytes if tint is not None and node.colors is None else 0))


def _bind(node, table, row, shaders):
    """Name the row on every read of this table. A read of an enclosing row stays as it is."""
    def stated(e):
        if e.op == X.Op.Column and (r := e.owner).table is table:
            return _told(table, r.column, r.component, row)

    for name in _own(node, table):
        if node.clips(name):
            _refuse(node, f"{node.type_name}'s {name} is animated as well as given by a row",
                    "Put the animation in the column, with P.expr.time().")
        setattr(node, name, X.replace_leaves(node.stored(name), stated))
    if isinstance(node, Surface) and (shader := node.shader) is not None:
        if shader not in shaders:
            bound = shader
            if any(_own(v, table) for v in shader.children):
                bound = shader.copy(keep_clip=lambda _: True)
                for v in bound.children:
                    _bind(v, table, row, shaders)
            shaders[shader] = bound
        node.shader = shaders[shader]


def _separate(n, parts, why):
    """The inner rows as ordinary groups. They all share the outer table, and like surfaces share one mesh."""
    t = n.table
    cost = sum(len(family) + 1 for family in parts) * t.rows
    if cost > _MOST_NODES:
        _refuse(n, f"{why}, so {t.rows} rows would need {cost} separate nodes (limit {_MOST_NODES})",
                "Use fixed rows with color= rather than a material or finish per row, or put all places in one table.")
    for c in t.columns:
        if c.formula and any(e.op == X.Op.Column and e.owner.table is not t for e in X.leaves(*c.formula)):
            _refuse(n, f"column {c.name!r} needs an enclosing row", "Read the outer row on the surface, not in the inner table.")
    things, n.children = n.children, []
    for thing in things:
        thing.parent = None
    columns = {c.name: (i, c.width) for i, c in enumerate(t.columns)}
    present = [(k, there) for k in range(t.rows) if (there := _there(t, k)) is not None]
    for row, shown in present:
        def read(word, row=row):
            column, width = columns[n.by[word]]
            return tuple(_told(t, column, j, row) for j in range(width))

        shaders = {}
        if n.by["shown"]:
            shown = _both(shown, _is(read("shown")[0], 0, False))
        for k, thing in enumerate(things):
            here = _both(shown, _is(read("which")[0], k)) if n.by["which"] else shown
            child = thing if row == present[-1][0] else thing.copy(keep_clip=lambda _: True)
            for node, _ in preorder(child):
                _bind(node, t, row, shaders)
            group = Group(child, type_name="Copy")
            group.site = n.site
            if n.by["place"]:
                group.translation = read("place")
            if n.by["turn"]:
                group.rotation = read("turn")
            if n.by["size"]:
                size = read("size")
                group.scale = size * 3 if len(size) == 1 else size
            if here is not True:
                group.visible = 0. if here is False else here
            n.add(group)


def assemble(root):
    todo, stack = [], [(root, None)]
    while stack:
        n, outer = stack.pop()
        if isinstance(n, Copies):
            if outer is not None:
                todo.append((n, outer))
            outer = n
        stack.extend((c, outer) for c in n.children)
    room = _MOST_BYTES
    for n, outer in reversed(todo):
        parts = [[c for c, _ in preorder(child)] for child in n.children]
        for family in parts:
            for node in family:
                if isinstance(node, SurfaceMark):
                    _refuse(node, "a Mark on the inner thing cannot yet be copied with it", "Put the picture on the surface itself with ImagePaint.")
                if not isinstance(node, (Surface, ImagePaint, Group, Copies, Tracker)):
                    _refuse(node, f"{node.type_name} is not a mesh or a group of meshes")
                if isinstance(node, Surface) and (node.mesh is None or node.shape is not None or node.bend or node.bent):
                    _refuse(node, f"{node.type_name} is not a fixed mesh")
        try:
            with np.errstate(all="ignore"):
                plan = _plan(n, outer, parts)
        except (_Apart, np.linalg.LinAlgError, RecursionError, NotImplementedError) as why:
            _separate(n, parts, str(why))
        else:
            room -= sum(_bytes(*p) for p in plan)
            if room < 0:
                _refuse(n, f"the inner meshes together would take more than {_MOST_BYTES >> 20} MiB",
                        "Use fewer rows, give round things fewer sides with resolution=, or split the work into separate scenes.")
            if n.lies_on:
                n.replace_stated_properties({k: v for k, v in n.stated_properties().items() if k not in PLACING})
            for p in plan:
                _join(*p)
        n.table = None

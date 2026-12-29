"""What values are at this line of the script, as the plays before it have left them (before any, and in a compile: as the scene
starts), for many rows and places at once: where a path's node stands, how a path that follows a value lies, and where each
thing is, which the light of a scene that states none reads."""

from __future__ import annotations

import math

import numpy as np

from palladion import expr as X
from palladion.core import Tracker
from palladion.core.tables import NUMBER, ROW
from palladion.expr import Op
from palladion.layout.ink import _Over
from palladion.mobject.frame import linear_of
from palladion.mobject.plain_reads import _box_component, line
from palladion.mobject.values import fold, is_expr


def left(node):
    """`node` as the plays before this line of the script have left it."""
    state = line()
    return node if state is None else state.memo.get(id(node), node)


class _Start(_Over):
    """Expressions at this line, over arrays: `params` stand for their parameters, `columns` keeps what is found of whole tables."""

    def __init__(self, params, columns: dict):
        super().__init__(params, {})
        self.columns, self.state = columns, line()

    def value(self, e, frame):
        if e.op == Op.Time:
            return 0.0 if self.state is None else self.state._when(e)
        if e.op == Op.Read and e.owner.channel == "world":
            r = e.owner
            return float(np.vstack((stands(r.node), (0, 0, 0, 1)))[r.component % 4, r.component // 4])
        if e.op == Op.Read and e.owner.channel in ("anchor_box", "points_box") and (role := getattr(e.owner, "group", None)) is not None:
            drawn = next(m for m in role.get_family() if m.node is e.owner.node)
            if self.state is not None:  # refused where that is not known
                drawn = self.state.answer(drawn, "get_center") or drawn
            v = fold(_box_component(drawn, e.owner.channel, e.owner.component))
            return _Start(self.params, self.columns).value(v, None) if is_expr(v) else v
        if e.op == Op.Read and self.state is not None and e.owner.channel == "property":
            r = e.owner
            prop = r.node.property_names()[r.property]
            v = self.state._left_at(r.node, prop) if isinstance(r.node, Tracker) else left(r.node).base(prop)
            v = v[r.component] if isinstance(v, tuple) else v
            return self.value(v, None) if is_expr(v) else v
        if e.op != Op.Column:
            return super().value(e, frame)
        t, of = e.owner.table, e.owner
        a = self.column(t, of.column, of.component)
        if not e.args:
            return a[self.params[0]]
        at = np.floor(np.asarray(self.value(e.args[0], frame), float) + .5)
        return a[np.clip(np.nan_to_num(at), 0, t.rows - 1).astype(int)]

    def column(self, table, column: int, component: int) -> np.ndarray:
        """A column's component in every row."""
        at = id(table), 0 if component in (ROW, NUMBER) else column, component
        if at not in self.columns:
            c = table.columns[at[1]]
            every = np.arange(table.rows)
            number = every if table.numbers is None else np.asarray(table.numbers)
            if component in (ROW, NUMBER):
                got = every if component == ROW else number
            elif c.values is not None:
                got = c.values[:, component]
            elif c.formula is None:
                got = self.sampled(table, c, component)
            else:
                got = _Start([every, number], self.columns).value(c.formula[component], None)
            self.columns[at] = np.broadcast_to(np.asarray(got, float), (table.rows,))
        return self.columns[at]

    def sampled(self, table, c, component):
        """One component for all rows of a dense sample block, at this line. A carried point curves by its speeds."""
        from palladion.core.timing import FLICKS_PER_SECOND

        if len(table.samples) != 1 or (s := table.samples[0]).rows is not None or c.kind == "turn":
            raise NotImplementedError("sparse samples or turns")
        second = table.step / FLICKS_PER_SECOND
        t = np.clip(float(self.value(table.read("value"), None)) / second, 0, s.count - 1)
        i, j = int(t), min(int(t) + 1, s.count - 1)
        a, b = s.values[c.name].reshape(s.count, table.rows, c.width)[[i, j], :, component].astype(float)
        if c.kind == "whole":
            return a
        u = t - i
        point = a + u * (b - a)
        if c.rate is not None:
            v, w = s.values[c.rate].reshape(s.count, table.rows, c.width)[[i, j], :, component]
            point += u * (1 - u) * ((1 - u) * (v * second - (b - a)) - u * (w * second - (b - a)))
        return point


def starts(exprs, params=(), columns: dict | None = None) -> list | None:
    """Expressions at this line, their parameters arrays of numbers; None where that is not known: they read where another object
    is drawn, which the engine alone works out, or what a play left unknown."""
    over = _Start(params, {} if columns is None else columns)
    try:
        with np.errstate(all="ignore"):
            exprs = [X.lift(e) for e in exprs]  # held while it runs: it keeps what it finds by identity
            return [np.asarray(over.value(e, None), float) for e in exprs]
    except Exception:  # noqa: BLE001 -- as said
        return None


class Begins:
    """The columns of a table of formulas as the scene starts (`core/lighting.py` reads them of it)."""

    def __init__(self, table):
        self.table, self.kept, self.said = table, {}, {}

    def of(self, column: int, component: int) -> np.ndarray | None:
        if (column, component) not in self.said:
            t = self.table
            got = starts((t.cell(t.columns[column].name, component),), (np.arange(t.rows), np.arange(t.rows)), self.kept)
            self.said[column, component] = None if got is None else got[0]
        return self.said[column, component]


def stands(node) -> np.ndarray:
    """Where `node` stands at this line: its world transform in numbers, 3 by 4; not finite where only the engine knows them."""
    A = np.eye(3, 4)
    while (node := left(node)) is not None:
        L = np.column_stack((linear_of(node), np.array(node.base("translation"), dtype=object)))
        L = np.array([[_number(v) for v in row] for row in L])
        A = np.column_stack((L[:, :3] @ A[:, :3], L[:, :3] @ A[:, 3] + L[:, 3]))
        node = node.parent
    return A


def placed(way) -> np.ndarray:
    """The points of a way in the scene as they stand at this line; of one that a function makes, four that go with its node."""
    M, a = stands(way.node), np.vstack((np.zeros(3), np.eye(3))) if way.points is None else np.asarray(way.points, float)
    a = a if a.shape[1] == 3 else np.column_stack((a, np.zeros(len(a))))
    return a @ M[:, :3].T + M[:, 3]


def _number(v) -> float:
    v = fold(v)
    if not is_expr(v):
        return float(v)
    got = starts((v,))
    return math.nan if got is None else float(got[0])


__all__ = ["Begins", "placed", "stands", "starts"]

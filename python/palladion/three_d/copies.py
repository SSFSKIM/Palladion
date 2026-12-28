"""`Copies`: one thing, or a few, drawn once for each row of a table (C5; `core/tables.py`, package.fbs Copies)."""

from __future__ import annotations

import math
from contextvars import ContextVar

import numpy as np

from palladion import expr as X
from palladion.core import Copies as CopiesNode
from palladion.core import Group, Lines, Surface
from palladion.core.lighting import rows_as_it_starts
from palladion.core.timing import FLICKS_PER_SECOND
from palladion.expr import call_site
from palladion.mobject import bending
from palladion.mobject.collection import Group as Collection
from palladion.mobject.constant_points import mapped
from palladion.mobject.cuts import refuse_copied
from palladion.mobject.frame import is_live
from palladion.mobject.handle import Mobject, is_view
from palladion.mobject.owner import Owner
from palladion.mobject.values import point
from palladion.rows import Row, Rows, of_a_row

from .marks import Mark

_WORDS = {"place": ({"place"}, (3,), "a point a row"), "turn": ({"turn"}, (4,), "an angle about z, what P.turn gives, or a 3 by 3 rotation matrix"),
          "size": ({"number"}, (1, 3), "one number a row, or one along each axis"),
          "shown": ({"number", "whole"}, (1,), "true or false"), "which": ({"number", "whole"}, (1,), "a whole number a row, from 0")}
_LATER = {"delay": "how long after the others each begins", "speed": "how fast each one's time runs"}
_MAKING = ContextVar("copies_being_made", default=())
_MADE = False


def assemble(root) -> None:
    """When the shapes and their moves are known, make what stands inside other copies."""
    if _MADE:
        from .nested import assemble

        assemble(root)


def _refuse(code: str, message: str, fix: str | None = None):
    from palladion.ir.diagnostics import DiagnosticError

    raise DiagnosticError(code, message, *call_site(), fix=fix)


class _One(Owner):
    """A collection that is copied as one thing."""


class Copy:
    """One of the copies, to read: where it stands, `field[17].get_center()`. It is taken wherever a point is,
    `mark.always.move_to(field[17])`. Words stay beside it by `scene.camera.label(words, at=field[17])`, and the camera follows it by
    `look_at=field[17]`."""

    def __init__(self, copies: Copies, number):
        self._copies, self._number = copies, number

    def get_center(self) -> np.ndarray:
        """Where its row puts the thing's origin, at each moment, wherever the whole has been moved and turned to, and what bends the
        copies, if that was said before."""
        return self._place(bending.within(vars(self._copies).get("_real", self._copies)))

    def _place(self, bent: bool = True) -> np.ndarray:
        """`bent`: also where a line that is yet to come will have it bent."""
        copies = self._copies if is_view(self._copies) else self._copies.live
        node = copies._real.node
        if (loose := copies.node.__dict__.get("loose")) is not None:  # it is where the engine finds that it went
            place, at = loose.copied.columns[0], copies.rows._row(self._number)
            at = [copies.rows.table.cell(place, k, row=at) for k in range(3)]
        else:
            # As they are drawn by it, in a table that a copy of them may have to itself; points of light are drawn by the rows.
            name = ("place" if "place" in copies.rows.columns() else None) if copies._of_points else node.by["place"]
            row = (copies.rows if copies._of_points else copies.rows.of(node.table))[self._number]
            at = [0.0] * 3 if name is None else [row._read(name, k) for k in range(row._rows._column(name)[1])]
            if bent:
                one = bending.OfCopy(node, [*at, 0.0][:3])
                at = [one.read("translation", k) for k in range(3)]
            else:
                node.__dict__.setdefault("read_before_bent", call_site())
            if copies.rows.lies_on:  # its rows say where in the scene
                return point(at)
        world = [[node.read_world(4 * k + j, captured=copies._vs.captured) for k in range(4)] for j in range(3)]
        at = mapped(world, [*at, 0.0][:3])
        if (how := copies.__dict__.get("_rides")) is not None:
            from palladion.water.riding import carried

            at = carried(copies._real, how, list(at), world, copies.rows[self._number].size if "size" in copies.rows.columns() else None)
        return point(at)

    def __iter__(self):  # taken where a point is: `label.next_to(field[17])`
        return iter(self.get_center())

    def _stands_for(self) -> np.ndarray:
        return self.get_center()

    def __array__(self, dtype=None, copy=None) -> np.ndarray:
        return np.array(list(self), dtype=object if dtype is None else dtype)

    def __add__(self, other):
        return self.get_center() + other

    def __sub__(self, other):
        return self.get_center() - other

    __radd__ = __add__

    def __rsub__(self, other):
        return other - self.get_center()

    def __getattr__(self, name: str):
        if name.startswith("_") or not hasattr(Mobject, name) and not hasattr(Copies, name):
            raise AttributeError(name)
        _refuse("COPIES_INVALID", f"field[{self._number}].{name}: a copy is no object of its own, and only where it stands is read of it.",
                "What one copy has of its own is said by a column of its rows, tint=lambda r: P.expr.where(r.number == "
                f"{self._number}, P.RED, P.BLUE), and by the thing that is copied, lambda r: P.Sphere(color=r.tint).")


def stand(node: CopiesNode, which: int | None = None) -> tuple[np.ndarray, np.ndarray]:
    """How the copies of a node lie in its space: the turn and size of each, and its place, a row for each that is there; of the child `which` alone, where there are several. A TypeError where a function or samples say it."""
    def of(name: str, otherwise):
        if node.lies_on and name in ("place", "turn", "size"):  # where they stood on it; moved with it since, if they were
            return node.strewn_at if name == "place" else np.broadcast_to(np.asarray(otherwise, float), (node.table.rows, len(otherwise)))
        column = node.by[name]
        c = None if column is None else next(c for c in node.table.columns if c.name == column)
        if c is None:
            return np.broadcast_to(np.asarray(otherwise, float), (node.table.rows, len(otherwise)))
        if c.values is None:
            raise TypeError(f"the copies' {name!r} goes by a function or by samples")
        return c.values.astype(float)

    place, turn, size = of("place", (0.0,) * 3), of("turn", (0.0, 0.0, 0.0, 1.0)), of("size", (1.0,) * 3)
    shown = of("shown", (1.0,))[:, 0] >= 0.5
    if which is not None:
        shown = shown & (np.floor(of("which", (0.0,))[:, 0] + 0.5) == which)
    place, turn, size = place[shown], turn[shown], np.broadcast_to(size[shown], (int(shown.sum()), 3))
    return _linear(turn, size), place


def _is(value, number: int, same: bool = True):
    """Whether a row's number is `number` to the nearest, or isn't exactly: a bool, or 1 or 0 at each moment where it goes with time."""
    if is_live(value):
        return X.where(X.eq(X.floor(value + .5), float(number)), 1., 0.) if same else X.where(X.eq(value, float(number)), 0., 1.)
    return int(np.floor(float(value) + .5)) == number if same else float(value) != number


def _both(a, b):
    return b if a is True else a if b is True else False if a is False or b is False else a * b


def _linear(turn, size):
    """The linear map of each row. A turn's length makes no difference."""
    x, y, z, w = (turn / np.linalg.norm(turn, axis=1, keepdims=True)).T
    return np.array([[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)],
                     [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
                     [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]]).transpose(2, 0, 1) * size[:, None, :]


def _there(table, k: int):
    """Whether row `k` is there: always, at times, by the last sample before each moment (package.fbs, TableSamples), or, None, never."""
    seen = [there for s in table.samples for there in [s.rows is None or bool(np.isin(k, s.rows))] * s.count] or [True]
    if all(seen):
        return True
    if not any(seen):
        return None
    at = X.floor(table.read("value") * (FLICKS_PER_SECOND / table.step) + 1e-6)
    return X.sampled(X.SampledTable(0, len(seen) - 1, np.array(seen, float)), at)


_THIN_FROM = 256  # rows: of fewer each is somebody's
_COVERS = 0.5


def _sides(things: list, rows: Rows) -> list | None:
    """How long each of `things` is along its three axes, the shortest first; None where they are few, drawings, or follow a value."""
    if len(rows) < _THIN_FROM or any(not m._stands_in_space() for m in things):
        return None
    try:
        return [sorted(float(m.length_over_dim(k)) for k in range(3)) for m in things]
    except (TypeError, ValueError):  # it follows a value
        return None


def stand_close(sides: list | None, rows: Rows) -> bool:
    """Whether the copies stand so close that together they cover what they are on, as fur, grass, leaves and crowds do: then far ones
    may be drawn fewer and larger (package.fbs Copies.thins). Of stars, birds and what else stands apart each stays itself.
    `sides`: `_sides` of what is copied."""
    if sides is None:
        return False
    names = [c.name for c in rows.table.columns]
    sized = "size on it" if "size on it" in names else "size" if "size" in names and not rows.lies_on else None
    size = rows_as_it_starts(rows.table, [sized])[0] if sized is not None else np.ones((1, 1))
    place = rows.stood if rows.lies_on else rows.table.columns[names.index("place")].values if "place" in names else None
    if place is None and "place" in names:
        place = rows_as_it_starts(rows.table, ["place"])[0]
    if size is None or place is None or len(place) < 2:
        return False
    grid = place[:: len(place) // (1 << 18) + 1]
    low, wide = grid.min(0), float(np.ptp(grid, 0).max())
    area, n, at = math.inf, 1024, ((grid - low) * (1024 / max(wide, 1e-300))).astype(np.int64).clip(0, 1023)
    while n:  # as finely as each cell that anything is in still has some
        cells = np.unique(at[:, 0] << 20 | at[:, 1] << 10 | at[:, 2])
        if len(grid) >= 6 * len(cells):
            across = max(len(np.unique(cells & mask)) for mask in (0x3FFFFC00, 0x3FF003FF, 0xFFFFF))
            area = min(len(cells), 2 * across) * (wide / n) ** 2
            break
        n, at = n // 2, at // 2
    each = np.mean([s[1] * s[2] for s in sides]) * float(np.mean(np.abs(size).mean(1) ** 2))
    return bool(len(rows) * each >= _COVERS * area)


class Copies(Owner):
    """`Copies(P.Model("rock.glb"), rocks)`: a thing of the 3D scene, or a drawing, once for each row of `rows`. Tens of thousands
    cost a script hardly more than one, and of solids a frame too.

    Columns of these names say where each copy stands: `place`, `turn` (about the thing's own origin), `size`, `shown`, and,
    where a list of things is copied, `which` of them a row is, from 0. A function that makes the thing gives each copy a
    colour, a roughness, a metalness or a light of its own: `Copies(lambda r: P.Sphere(radius=.1, color=r.tint), rows)`.
    So may the thing bend by the row, each copy its own way, and in time:
    `Copies(lambda r: blade.copy().bent_by(lambda x, y, z: (x + r.lean*z*z, y, z)), field)`. Copies whose rows say the same in
    the columns that the bending reads are worked out once together.
    A point of light can be copied by hundreds, a sky of stars, sparks, on a drawing too:
    `Copies(lambda r: P.PointSource(strength=r.light, color=r.tint), stars)`.

    Copies of solids can themselves be copied. For a wood, make one tree:
    `leaves = Copies(lambda r: leaf(color=r.tint), P.Rows.on(crown, 20_000, tint=colors))`,
    then `Copies(P.Group(trunk, crown, leaves), places)`. The inner rows stand in that tree. The whole wood may
    move, and every tree have a different size and turn. Each function reads its own table; give the two
    functions different tables (use `rows.copy()` for the same numbers).

    Fixed inner rows become one mesh per surface, including a model's images and each leaf's own colour.
    The new meshes together may take up to 256 MiB. For a moving row, a roughness or emission per row, or
    `material=`, the inner things are written out separately (up to 4096 nodes per set, including a group per
    row and choice). A material's `at.own` follows each leaf as made, not the tree. For more of these, put
    the places in one table. Marks and lights inside the inner set are not drawn yet.

    A drawing is made the same way, `Copies(lambda r: P.Dot(color=r.tint, fill_opacity=r.dim), rows)`: any shape, text or group of
    them, on the plane. Later rows lie over earlier ones, all of them where the whole does among the other objects.

    The whole moves, turns and fades as one object. `field[17]` is one copy, by its row's number, to read where it is."""

    def __init__(self, thing, rows: Rows, *, key: str | None = None):
        global _MADE
        _MADE = True
        if not isinstance(rows, Rows):
            raise TypeError(f"Copies(thing, rows): rows are a P.Rows(place=...), not {type(rows).__name__}")
        if rows.table in _MAKING.get():
            _refuse("COPIES_INVALID", "Copies inside Copies: both functions have the same table, so a read of its row could mean either.",
                    "Give the inner copies rows.copy(), with the same columns and a table of their own.")
        made = thing
        if callable(thing) and not isinstance(thing, Mobject):
            token = _MAKING.set((*_MAKING.get(), rows.table))
            try:
                with of_a_row():
                    made = thing(Row(rows))
            finally:
                _MAKING.reset(token)
        things = list(made) if isinstance(made, (list, tuple)) else [made]
        if not things or not all(isinstance(m, Mobject) for m in things):
            raise TypeError("Copies(thing, rows): an object, a list of them, or a function of a row that makes one")
        names = rows.columns()
        for name, (kinds, widths, what) in _WORDS.items():
            if name in names:
                kind, width = rows._column(rows._by_name(name))
                if kind not in kinds or width not in widths:
                    _refuse("COPIES_INVALID", f"Copies: the rows' {name!r} is {what}, and here a {kind} of {width} numbers.")
        for name, what in _LATER.items():
            if name in names:
                _refuse("NOT_DRAWN_YET", f"Copies: a column named {name!r} will say {what}, which is not drawn yet.",
                        "Give a column that means something else another name; a thing that moves by a formula can take its row's "
                        "delay itself, place=lambda r: path(P.expr.time() - r.late).")
        if not any(name in names for name in _WORDS):
            _refuse("COPIES_INVALID", f"Copies: no column of the rows says where a copy stands; they have {', '.join(names)}.",
                    "Name one place=.")
        if len(things) > 1 and "which" not in names:
            _refuse("COPIES_INVALID", f"Copies: {len(things)} things, and no column says which of them a row is.",
                    "Give the rows which=, whole numbers from 0.")
        for m in things:
            refuse_copied(m)
        family = [h for m in things for h in m.get_family() if h.node is not None]
        for h in family:
            if isinstance(h, Copies) and h._of_points:
                _refuse("NOT_DRAWN_YET", "Copies of PointSource inside Copies cannot be drawn yet.",
                        "Give the PointSource one table with a row for every light.")
        if not any(isinstance(h.node, (Surface, Lines)) for h in family):
            for h in family:
                if isinstance(h, Mark):
                    h._by_rows(rows)
        self.rows = rows
        from .air import PointSource

        if all(isinstance(m, PointSource) for m in things):
            self._of_points = True
            node = Group(key=key, type_name="Copies")
            node.lies_on = rows.lies_on
            node.row_outlines = getattr(rows.table, "row_outlines", ())
            node.__dict__["_of_copies"] = True  # read as where they all are (timeline/script_state.py)
            super().__init__(node, *self._each(thing, made, things))
            return
        node = CopiesNode(rows.table, key=key, type_name="Copies", **{name: name for name in _WORDS if name in names})
        if rows.lies_on:  # they go by the thing, whatever is done to them (`strewn.stand`)
            node.by |= {w: rows._by_name(w) for w in ("place", "turn", "size")}
            node.lies_on, node.strewn_at = rows.lies_on, rows.stood
        node.sides = _sides(things, rows)
        node.thins = self._stands and stand_close(node.sides, rows)
        super().__init__(node, *(m if m.node is not None and not isinstance(m, Collection) else _One(Group(type_name="Thing"), m) for m in things))

    def _each(self, thing, made, things: list) -> list:
        """A point of light for each row, in a group that stands as the row says: the engine draws one at a time and not by a
        table, and has a list of them in no time."""
        out, names = [], self.rows.columns()
        for k in range(len(self.rows)):
            row, there = Row(self.rows, k), _there(self.rows.table, k)
            if there is None:
                continue
            ms = things
            if made is not thing:
                with_row = thing(row)
                ms = list(with_row) if isinstance(with_row, (list, tuple)) else [with_row]
            for n, m in enumerate(ms):
                seen = there
                if "which" in names:
                    seen = _both(seen, _is(row.which, n))
                elif n:
                    break
                if "shown" in names:
                    seen = _both(seen, _is(row.shown, 0, False))
                if seen is False:
                    continue
                node = Group(type_name="Copy")
                if "place" in names:
                    node.translation = tuple(row.place)
                if "turn" in names:
                    node.rotation = tuple(row.turn)
                if "size" in names:
                    node.scale = tuple(row.size) if isinstance(row.size, (tuple, np.ndarray)) else (row.size,) * 3
                if seen is not True:
                    node.visible = seen
                out.append(_One(node, m if made is not thing else m.copy()))
        return out

    def __getitem__(self, number) -> Copy:
        self.rows._row(number)
        return Copy(self, number)

    def __iter__(self):
        raise TypeError("copies are not gone through one by one: what differs from one to the next is a column of their rows")

    def __len__(self) -> int:
        return len(self.rows)

    _FOLLOWS = ("rows",)
    _spread = _of_points = False
    _stands = True  # whether where they stand is known as they are made (flow/settle.py says so of what flows)
    _inside = None  # by what is copied, the points that a call of `_across` has met

    def _across(self) -> float:
        """How wide what is copied is, along x or y, in the space where the rows stand."""
        self._inside = []
        try:
            super()._drawn_groups(False, True)
            ends = [[a[:, k] for a, off in groups if len(a) and a.dtype != object and off[k] is None] for groups in self._inside for k in (0, 1)]
            return max((float(max(a.max() for a in e) - min(a.min() for a in e)) for e in ends if e), default=0.0)
        finally:
            self._inside = None

    def _drawn_groups(self, anchors: bool, placed: bool = False) -> list:
        """What all copies reach: each thing's box, once for every row that has it."""
        if self._of_points:
            return super()._drawn_groups(anchors, placed)
        self._spread = True
        try:
            return super()._drawn_groups(anchors, placed)
        finally:
            self._spread = False

    def _member_groups(self, member, groups: list) -> list:
        if self._inside is not None:
            self._inside.append(groups)
            return []
        return super()._member_groups(member, self._everywhere(member, groups) if self._spread else groups)

    def _everywhere(self, member, groups: list) -> list:
        try:
            M, place = stand(self.node, [m is member for m in self._submobjects].index(True) if len(self._submobjects) > 1 else None)
        except TypeError:
            raise TypeError(f"{self!r}: its copies stand where a function or samples put them, so they have no one place or "
                            "size together: read one of them, field[17].get_center(), or place the whole by numbers") from None
        out = []
        for a, off in groups:
            if any(o is not None for o in off) or np.asarray(a).dtype == object:
                raise TypeError(f"{self!r}: what is copied follows a value, so the copies have no one size together")
            if len(a) and len(M):
                lo, hi = a.min(0), a.max(0)
                corners = np.array([[(lo, hi)[i >> k & 1][k] for k in range(3)] for i in range(8)])
                out.append(((np.einsum("nij,cj->nci", M, corners) + place[:, None]).reshape(-1, 3), off))
        return out


__all__ = ["Copies"]

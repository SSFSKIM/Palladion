"""`Flow`: things that go along a path (C3). `course.py` says how."""

from __future__ import annotations

import math
from dataclasses import replace
from functools import partial

import numpy as np

from palladion import expr as X
from palladion.core import Tracker
from palladion.core.nodes import Updater
from palladion.expr import Expr
from palladion.mobject import at_line
from palladion.mobject.frame import inverse
from palladion.mobject.handle import Mobject, is_view
from palladion.mobject.tracker import ValueTracker
from palladion.mobject.values import fold, is_expr, point
from palladion.rows import Row, Rows, of_a_row
from palladion.three_d.copies import Copies, Copy

from . import course as C
from .arrange import arrange
from .start import starts
from .ways import _refuse, ways

_TAKEN = ("place", "which")
_PIECES = 192  # in which a line is measured whose width changes
_SHARE, _DISTANCE, _PLACE, _ROW = 0, 1, 2, 5  # the parameters that stand for what a function of a place asks


def flows_in(thing) -> bool:
    """Whether what flows is of the 3D scene: it holds a surface."""
    from palladion.core import Surface

    stack = [m.node for m in thing.get_family() if m.node is not None]
    while stack:
        n = stack.pop()
        if isinstance(n, Surface):
            return True
        stack.extend(n.children)
    return False


class One(Copy):
    """One of what flows, to read: `cells[17]` is taken wherever a point is, the one where it is at each moment, which a label or
    the camera follows (`label.always.next_to(cells[17])`: from its middle on). `cells[flow.value]` is the one that a value names."""

    def _of(self, what: str) -> tuple:
        flow = self._copies  # or its view
        return flow.node.course.seat(flow.rows._row(self._number), what)

    def get_center(self) -> np.ndarray:
        return point(self._of("in the scene"))

    @property
    def share(self) -> Expr:
        """How far along its way it is, 0 at the start and 1 at the end."""
        return self._of("share")[0]

    @property
    def distance(self) -> Expr:
        """The same in scene units."""
        return self._of("distance")[0]


class Flow(Copies):
    """Things that flow along a path: cells in a vessel, charges in a wire, cars on a road, a signal down a nerve.

        cells = P.Flow(cell, along=vessel, count=200, speed=1.2)
        scene.add(vessel, cells)
        scene.play(cells.animate.set(speed=0))               # they slow down and stand where they are

    **The path**, `along=`: any object that draws a line (a shape, a plotted function, a `Curve3D`), the points of one, or several,
    in a group or a list. Each stroke is a way of its own; one that begins on another goes on from it in step, so what comes down
    a trunk goes into its branches. The path may move, turn, grow or change its shape: `speed` stays what it is in scene units,
    and each thing keeps its share of the way, so none of them jumps. On a closed line they go round for ever, on an open one
    they come in again at the start.

    **How many:** `count=` in all, or `gap=` scene units from one to the next; neither, and there are two of their own lengths
    between. They come evenly, or with `evenly=False` at random, no two on one another (`seed=` gives another order).
    `at=[0, .4, 1.1]` says how far from the start each is as the scene begins.

    **`speed=`**, scene units a second: a number, a value that changes, one a row, or a function: `speed=lambda c: .5 + c.share`.
    A function may go by the place and by the row and by a value, where it is their product. Below 0 they go backwards, and
    what does so from the start faces that way. It is the flow's own: `cells.animate.set(speed=.2)`.

    **`width=`** of the vessel, a number or a function of the place (`c.share`, `c.distance`, `c.place`), spreads them over it.
    As much flows through every part of it, so they are slower and closer where it is wide, and `speed` is that at its start.
    Where the line bends within a smaller radius than half the width, its inner side folds over itself and they crowd there.
    **`offset=`** is how far to the left of the line they go, in space also `(left, up)`: lanes.

    **How they stand:** `turn="along"` as a rigid thing whose ends are on the line; `"upright"` turned to where they go and
    otherwise level (in space); a number, or whatever a row's `turn` takes: `turn=0` is as the thing comes. `size=` and `shown=`
    are as in `P.Rows`. On an open line they grow in at the start and shrink out at its end over their own length; `grow=` says
    another length, and 0 is for a line whose ends are out of sight.

    **`full=False`**: none is under way when it comes on the scene, and the first leaves then. `flow.stop()`: no more leave, and
    those under way arrive; `flow.start()` opens it again.

    Any other name is a column of theirs, as in `P.Rows`, which the thing is made by: `P.Flow(lambda c: P.Dot(color=c.tint), ...,
    tint=colors)`. A function of one, `c`, reads those, `c.number`, `c.count`, and where it is: `c.share` (0 to 1) and
    `c.distance`. `cells[17]` is one of them, to follow: `label.always.next_to(cells[17])`, `scene.camera.set(look_at=cells[17])`.

    They stay on their path: a shift or a turn said of the flow itself moves none of them (move the path, or both in a
    group); a size makes each larger where it is."""

    def __init__(self, thing, along, *, count: int | None = None, gap: float | None = None, speed=1.0, at=None, evenly: bool = True,
                 seed: int = 0, width=None, offset=0.0, turn="along", size=1.0, shown=True, grow: float | None = None, full: bool = True,
                 key: str | None = None, **columns):
        for name in columns:
            if name in _TAKEN and name != "which":
                _refuse(f"Flow({name}=...): where each is, the line says.", "Its distance from the start is `at=`, that from the line `offset=`.")
        if (count is not None) + (gap is not None) + (at is not None) > 1:
            _refuse("Flow: count= says how many there are, gap= how far apart they are, at= where each of them is: one of the three.")
        if count is not None and (isinstance(count, bool) or int(count) != count or count < 1):
            _refuse(f"count={count!r}: how many things flow, a whole number from 1.")
        course = Course(self, along, dict(count=count, gap=gap, at=at, evenly=bool(evenly), seed=seed), speed, width, offset, turn,
                        size, shown, grow, bool(full), columns, thing)
        super().__init__(course.things, course.rows, key=key)
        course.settle(self)

    @property
    def _course(self) -> Course:
        return self.node.course

    # -- what is its own ------------------------------------------------------------------------------------------------------
    @property
    def speed(self):
        """Scene units a second along the line. A number or a value; to change it over time, `flow.animate.set(speed=.2)`."""
        return self._pace.value

    @speed.setter
    def speed(self, value) -> None:
        if self._course.fixed:
            _refuse(f"{self!r}: its speed is a function, which one number can't take the place of.", "Put a value into the function, "
                    "`speed=lambda c: flow.value * (1 + c.share)`, and change that.")
        self._give(self._pace, value)

    @property
    def leaving(self):
        """Whether they leave the start of the line, 1 or 0."""
        return self._leaving.value

    @leaving.setter
    def leaving(self, value) -> None:
        if is_expr(fold(value)):
            _refuse("leaving= is True or False, at a line of the script or in a play.")
        self._give(self._leaving, 1.0 if value else 0.0)

    def stop(self) -> Flow:
        """No more of them leave the start from here on, and those under way arrive. In a play, `cells.animate.set(leaving=False)`."""
        self.leaving = False
        return self

    def start(self) -> Flow:
        """They leave the start again."""
        self.leaving = True
        return self

    def _give(self, of: ValueTracker, value) -> Flow:
        """Gives a value of its own another number, at the line or in the play that says it."""
        if is_view(self):
            self._vs.view(of).set_value(value)
        else:
            at_line.stop(self)
            of.set_value(value)
        return self

    # -- one of them, and all --------------------------------------------------------------------------------------------------
    def __getitem__(self, number) -> One:
        self.rows._row(number)
        return One(self, number)

    def _drawn_groups(self, anchors: bool, placed: bool = False) -> list:
        """What all of them reach: their ways, as far aside as they go and as large as they are."""
        return self._course.reach(self)

    def _member_groups(self, member, groups: list) -> list:
        return super(Copies, self)._member_groups(member, groups)


class Course:
    """The tables and values of one `Flow` (`course.py`), on its node: a copy of it has its own (`copied`)."""

    def __init__(self, flow, along, how: dict, speed, width, offset, turn, size, shown, grow, full: bool, columns: dict, thing):
        self.along, self.how, self.full = along, how, full
        self.ways = ways(along)
        self.turn = turn
        self.gates: list = []
        self._thing(thing, columns)
        if turn not in ("along", "upright") if isinstance(turn, str) else False:
            _refuse(f"turn={turn!r}: \"along\" the line, \"upright\", or a turn as in P.Rows.", "0 leaves them as they are made.")
        if self.flat and (off := next((w for w in self.ways if not _on_the_plane(w)), None)) is not None:
            _refuse(f"{off.said} leaves the plane of the picture, and what flows is a drawing, which has no place in space.",
                    "Let a solid flow there, P.Sphere(radius=.1), or draw the line flat.")
        self.columns, self.own = columns, dict(size=size, shown=shown, offset=offset, turn=turn)
        if how["count"] is None and how["gap"] is None and how["at"] is None:  # as many as there are rows of a column
            how["count"] = next((len(v) for v in (*columns.values(), *self.own.values()) if isinstance(v, (list, np.ndarray)) and np.ndim(v)), None)
        self.width = width
        base, by_place, by_row = self._speed(speed)
        self.fixed = callable(speed) and not isinstance(speed, Expr)
        self.back = self._first(base) < 0
        self.pace = ValueTracker(base)
        half, slow = self._widths(width)
        reach = self.length / 2 if turn == "along" else 0.0
        self.wide = self.half is not None and any(x.op != X.Op.Param and x.has_time for x in X.leaves(self.half))
        self.searched = self.wide or any(w.formula is not None for w in self.ways)
        self.how_track = lambda s, d, p: slow(s, d, p) * by_place(s, d, p), by_place, half, reach, not self.flat
        self.tracks = [C.Track(w, *self.how_track, _PIECES if self.wide else None) for w in self.ways]
        grow = self.length if grow is None else fold(grow)
        if is_expr(grow) or not grow >= 0:
            _refuse(f"grow={grow}: over how much of an open line they grow in and shrink out, scene units, 0 or more.")
        self.placed = arrange(self.tracks, **how, size=self.length, size_across=self.across, width=width is not None, solid=not self.flat,
                              back=self.back, margin=max(1e-3, .05 * abs(self._first(base)) / float(self.tracks[0].slow[0])))
        self.by_row = by_row
        self._tables(grow)

    # -- what flows --------------------------------------------------------------------------------------------------------------
    def _thing(self, thing, columns: dict) -> None:
        """Measures what flows: made once by rows that say nothing yet of where they are."""
        self.make = thing if callable(thing) and not isinstance(thing, Mobject) else None
        made = thing
        if self.make is not None:
            first = {n: v for n, v in columns.items()}
            some = Rows(1 if all(callable(v) or np.ndim(v) == 0 or isinstance(v, str) for v in first.values()) else None,
                        **{"share": 0.0, "distance": 0.0, **first})
            with of_a_row():
                made = thing(Row(some))
        listed = list(made) if isinstance(made, (list, tuple)) else [made]
        if not listed or not all(isinstance(m, Mobject) for m in listed):
            _refuse("Flow(thing, along=...): an object, a list of them, or a function of a row that makes one; not "
                    f"{type(made).__name__}.")
        solid = {flows_in(m) for m in listed}
        if len(solid) > 1:
            _refuse("Flow: a drawing and a solid do not flow together.", "Let each flow by itself, along the same line.")
        self.flat = not solid.pop()
        sizes = [_extent(m) for m in listed]
        self.length, self.across = max(s[0] for s in sizes), max(s[1] for s in sizes)
        self.things = listed if self.make is None else thing

    # -- what an author says of a place, or of a row ---------------------------------------------------------------------------
    def _asked(self, fn, what: str, rows: bool) -> Expr:
        """`fn` of a place, or of a row at a place, as an expression of the parameters that stand for them."""
        place = [X.param(_PLACE + k) for k in range(3)]

        class At(C.Place):
            def __getattr__(at, name):  # noqa: N805
                if name.startswith("_"):
                    raise AttributeError(name)
                if not rows:
                    _refuse(f"{what} is a function of a place, which has share, distance and place, not {name!r}.")
                return self._ask(name)

        out = fn(At(X.param(_SHARE), X.param(_DISTANCE), place))
        if isinstance(out, (tuple, list, np.ndarray)):
            _refuse(f"{what} gives one number, not {len(out)}.")
        return X.lift(out)

    def _ask(self, name: str):
        k = self.asked.setdefault(name, len(self.asked))
        return X.param(_ROW + k)

    def _speed(self, speed) -> tuple:
        """The speed as a product: a value of the time, a function of the place (how much slower it is there), and a number a row."""
        still = lambda s, d, p: np.ones(np.shape(s))  # noqa: E731
        speed = fold(speed) if not callable(speed) or isinstance(speed, Expr) else speed
        if isinstance(speed, (list, tuple, np.ndarray)):
            a = np.asarray(speed, dtype=object).reshape(-1)
            if any(is_expr(fold(v)) for v in a):
                _refuse("speed= of a row each is a list of numbers.", "One value for all of them: `speed=lambda c: flow.value * c.pace, pace=[...]`.")
            return self._paced(a.astype(float))
        if not callable(speed) or isinstance(speed, Expr):
            if not is_expr(speed) and not (isinstance(speed, (int, float)) and math.isfinite(speed)):
                _refuse(f"speed={speed!r}: scene units a second along the line, a number, a value, a list of a row each, or a function.")
            return speed, still, None
        self.asked: dict[str, int] = {}
        e = self._asked(speed, "speed=", True)
        params = {x.index for x in X.leaves(e) if x.op == X.Op.Param}
        by_place, by_row, live = any(p < _ROW for p in params), bool(self.asked), e.has_time and any(x.op != X.Op.Param and x.has_time for x in X.leaves(e))
        if not by_place and not by_row:
            return e, still, None
        columns = self._numbers(self.asked) if by_row else []
        return self._product(e, by_place, columns, live, still)

    def _numbers(self, names) -> list:
        """The author's columns by those names, numbers a row; `number` and `count` too."""
        n = self.how["count"] or next((len(v) for v in self.columns.values() if np.ndim(v) and not isinstance(v, str)), None) \
            or (None if self.how["at"] is None else np.size(self.how["at"]))
        out = []
        for name in names:
            if name in ("number", "count") and n is None:
                _refuse(f"speed= goes by the row's {name}, and nothing says how many there are.", "Say count=.")
            v = np.arange(n) if name == "number" else n if name == "count" else self.columns.get(name)
            if v is None or callable(v):
                _refuse(f"speed= goes by the row's {name!r}, " + ("which is a function: it takes columns of numbers." if callable(v) else
                        f"and there is no such column: they have {', '.join(self.columns) or 'none'}."))
            out.append(np.broadcast_to(np.asarray(v, float), (n,)))
        return out

    def _paced(self, pace: np.ndarray) -> tuple:
        """A speed a row, as a speed for all and what each has of it."""
        if all(self.how[k] is None for k in ("count", "gap", "at")):
            self.how["count"] = len(pace)
        if not np.isfinite(pace).all():
            _refuse("speed= of a row each: finite numbers.")
        top = float(pace[np.argmax(np.abs(pace))]) or 1.0
        return top, lambda s, d, p: np.ones(np.shape(s)), pace / top

    def _product(self, e: Expr, by_place: bool, columns: list, live: bool, still) -> tuple:
        """Takes `e` apart, a function of the place, the row and the time, into its three factors, or refuses."""
        def at(share, distance, place, rows, seed):
            """Its value at places by rows, with some state `seed` of all that it follows."""
            shape = np.broadcast(share, *(rows or [0.0])).shape
            params = [np.broadcast_to(v, shape) for v in (share, distance, *place)] + [np.broadcast_to(r, shape) for r in rows]
            return np.broadcast_to(_numbers_of(e, params, seed), shape)

        rng = np.random.default_rng(1)
        d = np.concatenate(([0.0], rng.uniform(0, 1, 6)))
        way = C._made(self.ways[0]) if self.ways[0].points is None else self.ways[0].points
        some = C.even(np.linspace(0, 1, len(way)), way, d)
        k = np.concatenate(([0], rng.integers(0, len(columns[0]), 6))) if columns else np.zeros(1, int)
        rows = [c[k][None, :] for c in columns]
        seeds = range(4) if live else (0,)
        v = np.stack([at(d[:, None], 5 * d[:, None], [some[:, j, None] for j in range(3)], rows, s) for s in seeds])
        if not np.isfinite(v).all():
            _refuse("speed= is not finite somewhere along the line.")
        i, j, m = np.unravel_index(int(np.argmax(np.abs(v))), v.shape)
        top = v[i, j, m]
        if not top:
            _refuse("speed= is 0 everywhere.")
        whole = v[:, j, m][:, None, None] * v[i, :, m][None, :, None] * v[i, j, :][None, None, :] / top**2
        if np.abs(whole - v).max() > 1e-9 * abs(top):
            both = [n for n, there in (("where a thing is", by_place), ("which one it is", bool(columns)), ("a value that changes", live)) if there]
            _refuse(f"speed= goes by {' and '.join(both)}, and not as a product of them, so how far each has gone is no formula of the time.",
                    "Write it as one times the other, `speed=lambda c: flow.value * (1 + c.share)`. A vessel whose width changes "
                    "is `width=`, which may follow a value.")
        seed = list(seeds)[i]
        here = [d[j], 5 * d[j], *some[j]]
        base = e
        if by_place or columns:
            base = X.substitute((e,), {**{p: float(x) for p, x in enumerate(here)}, **{_ROW + q: float(c[k[m]]) for q, c in enumerate(columns)}})[0]
        base = fold(base)
        one = [c[k[m]] for c in columns]

        def slower(s, far, p):  # against how fast it is at the place taken for `base`
            got = at(np.asarray(s, float), np.asarray(far, float), [np.asarray(p)[..., q] for q in range(3)], one, seed)
            with np.errstate(divide="ignore"):
                return top / got

        pace = None
        if columns:
            pace = at(here[0], here[1], here[2:], [c for c in columns], seed) / top
            if all(self.how[k] is None for k in ("count", "gap", "at")):
                self.how["count"] = len(pace)
        return base, slower if by_place else still, pace

    def _widths(self, width) -> tuple:
        """Half the width at places, None without one; and how much slower than at the start it is there."""
        self.half = None
        if width is None:
            return None, lambda s, d, p: np.ones(np.shape(s))
        width = fold(width) if not callable(width) or isinstance(width, Expr) else width
        if not callable(width) or isinstance(width, Expr):
            if not is_expr(width) and not (isinstance(width, (int, float)) and width > 0):
                _refuse(f"width={width!r}: how wide the way is, scene units above 0, or a function of the place.")
            e = X.lift(width)
        else:
            e = self._asked(width, "width=", False)
        self.half = e / 2
        power = 1 if self.flat else 2

        def half(s, d, p):
            params = [np.asarray(v, float) for v in (s, d, *(np.asarray(p)[..., q] for q in range(3)))]
            got = _numbers_of(self.half, params, None)
            if got is None:
                got = _numbers_of(self.half, params, 0)
            return np.broadcast_to(got, np.shape(s))

        return half, lambda s, d, p: (half(s, d, p) / half(s[:1], d[:1], np.asarray(p)[:1])) ** power

    def _first(self, base) -> float:
        """The speed as the scene begins; one that only the engine knows counts as forwards."""
        if not is_expr(base):
            return float(base)
        got = starts((base,))
        return 1.0 if got is None or not np.isfinite(got[0]).all() else float(got[0])

    # -- the tables --------------------------------------------------------------------------------------------------------------
    def _tables(self, grow: float) -> None:
        t, n = self.tracks, len(self.tracks)
        many = [k.samples + 1 for k in t]
        first = np.cumsum([0, *many])[:-1]
        stack = lambda name: np.concatenate([getattr(k, name) for k in t])  # noqa: E731
        self.first = [int(f) for f in first]
        track = {"place": stack("place"), "ahead": stack("ahead").astype(np.float32), "share": stack("share"), "distance": stack("distance")}
        if not self.flat:
            track["up"] = stack("up").astype(np.float32)
        if self.half is not None:
            track["half"] = stack("half")
        if self.searched:
            track |= {"made at": track["place"].copy(), "slow": stack("slow"), "apart": stack("apart")}
        per = np.array([k.length / k.long for k in t])
        joined, closed = self.placed.joined, np.array([k.way.closed for k in t])
        ends = np.where(closed[:, None] | joined, 0.0, grow * per[:, None])
        ends = np.minimum(ends, np.array([k.length for k in t])[:, None] / 2)
        self.grows = bool(ends.any())
        phase = self.placed.phase
        roads = {"first": first, "pieces": np.array([k.samples for k in t]), "length": np.array([k.length for k in t]),
                 "period": self.placed.period, "ins": ends[:, 0], "outs": ends[:, 1], "opens": phase, "gone": np.zeros(n), "closed": closed.astype(float),
                 "total": np.zeros(n), "long": np.array([k.long for k in t]), "own": np.ones(n), "across": np.zeros((n, 4)), "along": np.zeros((n, 4)), "high": np.zeros((n, 4))}
        self.track, self.roads = Rows(sum(many), **track), Rows(n, **roads)
        self.steps, self.eased = self.placed.group.tolist(), [1.0] * n
        self.gones, self.goings, self.totals = [], [], []
        if self.searched:
            self._totals()
        self._rows()

    def _totals(self) -> None:
        while len(self.totals) < len(self.tracks):
            self.totals.append(self._tracker("FlowLength"))
        for k, n in enumerate(self.totals):
            n.value = C.length(self.tracks[k].samples, self._ends(k, 2 if self.flat else 3))

    def _rows(self) -> None:
        p, own = self.placed, self.own
        n = len(p.way)
        named = {"way": p.way.astype(np.int32), "begins": p.begins}
        if p.across is not None:
            named["aside"] = p.across
        if self.by_row is not None:
            if len(self.by_row) != n:
                _refuse(f"speed= has {len(self.by_row)} rows, and {n} things flow.")
            named["pace"] = self.by_row
        for name in ("size", "shown", "offset", "turn"):
            v = own[name]
            if isinstance(v, str):
                continue
            plain = np.ndim(v) == 0 and not callable(v) and not is_expr(fold(v))
            if name == "offset" and plain and v == 0 or name in ("size", "shown") and plain and v == 1:
                continue
            if is_expr(fold(v)) if np.ndim(v) == 0 and not callable(v) else False:
                v = lambda c, v=v: v  # noqa: E731
            if name == "offset" and isinstance(v, tuple) and len(v) == 2 and n != 2:
                v = np.broadcast_to(np.asarray(v, float), (n, 2)) if not any(is_expr(fold(q)) for q in v) else (lambda c, v=v: v)
            named["turn" if name == "turn" else f"own {name}"] = v
        for name, v in self.columns.items():
            if np.ndim(v) and not isinstance(v, str) and len(v) != n and not (np.ndim(v) == 1 and len(v) in (2, 3, 4) and not isinstance(v[0], str)):
                _refuse(f"{name}= has {len(v)} rows, and {n} things flow.", None if self.how["count"] else "count= says how many flow.")
        formulas = {"gone so far": self._gone, "share": self._share, "distance": self._distance,
                    "in the scene": self._in_scene, "place": self._place, "size": self._size, "shown": self._shown}
        if self.searched:
            formulas["found"] = self._found
        if "turn" not in named:
            formulas["turn"] = self._turned
        self.formulas = formulas
        self.frame = _frames(self.flat)
        self.rows = Rows(n, **{(f"its {k}" if k in ("way", "begins", "aside", "pace") else k): v for k, v in named.items()}, **self.columns, **formulas)

    # each formula is of the row `c`; `getattr(c, "its way")` is a column that an author does not see
    def _way(self, c):
        return self.roads[0 if len(self.tracks) == 1 else getattr(c, "its way")]

    def _gone(self, c) -> tuple:
        """How far along its way it is, in the way's measure; what `gone` was when it came in; and, where the samples stand
        still, the one before it and its share of the way to the next."""
        w = self._way(c)
        raw = getattr(c, "its begins") + w.gone * (getattr(c, "its pace") if self.by_row is not None else 1.0) * (-1.0 if self.back else 1.0)
        turns = X.floor(raw / w.period)
        far = raw - turns * w.period
        came = turns * w.period - getattr(c, "its begins")
        if self.by_row is not None and (self.by_row < 0).any():  # those that go the other way come in at the end
            came = came + X.where(getattr(c, "its pace") < 0, w.length, 0.0)
        at = X.minimum(w.length, far)
        at = w.length - at if self.back else at
        if self.searched:
            return far, came, at
        x = at / w.length * w.pieces
        k = X.floor(X.minimum(x, w.pieces - .5))
        return far, came, w.first + k, x - k

    def _share(self, c):
        """Of the line as it is now, of which a value may make one part longer and not another."""
        if any(t.way.formula is not None for t in self.tracks):
            return getattr(c, "found")[2] / X.maximum(self._way(c).own, 1e-300)
        return self._on("share", c)

    def _distance(self, c):
        return getattr(c, "share") * self._way(c).long

    def _on(self, name: str, c):
        """A column of the samples where the thing is."""
        if name == "ahead" and any(w.formula is not None for w in self.ways):
            return self._ahead(c)
        got = getattr(c, "found") if self.searched else getattr(c, "gone so far")[2:]
        a, b = getattr(self.track[got[0]], name), getattr(self.track[got[0] + 1], name)
        if isinstance(a, np.ndarray):
            return [x + (y - x) * got[1] for x, y in zip(a, b, strict=True)]
        return a + (b - a) * got[1]

    def _ahead(self, c) -> list:
        """Where a line that changes its shape goes: from a thing's own end to its other, both on the line."""
        w, (i, f, _) = self._way(c), getattr(c, "found")
        a, b = self.track[i].place, self.track[i + 1].place
        dims = range(2 if self.flat else 3)
        piece = X.maximum(X.sqrt(C.square([b[k] - a[k] for k in dims])), 1e-9)
        by = X.clip(max(self.length / 2, 1e-3) / piece, .01, w.pieces / 4)
        x = i - w.first + f

        def at(x):
            x = X.where(w.closed > .5, x - w.pieces * X.floor(x / w.pieces), X.clip(x, 0.0, w.pieces)) if any(t.way.closed for t in self.tracks) else X.clip(x, 0.0, w.pieces)
            k = X.floor(X.minimum(x, w.pieces - .5))
            p, q = self.track[w.first + k].place, self.track[w.first + k + 1].place
            return [p[d] + (q[d] - p[d]) * (x - k) for d in range(3)]

        return [q - p for p, q in zip(at(x - by), at(x + by), strict=True)]

    def _basis(self, c) -> tuple:
        """In the scene: the point of the line, the way it goes there, its left and its up."""
        w = self._way(c)
        M = [w.across, w.along] if self.flat else [w.across, w.along, w.high]
        p, d = self._on("place", c), self._on("ahead", c)
        dims = range(2 if self.flat else 3)
        return C.stood(M, [p[k] for k in dims], [d[k] for k in dims], None if self.flat else [self._on("up", c)[k] for k in dims])

    def _in_scene(self, c) -> tuple:
        at, _, left, up = self._basis(c)
        left_by, up_by = 0.0, 0.0
        if "own offset" in self.rows_said(c):
            v = getattr(c, "own offset")
            left_by, up_by = (v[0], v[1]) if isinstance(v, (tuple, np.ndarray)) else (v, 0.0)
        if self.half is not None:
            half, q = self._on("half", c), getattr(c, "its aside")
            left_by = left_by + half * (q if self.flat else q[0])
            up_by = up_by if self.flat else up_by + half * q[1]
        out = [a + left_by * b for a, b in zip(at, left, strict=True)]
        if up is not None and not (not is_expr(up_by) and up_by == 0):
            out = [a + up_by * b for a, b in zip(out, up, strict=True)]
        return (*out, 0.0)[:3]

    def _found(self, c) -> tuple:
        """Where the thing is among the samples, found by going along them: of a line whose shape or width changes. The sample
        before it, its share of the way to the next, and how far from the start that is, by the line as it is now."""
        w, at = self._way(c), getattr(c, "gone so far")[2]
        dims = 2 if self.flat else 3
        if isinstance(c, _Told):  # one thing outside the table, where a loop reads no table: by the way's own points
            each = [C.along(t.samples, t.samples, at / t.length * self.totals[k].read("value"), self._ends(k, dims)) for k, t in enumerate(self.tracks)]
            i, share, far = (_among(getattr(c, "its way"), [e[j] for e in each]) for j in range(3))
            return w.first + i, share, far
        samples = self.track

        def ends(j):
            q = samples[w.first + j]
            return [q.place[d] for d in range(dims)], q.slow

        i, share, far = C.along(max(t.samples for t in self.tracks), w.pieces, at / w.length * w.total, ends)
        return w.first + i, share, far

    def _ends(self, k: int, dims: int):
        """Of a way's samples by number, where each is and how slow it goes there, without a table."""
        points, n = self._sample(k), self.tracks[k].samples
        return lambda j: (points(j / n)[:dims], self._slow(k, j / n))

    def _sample(self, k: int):
        """The way's own points, of a share of its samples."""
        t = self.tracks[k]
        if t.way.formula is not None:
            return lambda u: tuple(map(X.lift, t.way.formula(u)))
        table = X.SampledTable(0, 1, t.place)
        return lambda u: tuple(X.sampled(table, u, d) for d in range(3))

    def _halved(self, k: int, u) -> Expr:
        """Half the width at a share of the samples, as it is now."""
        t = self.tracks[k]
        share, far = (X.sampled(X.SampledTable(0, 1, v), u) for v in (t.share, t.distance))
        M = C.world(t.way.node)
        p = self._sample(k)(u)
        place = [C._dot(M[r][:3], p) + M[r][3] for r in range(3)]
        return X.substitute((self.half,), {_SHARE: share, _DISTANCE: far, **{_PLACE + d: X.lift(place[d]) for d in range(3)}})[0]

    def _slow(self, k: int, u) -> Expr | float:
        """How much slower it goes there than at the start."""
        t = self.tracks[k]
        if not self.wide:
            return X.sampled(X.SampledTable(0, 1, t.slow), u) if np.ptp(t.slow) else float(t.slow[0])
        ratio = self._halved(k, u) / self._halved(k, X.const(0.0))
        by = X.sampled(X.SampledTable(0, 1, t.apart), u) if np.ptp(t.apart) else float(t.apart[0])
        return by * (ratio if self.flat else ratio * ratio)

    @staticmethod
    def rows_said(c) -> list:
        return [k.name for k in c._rows.table.columns] + list(c._rows._formulas)

    def _place(self, c) -> tuple:
        """In the coordinates of the flow's own node, whose place and turn therefore move nothing."""
        p, f = getattr(c, "in the scene"), self.frame
        d = [p[k] - f.to[k] for k in range(2 if self.flat else 3)]
        return (*(C._dot(row, d) for row in f.back), 0.0)[:3]

    def _turned(self, c) -> tuple:
        _, go, left, up = self._basis(c)
        sign = -1.0 if self.back else 1.0
        if self.by_row is not None and (self.by_row < 0).any():
            sign = X.where(getattr(c, "its pace") < 0, -sign, sign)
        f = self.frame
        if self.flat:
            if self.turn == "upright":
                go, sign = (X.const(1.0), X.const(0.0)), 1.0
            x, y = C.unit([sign * C._dot(row, go) for row in f.back])
            return 0.0, 0.0, X.where(y < 0, -1.0, 1.0) * X.sqrt(X.maximum(0.0, (1 - x) / 2)), X.sqrt(X.maximum(0.0, (1 + x) / 2))
        if self.turn == "upright":
            go = C.unit([go[0], go[1], X.const(0.0)])
            up = [X.const(0.0), X.const(0.0), X.const(1.0)]
        go = [sign * v for v in go]
        go, up = (C.unit([C._dot(row, v) for row in f.back]) for v in (go, up))
        left = C.unit(C.cross(up, go))
        return C.quaternion(go, left, C.cross(go, left))

    def _size(self, c):
        own = getattr(c, "own size") if "own size" in self.rows_said(c) else 1.0
        if not self.grows:
            return own
        w, far = self._way(c), getattr(c, "gone so far")[0]

        def rise(x, over):
            t = X.minimum(X.maximum(X.where(over > 0, x / X.where(over > 0, over, 1.0), 1.0), 0.0), 1.0)
            return t * t * (3 - 2 * t)

        g = X.minimum(rise(far, w.ins), rise(w.length - far, w.outs))
        return tuple(g * v for v in own) if isinstance(own, (tuple, np.ndarray)) else g * own

    def _shown(self, c):
        w, (far, came, *_) = self._way(c), getattr(c, "gone so far")
        there = far <= w.length
        if "own shown" in self.rows_said(c):
            own = getattr(c, "own shown")
            there = X.logical_and(there, X.lift(own) >= .5)
        if self.full and not self.gates:
            return there
        lag = came - w.opens  # how far had been gone when it left the start
        if self.by_row is not None:
            pace = getattr(c, "its pace")
            lag = X.where(X.eq(pace, 0.0), -1.0, lag / X.where(X.eq(pace, 0.0), 1.0, pace))
        if not self.full:
            there = X.logical_and(there, lag >= -1e-6)
        for k in range(len(self.gates)):
            shut, opened = getattr(w, f"shut {k}"), getattr(w, f"opened {k}")
            there = X.logical_and(there, X.logical_not(X.logical_and(lag > shut + 1e-6, lag < opened - 1e-6)))
        return there

    # -- as the whole is made ----------------------------------------------------------------------------------------------------
    def settle(self, flow: Flow) -> None:
        """The values of its own, and the frame of its node, once there is one."""
        from . import settle

        settle._ANY[0] = True
        flow.node.course = self
        flow._pace, flow._leaving = self.pace, ValueTracker(1.0)
        flow.add(flow._pace, flow._leaving)
        self.values, self.seats = (flow._pace.node, flow._leaving.node), {}
        self.updaters = [Updater(), Updater()]  # in whose place of a frame's steps it is found how far has been gone, and what is held of it
        self.lay()
        for gone, longer in self.gones:
            gone.value = (fold(self.pace.node.read("value") * X.time() / longer), 0.0)


    def lay(self, still=lambda node: False) -> None:
        """Writes the columns that follow the path: where its nodes stand, how far has been gone, and the samples of a line whose
        shape or width changes. A node that `still` says never moves is written as it stands."""
        t, row = self.tracks, X.param(0)
        dims = 2 if self.flat else 3
        worlds = [w.base.tolist() if w.node is None or still(w.node) and np.isfinite(w.base).all() else C.world(w.node) for w in self.ways]
        for r, name in enumerate(("across", "along", "high")[:dims]):
            C.put(self.roads, name, formula=[_among(row, [M[r][c] for M in worlds]) for c in range(4)])
        groups = self.groups(worlds)
        C.put(self.roads, "gone", formula=[_among(row, [groups[g][0].read("value") for g in self.group])])
        C.put(self.roads, "long", formula=[_among(row, [fold(k.long * n) for k, n in zip(t, self.longer, strict=True)])])
        if not self.searched:
            return
        C.put(self.roads, "own", formula=[_among(row, [n.read("value", 1) for n in self.totals])])
        C.put(self.roads, "total", formula=[_among(row, [n.read("value") for n in self.totals])])
        first, table = self.first, self.track.table
        road = _where(row, first)
        share = [(row - float(f)) / k.samples for f, k in zip(first, t, strict=True)]
        made = [table.read("made at", d) for d in range(3)]
        shape = [tuple(map(X.lift, w.formula(u))) if w.formula is not None else made for w, u in zip(self.ways, share, strict=True)]
        if any(w.formula is not None for w in self.ways):
            C.put(self.track, "place", formula=[_among(road, [p[d] for p in shape]) for d in range(3)])
        if self.wide:
            here = [table.read("place", d) for d in range(3)]
            place = [_among(road, [C._dot(M[r][:3], here) + M[r][3] for M in worlds]) for r in range(3)]
            half = X.substitute((self.half,), {_SHARE: table.read("share"), _DISTANCE: table.read("distance"),
                                               **{_PLACE + d: X.lift(place[d]) for d in range(3)}})
            C.put(self.track, "half", formula=half)
            ratio = table.read("half") / table.read("half", row=_among(road, [float(f) for f in first]))
            C.put(self.track, "slow", formula=[table.read("apart") * (ratio if self.flat else ratio * ratio)])

    def groups(self, worlds=None) -> list:
        """The trackers of how far has been gone, each with how much longer its ways are than they were made. Ways that go on
        from one another share one, so that they stay in step, and so do those that change alike."""
        if worlds is None:
            return self.gones
        longer, self.group, self.gones, self.longer = {}, [], [], []  # `longer`: how many times as long each way is now
        joined = {}
        for k, (t, M) in enumerate(zip(self.tracks, worlds, strict=True)):
            by = grown = fold(C.grown(t, M))
            if self.searched:
                measure, own = (self.totals[k].read("value", j) for j in range(2))
                by = fold(grown * measure * (t.unit / t.length))
                grown = grown if t.way.formula is None else fold(grown * own * (t.unit / t.long))
            self.longer.append(grown)
            at = self.steps[k]
            g = joined.get(at)
            if g is None:
                g = longer.get(by if is_expr(by) else float(by) * self.eased[k])
            if g is None:
                g = len(self.gones)
                while len(self.goings) <= g:
                    self.goings.append(self._tracker("FlowGone"))
                self.gones.append((self.goings[g], by * self.eased[k]))
            joined[at] = longer[by if is_expr(by) else float(by) * self.eased[k]] = g
            self.group.append(g)
        return self.gones

    def _tracker(self, name: str) -> Tracker:
        t = Tracker(type_name=name)
        t.value = (0.0, 0.0)
        return t

    def shut(self, gates: list) -> None:
        """`gates`: from where to where on the way gone none has left, by group of ways; the second None where it stays shut."""
        if not gates and not self.gates:
            return
        self.gates, sign = gates, -1.0 if self.back else 1.0
        for k, (a, b) in enumerate(gates):
            for name, by in ((f"shut {k}", a), (f"opened {k}", b)):
                C.put(self.roads, name, formula=[_among(X.param(0), [sign * by[g] if by else 1e30 for g in self.group])])
        with of_a_row():
            C.put(self.rows, "shown", formula=[X.where(self._shown(Row(self.rows)), 1.0, 0.0)])

    # -- a path that an edit has changed, and a copy -------------------------------------------------------------------------------
    def refresh(self) -> None:
        """Takes the path as it is now: an edit of its points since the flow was made has moved, turned or sized it."""
        now = ways(self.along)
        if all(_same(a, b) for a, b in zip(now, self.ways, strict=False)) and len(now) == len(self.ways):
            self.ways = now  # its node may stand elsewhere
            return
        if len(now) != len(self.ways) or [w.closed for w in now] != [w.closed for w in self.ways] or any(
                (a.formula is None) != (b.formula is None) for a, b in zip(now, self.ways, strict=True)):
            _refuse(f"{self.ways[0].said} has another line than when the flow along it was made.", "Make the flow after the path is as it shall be.")
        old, self.ways = self.tracks, now
        self.tracks = [C.Track(w, *self.how_track, t.samples) for w, t in zip(now, old, strict=True)]
        self.eased = [e * a.long / b.long for e, a, b in zip(self.eased, self.tracks, old, strict=True)]
        for name in ("made at" if self.searched else "place", "ahead", *([] if self.flat else ["up"])):
            a = np.concatenate([getattr(t, "place" if name == "made at" else name) for t in self.tracks])
            C.put(self.track, name, values=a if name in ("place", "made at") else a.astype(np.float32))
        if self.searched:
            C.put(self.track, "place", values=np.concatenate([t.place for t in self.tracks]))
            self._totals()

    def copied(self, node, memo: dict) -> None:
        """Gives `node`, the copy of its flow's, values and tables of its own, and the copy of the path where that was copied
        with it. `memo`: the copies by the id of what they are of; asked again where more of them are made."""
        new = object.__new__(Course)
        new.__dict__.update(self.__dict__)
        own = {}
        for name in ("track", "roads", "rows"):
            rows = object.__new__(Rows)
            rows.__dict__.update(getattr(self, name).__dict__)
            own[id(rows.table)] = rows.table = rows.table.copy()
            setattr(new, name, rows)
        for n in (*self.goings, *self.totals, *self.frame.nodes):
            own[id(n)] = n.copy()
        both = {**memo, **own}
        for t in (new.track.table, new.roads.table, new.rows.table):
            t.columns = tuple(replace(c, formula=C.under(c.formula, both)) if c.formula else c for c in t.columns)
        new.goings, new.totals = [own[id(n)] for n in self.goings], [own[id(n)] for n in self.totals]
        new.gones = [(own[id(n)], C.under((by,), both)[0] if is_expr(by) else by) for n, by in self.gones]
        for n in (*new.goings, *new.totals):
            n.value = C.under(n.base("value"), both)
        new.frame = self.frame.again(own)
        new.along = _copied(self.along, memo)
        if any(w.node is not None and id(w.node) in memo for w in self.ways):
            new.ways = ways(new.along)
        new.values = tuple(memo.get(id(n), n) for n in self.values)
        new.seats, new.updaters = {}, [Updater(), Updater()]
        for (_, what), (row, width, nodes) in self.seats.items():
            row = C.under((row,), both)[0] if is_expr(row) else row
            nodes = [memo.setdefault(id(n), n.copy()) for n in nodes]
            new.seats[id(row) if is_expr(row) else row, what] = row, width, nodes
            new._goes(what, nodes)
        new.formulas = {n: getattr(new, fn.__name__) if getattr(fn, "__self__", None) is self else fn for n, fn in self.formulas.items()}
        node.course, node.table = new, new.rows.table
        for v in list(memo.values()):
            if isinstance(v, Flow) and v.node is node:
                v.rows = new.rows
        stack = list(node.children)
        while stack:  # what flows reads its row
            n = stack.pop()
            said = n.stated_properties()
            if any(isinstance(v, tuple) and any(map(is_expr, v)) for v in said.values()):
                n.replace_stated_properties({k: C.under(v, {id(self.rows.table): new.rows.table}) if isinstance(v, tuple) and any(map(is_expr, v)) else v
                                             for k, v in said.items()})
            stack.extend(n.children)

    def seat(self, row, what: str) -> tuple:
        """What a row's thing has of `what`, one of `formulas`, as values of its own that anything of the scene may follow: said
        again when the package is written, by the path as it is then. `row`: its number, or an expression."""
        at = (id(row) if is_expr(row) else row, what)
        if at not in self.seats:
            v = self._told(row, what)
            self.seats[at] = row, len(v), [self._tracker("FlowPlace") for _ in v[::2]]
            self._goes(what, self.seats[at][2])
            self.reseat(at)
        _, width, nodes = self.seats[at]
        flat = self.flat and what == "in the scene"
        return tuple(0.0 if flat and k == 2 else nodes[k // 2].read("value", k % 2) for k in range(width))

    def _goes(self, what: str, nodes: list) -> None:
        """Has the values of where a thing is say that it goes with the line, whose points an edit of a group moves
        (`mobject/together.py`)."""
        def goes_with(moved: set, k: int):
            if all(w.of is not None and id(w.of) in moved for w in self.ways):
                read = self.ways[0].node.read_world
                return (read(12 + 2 * k), read(13 + 2 * k) if k == 0 else 0.0)

        if what == "in the scene":
            for k, n in enumerate(nodes):
                n.goes_with = partial(goes_with, k=k)

    def _told(self, row, what: str) -> tuple:
        c, fn = _Told(self, row), self.formulas.get(what)
        v = getattr(c, what) if fn is None else fn(c)
        return tuple(X.where(x, 1.0, 0.0) if X.lift(x).type == X.Type.Bool else x for x in (v if isinstance(v, (tuple, list)) else (v,)))

    def places(self) -> list:
        """The values that `seat` has made."""
        return [n for _, _, nodes in self.seats.values() for n in nodes]

    def reseat(self, *which) -> None:
        for at in which or self.seats:
            row, _, nodes = self.seats[at]
            v = (*self._told(row, at[1]), 0.0)
            for k, n in enumerate(nodes):
                n.value = v[2 * k:2 * k + 2]

    # -- reads ---------------------------------------------------------------------------------------------------------------------
    def reach(self, flow) -> list:
        """The corners of a box about the ways and all that goes along them, in the coordinates that `flow` is drawn in."""
        aside = max(self.length, self.across) / 2
        v = self.own["offset"]
        aside += 0 if callable(v) or any(is_expr(fold(x)) for x in np.ravel(np.asarray(v, dtype=object))) else float(np.abs(np.asarray(v, float)).max())
        out = []
        for t, w in zip(self.tracks, self.ways, strict=True):
            p = t.place
            side = aside + (0.0 if t.half is None else float(t.half.max()) - self.across / 2)
            lo, hi = p.min(0), p.max(0)
            grow = np.array([side, side, 0.0 if self.flat else side])
            if w.node is not None:
                M = w.base[:, :3] if np.isfinite(w.base).all() else np.eye(3)
                size = np.maximum(np.linalg.norm(M, axis=0), 1e-9)
                grow = grow / size
            lo, hi = lo - grow, hi + grow
            corners = np.array([[(lo, hi)[i >> k & 1][k] for k in range(3)] for i in range(4 if self.flat else 8)])
            out.extend(self._stood(w, corners))
        return out

    @staticmethod
    def _stood(w, corners: np.ndarray) -> list:
        """Points of a way's own coordinates in the scene."""
        from palladion.mobject.frame import frame_of
        from palladion.mobject.membership import to_scene

        none = (None, None, None)
        if w.of is None:
            return [(corners, none)]
        return to_scene(w.of, frame_of(w.of).map_groups([(corners, none)]))


def _numbers_of(e: Expr, params: list, seed: int | None):
    """`e` over arrays of its parameters, with what it follows as the scene starts (`seed` None), or by some number for each."""
    if seed is not None:
        rng, kept = np.random.default_rng(100 + seed), {}

        def leaf(x):
            if x.op == X.Op.Param or not x.has_time or x.args:
                return None
            return X.const(kept.setdefault((int(x.op), x.index, None if x.owner is None else x.owner), float(rng.uniform(.5, 2))))

        e = X.replace_leaves((e,), leaf)[0]
    got = starts((e,), params)
    return None if got is None else got[0]


def _on_the_plane(way) -> bool:
    if way.points is not None:
        p = way.points if not np.isfinite(way.base).all() else way.points @ way.base[:, :3].T + way.base[:, 3]
        return bool(np.abs(p[:, 2]).max() < 1e-6)
    return True


def _extent(m) -> tuple[float, float]:
    """How long a thing is along its own x, and how large across it."""
    try:
        return max(1e-6, float(m.width)), max(1e-6, float(m.height))
    except (TypeError, ValueError, NotImplementedError):
        return .2, .2


def _among(k, values: list) -> Expr:
    """`values[k]`, by halves."""
    if all(v is values[0] or not is_expr(fold(v)) and not is_expr(fold(values[0])) and fold(v) == fold(values[0]) for v in values):
        return X.lift(values[0])

    def of(a, b):
        if b - a == 1:
            return X.lift(values[a])
        at = (a + b) // 2
        x, y = of(a, at), of(at, b)
        return x if x is y else X.where(k < at - .5, x, y)

    return of(0, len(values))


def _where(row, first: list):
    """Which way a sample belongs to."""
    out = X.const(0.0)
    for k, f in enumerate(first[1:], 1):
        out = X.where(row >= f - .5, float(k), out)
    return out


def _same(a, b) -> bool:
    """Whether a way is as it was."""
    if a.node is not b.node or (a.formula is None) != (b.formula is None):
        return False
    if a.formula is None:
        return a.points.shape == b.points.shape and np.array_equal(a.points, b.points)
    u = X.param(0)
    return all(x is y for x, y in zip(map(X.lift, a.formula(u)), map(X.lift, b.formula(u)), strict=True))


def _copied(along, memo: dict):
    if isinstance(along, Mobject):
        return memo.get(id(along), along)
    return [_copied(a, memo) for a in along] if isinstance(along, (list, tuple)) and along and isinstance(along[0], Mobject) else along


class _Told:
    """A row as the formulas of a `Course` read it, for one thing outside its table: each value worked out from the row's own."""

    def __init__(self, course: Course, row):
        self._course, self._rows, self._row, self._kept = course, course.rows, row, {}

    def __getattr__(self, name: str):
        if name.startswith("_"):
            raise AttributeError(name)
        if name not in self._kept:
            fn = self._course.formulas.get(name)
            self._kept[name] = Row(self._rows, self._row).__getattr__(name) if fn is None else fn(self)
        return self._kept[name]


class _frames:
    """The inverse of the transform of the flow's own node at each moment, as values; the identity until the node is there."""

    def __init__(self, flat: bool):
        n = 2 if flat else 3
        self.flat, self.nodes = flat, []

        def values(start):
            out = []
            for i in range(0, len(start), 2):
                t = Tracker(type_name="FlowFrame")
                t.value = tuple(map(float, (*start[i:i + 2], 0.0)[:2]))
                self.nodes.append(t)
                out += [t.read("value", 0), t.read("value", 1)]
            return out[:len(start)]

        flat_ = values([float(i == j) for i in range(n) for j in range(n)] + [0.0] * n)
        self.back = [flat_[n * i:n * (i + 1)] for i in range(n)]
        self.to = flat_[n * n:]

    def again(self, own: dict) -> _frames:
        new = _frames(self.flat)
        for a, b in zip(new.nodes, self.nodes, strict=True):  # the rows' formulas read those that `own` has
            own[id(b)].value = a.base("value")
        new.nodes = [own[id(n)] for n in self.nodes]
        new.back, new.to = [C.under(row, own) for row in self.back], C.under(self.to, own)
        return new

    def of(self, node) -> None:
        """The frame of `node`, or None: of one that stands where the scene does."""
        n = 2 if self.flat else 3
        if node is None:
            flat = [float(i == j) for i in range(n) for j in range(n)] + [0.0] * n
            for t, i in zip(self.nodes, range(0, len(flat), 2), strict=True):
                t.value = (*flat[i:i + 2], 0.0)[:2]
            return
        M = C.world(node)
        A = np.array([[M[r][k] for k in range(n)] for r in range(n)], dtype=object)
        if n == 2:
            det = A[0][0] * A[1][1] - A[0][1] * A[1][0]
            det = X.where(X.eq(det, 0.0), 1.0, det)
            back = [A[1][1] / det, -A[0][1] / det, -A[1][0] / det, A[0][0] / det]
        else:
            back = [v for row in inverse(A) for v in row]
        flat = [*back, *(M[r][3] for r in range(n))]
        for t, i in zip(self.nodes, range(0, len(flat), 2), strict=True):
            t.value = (*flat[i:i + 2], 0.0)[:2]


__all__ = ["Flow"]

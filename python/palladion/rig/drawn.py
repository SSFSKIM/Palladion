"""`P.Drawings`: several drawings of one thing as one object, and values that say how it stands between them.

**Drawings that pair up blend.** Where every drawing has as many paths as the others, and each of these as many outlines, a mixture
of them is a drawing too: the first one's paths are drawn, each at its own points plus so much of the way to the others' (a core
`LinearPath`), any number of them at once; a path that is the same shape in another, turned, a thumb, turns there (`_turned_way`). **Others change places**, from one frame to the next: the one with the most weight is seen.
**With marks**, the same named places in each drawing, the one that is seen is bent by them toward where the others have theirs
(`drawings.DrawnKeys`), so that what lies between two follows without a jump of what the marks hold."""

from __future__ import annotations

import math
import os
import re
from typing import Iterable, Mapping, Sequence

import numpy as np

from palladion import expr as X
from palladion.core import Group as GroupNode
from palladion.ir import schema_fb as fb
from palladion.mobject.copying import SHADOW
from palladion.mobject.handle import Mobject, settling
from palladion.mobject.owner import Owner
from palladion.mobject.tracker import ValueTracker
from palladion.mobject.values import as_point, fold

from .alike import looks, looks_as
from .bend import TOLERANCE, Bendable, Marks, _piece, bendables, cubics, widths_cut
from .chain import Chain
from .drawings import DrawnKeys, along, changes_at, largest, switched
from .parts import Bent, bend, bent_by, dots, due, map_of, outline_of, outlines, part_called, unbent
from .points import Mark
from .pose import Controls, Pose
from .posed import Posed
from .reads import Pair, held, hold, now, write
from .setting_out import BLENDS
from .sheet import Seen, Sheet, Ways, spread
from .skeleton import _list
from .skin import Added
from .spring import Spring

_V = fb.PathVerb
#: What a set of drawings is called in its own poses.
ALONE = "drawing"
#: From how far round, in radians, a path turns that is another's turned, and how much may be left between the two, of their size squared.
TURNS, LIKE = .7, .1
#: The drawing of a hand that a walk with closed hands shows.
FIST = "fist"


class One(Owner):
    """One of the drawings, seen while it is the one with the most weight."""

    KEEPS_MEMBERS_PLACED = False
    PLACES_ITSELF = True

    def __init__(self, part: Mobject):
        super().__init__(GroupNode(type_name="Drawing"), part)


class Drawings(Posed):
    """Several drawings of one thing, by name: `mouth = P.Drawings({"smile": smile, "oh": oh})`. The first is seen until something is
    said: `mouth.animate.set(oh=.6)` goes so far toward another, and `hand.set(drawing="fist")` is another. Drawings that have the
    same paths blend; others change places as one comes to weigh more than the other, from one frame to the next.

    `along="turn"`: they stand in a row, evenly from 0 to 1, and one value says where between them: `head.animate.set(turn=.8)`;
    `along={"turn": (0, .4, 1)}` says where each stands. A list of drawings is a row with one a whole number:
    `splash.animate(run_time=.75).set(drawing=8)`. So are the pictures of `P.Drawings("art/splash/*.png", height=2.4)`, in the
    order of the numbers in their names, beside the script; `trace=True` makes shapes of them.

    `marks`: the same places in each drawing, by which the one that is seen is bent toward where the others have theirs:
    `{"front": {"nose": (0, .2), "chin": (0, -1)}, "side": {...}}`, or the names of parts that every drawing has
    (`("nose", "chin")`), or of a layer in each that holds a dot for each and isn't drawn (`"marks"`). A mark that a drawing doesn't show
    is left out there, or named in `unseen={"side": ["far eye"]}` where its place is a guess. `head["nose"]` is one, to follow and to
    move. `loose`: marks that come after the rest on a spring, `{("tip left", "tip right"): P.Spring(3.4, .5)}`."""

    _TYPE = "Drawings"

    def __init__(self, drawings: Mapping[str, Mobject] | Sequence[Mobject] | str | os.PathLike, *, along: str | Mapping[str, Sequence[float]] | None = None,
                 marks=None, unseen: Mapping[str, Iterable[str]] | None = None, loose: Mapping | None = None, trace: bool = False, height: float | None = None, width: float | None = None,
                 key: str | None = None, **layer):
        if isinstance(drawings, (str, os.PathLike)):
            drawings = _pictures(drawings, trace, {k: v for k, v in (("height", height), ("width", width)) if v is not None})
        elif trace or height is not None or width is not None:
            raise TypeError("drawings: trace, height and width are for pictures read from files; size a drawing of your own before you give it")
        given = dict(drawings) if isinstance(drawings, Mapping) else dict(enumerate(drawings))
        if not given:
            raise ValueError("drawings: give at least one")
        if odd := next((d for d in given.values() if not isinstance(d, Mobject)), None):
            raise TypeError(f"drawings: each is an object, a drawing in code, a P.SVGMobject or a P.trace, not {odd!r}")
        if not isinstance(drawings, Mapping):
            along = {ALONE: range(len(given))} if along is None else along
        self.names = tuple(given)
        self._row = _row(along, self.names)
        if odd := {ALONE, *(self._row or ())[:1]} & set(self.names):
            raise ValueError(f"no drawing can be called {odd.pop()!r}, which says which one, or where along the row")
        places = None if marks is None else _marks(marks, given)
        self._begin(Controls(None, {ALONE: self.names}, rows={ALONE: self._row} if self._row else None, alone=ALONE))
        self._keys = None if places is None else DrawnKeys(places, unseen=unseen)
        if self._keys is None and (loose or unseen):
            raise ValueError("loose, unseen: they are of the drawings' marks; give `marks=`")
        #: What bends: the path, its drawing, its outline as drawn, the map from its coordinates, and its stroke's widths as drawn.
        self._paths: list = []
        self._late: list = []  # sets of marks that come after: their names, the spring, the weights as they have them
        self._mixed: list = []  # of drawings that blend: how far each path's points go to each of the others
        self._turning: list = []  # and of which of them they turn there (`_turned_way`)
        #: The limb of a figure that they are drawn along (`_on_limb`): how it bends, by what values, some poses, and the joint they turn with.
        self._limb: tuple | None = None
        self._tilted: dict = {}  # the drawings' weights along x and y, turned so
        self._free: tuple | None = ()  # the marks that something moves besides, as the outlines are made for them
        self._besides: dict[str, Pair] = {}  # how far they are moved
        self._due: dict[str, Sheet] | None = None  # how each drawing bends, where its outlines are still to be worked out for it
        self._staged = False  # whether a figure says which is seen, by the stance it is drawn in, and bends each (`staging`)
        super().__init__(key=key, **layer)

        first = (ALONE, ("along", self._row[0])) if self._row else None
        for c in [first] if first else [(ALONE, ("drawing", n)) for n in self.names[1:]]:
            self._said[c] = self._own(ValueTracker(self._controls.value_at_rest(c)))
        # Each drawing's weight: what the author says of it, or what follows from that.
        self._weights = {}
        for n in self.names:
            said = None if n == FIST else self._said.get((ALONE, ("drawing", n)))
            self._weights[n] = self._own(ValueTracker(float(n == self.names[0]))) if said is None else said
        self._shown = self._comes = None
        self._closes: ValueTracker | None = None  # of a figure's hand: by how much a walk has it closed
        for d in given.values():
            _out_of_its_picture(d)
        #: Why they change places and don't blend; None where they blend.
        self._curves: list = []  # of drawings that blend, each path of the first: its outlines in every drawing, which of them close, and the map from its coordinates
        self._given, self._drawn_paint = given, []  # and its paint as it was drawn
        self._halves: list = []  # the paths and groups of a drawing, each with the same of its mirror picture (`_across`), and how that looked at first (`alike`)
        self.apart = "they have marks" if self._keys is not None else self._pair(given)
        self._ones: dict = {}
        self._lay_apart()
        if self._keys is not None:
            self._late = self._loose_sets(loose or {})
            for n, d in given.items():
                for h in outlines(d):
                    verbs, pts = outline_of(h)
                    M, t = map_of(h, self)
                    self._paths.append((h, n, verbs, pts @ M.T + t, M, t, h.node.widths))
            for m in self._keys.marks:
                self._places[m] = Mark(self, m, self._place(m)[0])
            self._controls.marks = self._keys.marks
            self._bind()
            self._members_changed()
        self._settle()

    def _lay_apart(self) -> None:
        """Lays drawings that don't blend over one another, of which one is seen."""
        given = self._given
        if self.apart is not None:
            self._shown, self._comes = self._own(Pair()), self._own(ValueTracker(0.0))
            if self._keys is None:
                if self._row is not None:  # its value says which is seen, and nothing else asks for weights
                    self.trackers = tuple(t for t in self.trackers if not any(t is w for w in self._weights.values()))
                    self._weights = {}
            for i, (n, d) in enumerate(given.items()):
                self._ones[n] = One(d)
                self.add(self._ones[n])
                self._ones[n].visible = X.eq(held(self._shown, self._comes), float(i))

    def __repr__(self) -> str:
        how = "which blend" if self.apart is None else "bent by marks" if self._keys is not None else f"which change places: {self.apart}"
        return f"<Drawings {_list(self.names)}, {how}>"

    def _copied(self) -> None:
        super()._copied()
        if not SHADOW[0]:
            for h, *_ in self._paths:
                bent_by(h, h._bent.to(self))

    def __getitem__(self, name):
        """`head["nose"]`, a mark; `hand["fist"]`, one of the drawings, or else a part of one by its name in a file."""
        if not isinstance(name, str):
            return super().__getitem__(name)
        if name in self._places:
            return self._places[name]
        if name in self._ones:
            return self._ones[name][0]
        if name in self.names:
            raise KeyError(f"{name!r}: the drawings of {self!r} are one drawing between them; paint it as a whole, or part by part "
                           "by number")
        return super().__getitem__(name)

    # -- how it stands -------------------------------------------------------------------
    def set(self, **said):
        """How it stands between its drawings: so much of one (`oh=.6`; the first has what the others leave), where along the row
        (`turn=.8`), or which one (`drawing="fist"`). A value to follow does for a number."""
        row = self._row
        self._may_set(said, [n for n in (*self.names, ALONE, *(row or ())[:1]) if isinstance(n, str)])
        given = {n: said.pop(n) for n in self.names if isinstance(n, str) and n in said}
        if ALONE in said:
            which = said.pop(ALONE)
            if isinstance(which, str) or row is None:
                if not isinstance(which, str) or which not in self.names:
                    raise KeyError(f"there is no drawing {which!r}; there are {_list(self.names)}")
                if row is None:
                    given = {**dict.fromkeys(self.names[1:], 0.0), **({which: 1.0} if which != self.names[0] else {}), **given}
                else:
                    self._stand(("along", row[0]), row[1][which])
            else:
                self._stand(("along", row[0]), which)
        if row is not None and row[0] in said:
            self._stand(("along", row[0]), said.pop(row[0]))
        if given:
            if row is not None:
                raise ValueError(f"these drawings stand along {row[0]!r}: set({row[0]}=...) goes between them, set(drawing={next(iter(given))!r}) "
                                 "goes to one")
            for n, v in self._controls.weights(self.names, given).items():
                if n != self.names[0]:
                    self._stand(("drawing", n), v)
        return super().set(**said) if said else self

    def _followed(self, via) -> str:
        return f"`drawings.set({self._row[0] if self._row else self.names[-1]}=v)`" + ("" if self._keys is None else ", a mark that is told to `reach(x.live.get_center())`")

    def _stand(self, what, value) -> None:
        self._before_edit(self)
        self._seen(self, self._value((ALONE, what))).set_value(value)

    def _closes_by(self, much: ValueTracker) -> None:
        """Has a hand of several drawings closed by a walk: its fist takes so much of what the first has, so another that a pose says stays."""
        if self._closes is None and self._row is None and FIST in self.names[1:]:
            self._closes, self._unsettled = much, True

    def _calls(self, name: str) -> str:
        """What a figure's poses call `name` of it, in its own."""
        return ALONE

    def _has(self, control) -> bool:
        return control != (ALONE, ("drawing", self.names[0]))

    def _whole_pose(self, says: dict) -> dict:
        if self._row is None and all((ALONE, ("drawing", n)) in says for n in self.names[1:]):
            says[ALONE, ("drawing", self.names[0])] = 1.0 - sum(says[ALONE, ("drawing", n)] for n in self.names[1:])
        return says

    def _change(self) -> dict:
        """Of drawings that change places each is held until its moment, but in a row, which an act may run through. By themselves all others go from pose to
        pose all the time (`setting_out`)."""
        return {ALONE: 0.0} if self._takes_to_change() == 0 else {}

    def _takes_to_change(self) -> float | None:
        """How long one takes to become another on a figure; None: as long as the figure has for it."""
        return None if self._keys is not None else math.inf if self._row is not None else BLENDS if self.apart is None else 0.0

    def pose(self, says: Mapping | str | float | None = None, **more) -> Pose:
        """A way of standing, a value to name, mix and go to: `"fist"`, `{"oh": .6}`, `{"turn": .8, "nose": (.1, 0)}`, or a place in a row, `3`."""
        return super().pose(says, **more)

    # -- what follows from that ------------------------------------------------------------
    def _settle(self) -> None:
        """Along a limb they stand as the figure does, so what was said of that comes first."""
        limb = self._itself._limb
        if limb is not None and (figure := limb[3].rig) is not None:
            figure._settle()
        super()._settle()

    def _each_by_itself(self) -> bool:
        """A figure says from now on which of them is seen, and bends each from the stance that it is drawn in. Whether they have the same points, and stay one drawing
        between them: that is so much of each."""
        self._staged = True
        if self.apart is None and not all(len(c) == len(curves[self.names[0]][k]) for _, curves, *_ in self._raw for n in self.names for k, c in enumerate(curves[n])):
            self._unpair()
        return self.apart is None

    def _across(self, more: Mapping[str, str], middles: Mapping[str, float]) -> None:
        """Has more drawings, which a figure calls so, each the mirror picture of one of its own about a middle, painted as that is whatever becomes of it."""
        from palladion.mobject.plain_reads import deepcopy_at_line

        c, first = self._controls, self.names[0]
        over = lambda curves, x: np.stack([2 * x - curves[..., 0], curves[..., 1]], -1)  # noqa: E731
        self.names = (*self.names, *more)
        c.drawings[ALONE] = self.names
        for n, of in more.items():
            v = self._said[ALONE, ("drawing", n)] = self._own(ValueTracker(0.0))
            self._weights[n] = v
            if self.apart is None:
                for (_, curves, closed, *_), its in zip(self._curves, self._raw):
                    curves[n] = [_turned_to(f, over(of_, middles[n])) if shut else over(of_, middles[n]) for f, of_, shut in zip(curves[first], curves[of], closed)]
                    its[1][n] = curves[n]
                continue
            # A copy that is nobody's: of what the figure has it would be another.
            self._given[n] = d = deepcopy_at_line(self._given[of], {}, own=True).flip(about_point=(middles[n], 0.0, 0.0))
            self._halves += [(h, its, looks(its.node)) for h, its in zip(self._given[of].get_family(), d.get_family()) if its.node is not None]
            self._ones[n] = One(d)
            self.add(self._ones[n])
        self._unsettled = True

    def _hand_over(self) -> None:
        super()._hand_over()
        for h, its, first in self._halves:
            looks_as(its.node, h.node, first)

    def _unpair(self) -> None:
        """Makes drawings that blend, whose outlines only were cut to be as many, drawings by themselves again."""
        first = self._given[self.names[0]]
        for (h, curves, _, M, t), paint in zip(self._raw, self._drawn_paint):
            node, own = h.node, [(c.reshape(-1, 2) - t) @ np.linalg.inv(M).T for c in curves[self.names[0]]]
            unbent(h)
            h._set_points(np.c_[np.concatenate(own), np.zeros(sum(map(len, own)))], breaks=tuple(np.cumsum([len(c) for c in own])[:-1].tolist()))
            for name, value in paint.items():
                setattr(node, name, value)
        self.remove(first)
        self._paths, self._mixed, self._curves, self._turning = [], [], [], []
        self.apart = "each is bent from the stance it was drawn in"
        self._lay_apart()

    def _write_out(self) -> None:
        if self._staged:
            return
        read = lambda t, i=0: t.node.read("value", i)  # noqa: E731
        w, first = self._weights, self.names[0]
        if self._row is not None and not w:
            at = list(self._row[1].values())
            now_on = switched(read(self._said[ALONE, ("along", self._row[0])]), [v + 2e-6 for v in changes_at(at)], range(len(at)))
        elif self._row is not None:
            name, places = self._row
            for t, v in zip(w.values(), along(read(self._said[ALONE, ("along", name)]), list(places.values()))):
                write(t.node, "value", (v, 0.0))
        elif len(w) > 1:
            if FIST in self.names[1:]:
                said = {n: read(self._said[ALONE, ("drawing", n)]) for n in self.names[1:]}
                write(w[FIST].node, "value", (said[FIST] if self._closes is None else said[FIST] + read(self._closes) * X.maximum(1.0 - sum(said.values()), 0.0), 0.0))
            write(w[first].node, "value", (1.0 - sum(read(w[n]) for n in self.names[1:]), 0.0))
        if self._shown is not None:
            if w:
                now_on = largest([read(t) for t in w.values()])
            hold(self._shown, self._comes, now_on)
        if self._keys is None:
            return
        for names, how, late in self._late:
            for n in self.names[1:]:
                write(late[n].node, "value", (read(w[n]), 0.0))
                how.after(late[n].node, read(w[n]))
            write(late[first].node, "value", (1.0 - sum(read(late[n]) for n in self.names[1:]), 0.0))
        moved = tuple(m for m in self._keys.marks if m in self._hands or (m, "x") in self._said or (m, "reach") in self._said)
        for m in self._keys.marks:
            x, y = self._stands_by_weights(m, read)
            said = [read(self._said[m, k]) if (m, k) in self._said else 0.0 for k in "xy"]
            if self._limb is not None:
                x, y, *said = self._with_limb(m, x, y, *said)
            if m in moved:
                at = self._reached(m, [v + by for v, by in zip((x, y), said)])
                if m not in self._besides:
                    self._besides[m] = self._own(Pair())
                write(self._besides[m].node, "value", (fold(at[0] - x), fold(at[1] - y)))
                x, y = at
            write(self._places[m].node, "translation", (x, y, 0.0))
        if moved != self._free or not self._paths or self._paths[0][0]._bent is None:
            self._free = moved
            self._due = {d: self._sheet(d) for d in self.names}
            for h, d, _, _, M, t, _ in self._paths:
                due(h, Bent(self, d, M, t))

    def _outlined(self) -> None:
        """Every drawing's outlines by the weights, and by the marks that something moves besides. They take long, so they are worked out
        once, when something reads them, and not at each mark a script moves."""
        real = self._itself
        sheets, real._due = real._due, None
        if sheets:
            with settling():
                real._bend(sheets)

    def _bend(self, sheets: Mapping[str, Sheet]) -> None:
        size = max(np.ptp(np.concatenate([list(p.values()) for p in self._keys.places.values()]), axis=0).max(), 1e-3)
        for d, sheet in sheets.items():
            mine = [p for p in self._paths if p[1] == d]
            shapes = bendables([(verbs, pts) for _, _, verbs, pts, *_ in mine], sheet.way, moves=sheet.poses, tolerance=min(TOLERANCE, size / 21600))
            for (h, _, verbs, pts, M, t, widths), shape in zip(mine, shapes):
                bend(h, h._bent, shape, shape.weights, sheet.values, put=write)
                if widths is not None:
                    write(h.node, "widths", widths_cut(verbs, pts, widths, shape))

    def _loose_sets(self, loose: Mapping) -> list:
        out = []
        for names, how in loose.items():
            names = (names,) if isinstance(names, str) else tuple(names)
            if odd := [m for m in names if m not in self._keys.marks]:
                raise ValueError(f"loose: no drawing shows a mark {odd[0]!r}; there are {_list(self._keys.marks)}")
            if not isinstance(how, Spring):
                raise TypeError(f"loose: {names!r} comes after on a P.Spring(frequency, damping_ratio), not {how!r}")
            out.append((frozenset(names), how, {n: self._own(ValueTracker(float(n == self.names[0]))) for n in self.names}))
        return out

    def _place(self, mark: str) -> list:
        """Where a mark stands in each drawing: where one doesn't show it, where the rest of a drawing that does carries it."""
        has = next(d for d in self.names if mark in self._keys.shown(d))
        k, at = self._keys.shown(has).index(mark), self._keys.places[has][mark]
        return [np.asarray(self._keys.places[d].get(mark, at + self._keys.moves(has, d)[k] if d != has else at)) for d in self.names]

    def _stands_by_weights(self, mark: str, read) -> tuple:
        w = next((late for names, _, late in self._late if mark in names), self._weights)
        first, *rest = self._place(mark)
        out = []
        for i in (0, 1):
            v = float(first[i])
            for n, p in zip(self.names[1:], rest):
                if go := float(p[i] - first[i]):
                    v = v + go * read(w[n])
            out.append(v)
        return tuple(out)

    def _rest(self, name: str) -> tuple[float, float]:
        return tuple(map(float, self._place(name)[0]))

    def _lies(self, how) -> tuple:
        return (ALONE, ALONE) if self._keys is None else (how, how)

    def _by_itself(self, how) -> Sequence | None:
        return () if self._keys is None else None  # drawings that blend go each point its own way

    def _sheet(self, how) -> Sheet:
        """How a drawing of it is bent: by its marks for the others' weights and for what moves these besides, and along a limb it is on.
        Drawings that blend are so by places along the first's outlines."""
        columns, values, whole, alone = [], [], [], []

        def way(goes, g: int, e: str) -> int:
            """Marks that go so far for the weight of a set and a drawing: a column for how far they go along x, one for y."""
            columns.append(goes)
            values.extend(self._by_weight(g, e))
            return 2 * len(columns) - 2

        if self._keys is None:
            points = np.concatenate([h._pts[:, :2] @ M.T + t for h, _, _, _, M, t, _ in self._paths])
            some, hands = spread(points), []
            marks = Marks({str(i): points[i] for i in some}, loose=.01)
            whole = [[way(goes[some], 0, n)] for n in self.names[1:] if np.any(goes := np.concatenate([m[n] for m in self._mixed]))]
        else:
            keys, marks = self._keys, self._keys.bend(how)
            own = keys.shown(how)
            when = np.array([next((g + 1 for g, (names, *_) in enumerate(self._late) if m in names), 0) for m in own])
            whole = [[way(goes, g, n) for g in range(len(self._late) + 1) if np.any(goes := np.where(when[:, None] == g, keys.moves(how, n), 0))]
                     for n in self.names if n != how]
            alone = [[k] for ks in whole if len(ks) > 1 for k in ks]
            hands = [own.index(m) for m in self._free if m in own]
        n, poses = 2 * len(columns), []
        for ks in (*whole, *alone):
            poses.append(np.zeros((n + len(hands), 2)))
            for k in ks:
                poses[-1][k, 0] = poses[-1][k + 1, 1] = 1
        for i, k in enumerate(hands):
            columns.append(np.eye(len(own))[:, k:k + 1])
            values.append(tuple(self._besides[own[k]].node.read("value", c) for c in (0, 1)))
            for c in (0, 1):
                poses.append(np.zeros((n + len(hands), 2)))
                poses[-1][n + i, c] = marks.spread / 4
        share = np.concatenate(columns, axis=1) if columns else np.zeros((len(marks), 0))
        if self._limb is None:
            return Sheet(Ways(marks, share), values, poses)
        along, _, bends, _ = self._limb
        over = (lambda at: along.way.place(np.asarray(at, float) @ along.M.T + along.t)[0]) if isinstance(along.way, Chain) else None
        both = [np.concatenate([b, np.zeros((share.shape[1], 2))]) for b in bends] + [np.concatenate([np.zeros((len(along), 2)), p]) for p in poses]
        return Sheet(Added(along, Ways(marks, share)), [*self._along_limb(), *values], both, over)

    def _by_weight(self, g: int, e: str) -> tuple:
        """What the two columns of a drawing's weight are multiplied by, turned with the limb it is on."""
        w = [self._weights, *(late for *_, late in self._late)][g][e].node.read("value", 0)
        if self._limb is None:
            return (w, 0.0), (0.0, w)
        if (g, e) not in self._tilted:
            self._tilted[g, e] = self._own(Pair())
        node = self._tilted[g, e].node
        c, s = self._turn_there()
        write(node, "value", (w * c, w * s))
        x, y = node.read("value", 0), node.read("value", 1)
        return (x, y), (-y, x)

    def _on_limb(self, rig, how, joints: Sequence[str]) -> None:
        """It is drawn along a limb of `rig`, which bends by `how`: a hand and the arm it is on. It bends with the limb, and what stands
        between two of the drawings turns with the joint that is nearest to where they differ."""
        A, b = map_of(self, rig)
        size = A.T @ A
        if abs(size[0, 1]) > 1e-6 * size[0, 0] or abs(size[1, 1] - size[0, 0]) > 1e-6 * size[0, 0]:
            raise ValueError(f"{self!r} is stretched one way and can't turn with a limb: size it evenly")
        whole, at = rig._sheet(how), np.concatenate([list(d.values()) for d in self._keys.places.values()]).mean(0) @ A.T + b
        joint = rig._places[min(joints, key=lambda j: math.dist(rig._rest(j), at))]
        self._limb = Seen(whole.way, A, b), rig._columns[how][1], [m @ np.linalg.inv(A).T for m in whole.poses], joint
        self._unsettled, self._free = True, None  # its outlines are made anew
        self._settle()

    def _with_limb(self, mark: str, x, y, dx, dy) -> tuple:
        """Where a mark at (x, y) of the drawing is with the limb, and which way (dx, dy) is there."""
        rx, ry = self._rest(mark)
        row = self._limb[0].weights([(rx, ry)])[0].tolist()
        for w, (vx, vy) in zip(row, self._along_limb()):
            if w:
                rx, ry = rx + w * vx, ry + w * vy
        x0, y0 = self._rest(mark)
        c, s = self._turn_there()
        x, y = x - x0, y - y0
        return rx + c * x - s * y, ry + s * x + c * y, c * dx - s * dy, s * dx + c * dy

    def _along_limb(self) -> list:
        """What the limb's columns are multiplied by, in these drawings' coordinates."""
        Ai = np.linalg.inv(self._limb[0].M).tolist()
        read = [tuple(v.node.read("value", i) for i in (0, 1)) for v in self._limb[1]]
        return [(Ai[0][0] * x + Ai[0][1] * y, Ai[1][0] * x + Ai[1][1] * y) if Ai != [[1, 0], [0, 1]] else (x, y) for x, y in read]

    def _turn_there(self, m=X, angle=None) -> tuple:
        """The cosine and the sine of how the limb has turned them, in their own coordinates."""
        a = self._limb[3].node.read("angle") if angle is None else angle
        return m.cos(a), (1.0 if np.linalg.det(self._limb[0].M) > 0 else -1.0) * m.sin(a)

    def _turned(self, name: str, captured: bool) -> tuple:
        if self._limb is None:
            return super()._turned(name, captured)
        node = self._limb[3].node
        if captured:
            return self._turn_there(angle=node.read("angle", captured=True))
        return self._turn_there(np, float(now([node.base("angle")], f"how {name!r} is turned")[0]))

    def _posed(self, how, points: np.ndarray, path) -> np.ndarray:
        """Points of a path of it at this line of the script."""
        self._settle()
        if self._keys is None:
            w = dict(zip(self.names, now([t.node.read("value", 0) for t in self._weights.values()], f"where {path!r} is")))
            out = points + sum((w[n] * go for n, go in self._mixed[how].items() if n not in self._turning[how]), np.zeros(2))
            for n, way in self._turning[how].items():
                out = out + sum(np.stack([x * c[:, 0] - y * c[:, 1], y * c[:, 0] + x * c[:, 1]], 1) for c, (x, y) in _on_its_way(points, points + self._mixed[how][n], way, w[n], np))
            return out
        sheet = self._sheet(how)
        return points + sheet.way.weights(points) @ now([v for pair in sheet.values for v in pair], f"where {path!r} is").reshape(-1, 2)

    # -- drawings that blend -----------------------------------------------------------------
    def _pair(self, given: Mapping) -> str | None:
        """Makes the first drawing the mixture of all, or says why there is none."""
        if len(given) == 1:
            return "there is one"
        first, *others = self.names
        paths = {n: outlines(d) for n, d in given.items()}
        for n in others:
            if len(paths[n]) != len(paths[first]):
                return f"{first!r} has {_count(len(paths[first]), 'path')} and {n!r} {len(paths[n])}"
        shapes = {}
        for n, hs in paths.items():
            shapes[n] = []
            for h in hs:
                if any(getattr(h.node, p, None) is not None for p in ("fill_paint", "stroke_paint")):  # first: a picture's outline is its frame no more
                    return f"{h!r} in {n!r} is painted with a gradient or a picture"
                try:
                    verbs, pts = outline_of(h)
                except TypeError:
                    return f"{h!r} in {n!r} is no plain path"
                M, t = map_of(h, None)
                shapes[n].append(cubics(verbs, pts @ M.T + t))
        for k in range(len(paths[first])):
            for n in others:
                a, b = ([_loop(*o) for o in shapes[x][k]] for x in (first, n))
                if a != b:
                    return f"path {k} of {first!r} has {_count(len(a), 'outline')} and that of {n!r} {len(b)}" if len(a) != len(b) else \
                        f"an outline of path {k} is closed in one of {first!r} and {n!r} and open in the other"
        self.add(given[first])
        self._raw = []
        for k, h in enumerate(paths[first]):
            M, t = map_of(h, self)
            self._raw.append((h, {n: [c for c, _ in shapes[n][k]] for n in self.names}, [c for _, c in shapes[first][k]], M, t))
            self._drawn_paint.append({name: h.node.base(name) for name in ("fill_color", "stroke_color", "fill_opacity", "stroke_opacity", "stroke_width")})
            matched = [_matched([shapes[n][k][s][0] for n in self.names], _loop(*o)) for s, o in enumerate(shapes[first][k])]
            curves = {n: [m[i] for m in matched] for i, n in enumerate(self.names)}
            plain, all_of = {n: [c for c, _ in shapes[n][k]] for n in self.names}, lambda cs: np.concatenate(cs).reshape(-1, 2)
            turns = {n: way for n in others if [len(c) for c in plain[n]] == [len(c) for c in plain[first]]
                     and (way := _turned_way(all_of(plain[first]), all_of(plain[n]), all_of(curves[n]) - all_of(curves[first])))}
            self._blend(k, h, {n: plain[n] if n in turns else curves[n] for n in self.names}, [c for _, c in shapes[first][k]], M, t, turns)
            self._mix_paint(h, [paths[n][k] for n in self.names])
        return None

    def _blend(self, k: int, h, curves: Mapping, closed: list, M, t, turns: Mapping = {}) -> None:
        """Has a path of the first drawing be the mixture of all of them. `turns`: of those in which it is the same shape turned, by how much and about where."""
        first, *others = self.names
        self._curves.append((h, curves, closed, M, t))
        own = [(c.reshape(-1, 2) - t) @ np.linalg.inv(M).T for c in curves[first]]
        pts = np.concatenate(own)
        h._set_points(np.c_[pts, np.zeros(len(pts))], breaks=tuple(np.cumsum([len(c) for c in own])[:-1].tolist()))
        verbs = np.concatenate([np.r_[_V.MoveTo, np.full(len(c), _V.CubicTo), [_V.Close] * shut] for c, shut in zip(curves[first], closed)]).astype(np.uint8)
        outline = {n: np.concatenate([np.concatenate([c[:1, 0], c[:, 1:].reshape(-1, 2)]) for c in curves[n]]) for n in self.names}
        self._mixed.append({n: np.concatenate(curves[n]).reshape(-1, 2) - np.concatenate(curves[first]).reshape(-1, 2) for n in others})
        self._turning.append(turns)
        columns, values = [np.zeros((len(outline[first]), 0))], []
        for n in others:
            go, w = outline[n] - outline[first], self._weights[n].node.read("value", 0)
            if n in turns:
                for column, (x, y) in _on_its_way(outline[first], outline[n], turns[n], w, X):
                    columns.append(column)
                    values += [(x, y), (-y, x)]
            elif np.any(go):
                columns.append(go)
                values += [(w, 0.0), (0.0, w)]
        shape = Bendable(verbs, outline[first], np.ones(sum(map(len, curves[first])), np.uint32), np.zeros((0, 0)))
        self._paths.append((h, first, None, None, M, t, None))
        bend(h, Bent(self, k, M, t), shape, np.concatenate(columns, axis=1), values)

    def _mix_paint(self, h, paths: list) -> None:
        """Where the drawings paint a path differently, the paint is mixed as its points are."""
        w = [t.node.read("value", 0) for t in self._weights.values()]
        nodes = [p.node for p in paths]

        def mixed(values):
            v = values[0]
            for a, share in zip(values[1:], w[1:]):
                if a != values[0]:
                    v = v + (a - values[0]) * share
            return v

        for part in ("fill", "stroke"):
            seen = [float(fold(n.base(f"{part}_opacity"))) > 0 for n in nodes]
            colours = [tuple(map(fold, n.base(f"{part}_color"))) for n in nodes]
            if any(seen):  # one that isn't painted there has no colour to give
                colours = [c if s else colours[seen.index(True)] for c, s in zip(colours, seen)]
            if any(c != colours[0] for c in colours):
                setattr(h.node, f"{part}_color", tuple(X.clip(mixed([c[i] for c in colours]), 0.0, 1.0) for i in range(3)))
        for name in ("fill_opacity", "stroke_opacity", "stroke_width"):
            values = [fold(n.base(name)) for n in nodes]
            if any(v != values[0] for v in values):
                v = mixed(values)
                setattr(h.node, name, X.maximum(v, 0.0) if name == "stroke_width" else X.clip(v, 0.0, 1.0))


def _count(n: int, what: str) -> str:
    return f"{n} {what}" + "s" * (n != 1)


def _row(along, names: tuple):
    """What a row of drawings is called, and where along it each stands."""
    if along is None:
        return None
    if isinstance(along, str):
        along = {along: np.linspace(0, 1, len(names)).tolist() if len(names) > 1 else [0.0]}
    if len(along) != 1:
        raise ValueError(f"along: one value goes along the drawings, not {_list(along)}")
    (name, places), = along.items()
    places = [float(p) for p in places]
    if len(places) != len(names) or any(b <= a for a, b in zip(places, places[1:])):
        raise ValueError(f"along: {len(names)} drawings stand at {len(names)} places that rise, not at {tuple(places)}")
    return name, dict(zip(names, places))


def _pictures(pattern, trace: bool, size: dict) -> list[Mobject]:
    """The pictures whose files are called so, in the order of the numbers in their names."""
    from palladion import files
    from palladion.expr import call_site
    from palladion.mobject.picture import ImageMobject
    from palladion.mobject.trace import trace as traced

    try:
        them = files.all_found(pattern, call_site()[0])
    except files.FileUnread as e:
        raise FileNotFoundError(f"drawings: {e}. Put them beside the script, or in a directory there") from None
    them.sort(key=lambda f: [int(p) if p.isdigit() else p for p in re.split(r"(\d+)", f.name)])
    return [(traced if trace else ImageMobject)(str(f), **size) for f in them]


def _marks(marks, given: Mapping) -> dict:
    """Each drawing's marks and their places."""
    if isinstance(marks, str):  # a layer of dots in each
        out = {}
        for n, d in given.items():
            if (layer := part_called(d, marks)) is None:
                raise ValueError(f"marks: the drawing {n!r} has no layer {marks!r}")
            out[n] = dots(layer, d)
        return out
    if not isinstance(marks, Mapping):
        marks = {m: m for m in marks}
    if set(marks) & set(given):
        if odd := set(marks) ^ set(given):
            raise ValueError(f"marks: {sorted(map(str, odd))[0]!r} is among the drawings or among those with marks, and not in both")
        each = {n: dict(marks[n]) for n in given}
    else:
        each = {n: marks for n in given}

    def place(d, called):
        if isinstance(called, str):
            m = part_called(d, called)
            return None if m is None else m.get_center()[:2]
        return called.get_center()[:2] if isinstance(called, Mobject) else as_point(called, "marks")[:2]

    out = {n: {m: tuple(p) for m, called in each[n].items() if (p := place(d, called)) is not None} for n, d in given.items()}
    if none := next((n for n, p in out.items() if not p), None):
        raise ValueError(f"marks: the drawing {none!r} has none of {_list(each[none])}")
    return out


def _out_of_its_picture(d: Mobject) -> None:
    """Takes a drawing, or the parts one is put together of, out of the picture it is a part of."""
    from palladion.mobject.membership import owner_of

    if d.node is None:
        for m in d._submobjects:
            _out_of_its_picture(m)
        return
    top = owner_of(d)
    if top is not None and (holder := next((h for h in top.get_family() if any(m is d for m in h._submobjects)), None)) is not None:
        holder.remove(d)


def _turned_way(a: np.ndarray, b: np.ndarray, goes: np.ndarray) -> tuple | None:
    """By how much `b` is `a` turned, and the middles of both: where it is nearly the same shape, and so far round that its points, which else go straight, `goes`, would draw it together on
    their way. One that looks the same all round, a circle, a square, doesn't turn: there the points have been matched so that they go nowhere."""
    p, q = a.mean(0), b.mean(0)
    u, v = a - p, b - q
    turn = math.atan2(float((u[:, 0] * v[:, 1] - u[:, 1] * v[:, 0]).sum()), float((u * v).sum()))
    left = v - u @ np.array([[math.cos(turn), math.sin(turn)], [-math.sin(turn), math.cos(turn)]])
    size = float((u * u).sum() * (v * v).sum()) ** .5
    left, straight = (float((e * e).sum()) for e in (left, goes - goes.mean(0)))
    return (turn, tuple(p), tuple(q)) if abs(turn) > TURNS and left < LIKE * size < straight else None


def _on_its_way(a: np.ndarray, b: np.ndarray, way: tuple, w, m) -> list:
    """What to add to `a` for `w` of the way to `b`, which is `a` turned, about: columns, each to be multiplied by a number and turned, `(x, y)`."""
    turn, p, q = way
    c, s, u = m.cos(w * turn), m.sin(w * turn), a - p
    back = (b - q) @ np.array([[math.cos(turn), -math.sin(turn)], [math.sin(turn), math.cos(turn)]])
    return [(u, (c - 1.0, s)), (back - u, (w * c, w * s)), (np.broadcast_to(np.subtract(q, p), a.shape), (w, 0.0 * w))]


def _loop(curves: np.ndarray, closed: bool) -> bool:
    """Whether an outline comes back to where it began, said or not."""
    return closed or bool(np.all(np.abs(curves[0, 0] - curves[-1, 3]) <= 1e-6 * max(np.ptp(curves.reshape(-1, 2), axis=0).max(), 1e-9)))


def _matched(ways: list, closed: bool) -> list:
    """The outlines (each n x 4 x 2 cubics) as as many cubics each, those of one place in the list belonging together."""
    first = ways[0]
    if all(len(w) == len(first) for w in ways):
        return [first, *(_turned_to(first, w) if closed else w for w in ways[1:])]
    ways = [first, *(_started_like(first, w) if closed else w for w in ways[1:])]
    measures = [_measure(w) for w in ways]
    cuts = np.unique(np.concatenate([m[1] for m in measures]))
    cuts = cuts[np.r_[True, np.diff(cuts) > 1e-7]]
    cuts[0], cuts[-1] = 0.0, 1.0
    return [_at_cuts(w, *m, cuts) for w, m in zip(ways, measures)]


_T = np.linspace(0, 1, 17)
_B = np.stack([(1 - _T) ** 3, 3 * _T * (1 - _T) ** 2, 3 * _T ** 2 * (1 - _T), _T ** 3], axis=1)


def _measure(c: np.ndarray) -> tuple:
    """How far along the whole each of 17 points of every cubic lies, and each cubic's end, from 0 to 1."""
    p = np.einsum("tk,nkd->ntd", _B, c)
    run = np.concatenate([np.zeros((len(c), 1)), np.cumsum(np.linalg.norm(np.diff(p, axis=1), axis=2), axis=1)], axis=1)
    run += np.r_[0, np.cumsum(run[:, -1])[:-1]][:, None]
    whole = run[-1, -1]
    if not whole > 0:  # a point: evenly
        run = (np.arange(len(c))[:, None] + _T) / len(c)
        whole = 1.0
    run = run / whole
    return run, np.r_[run[:, 0], 1.0]


def _at_cuts(c: np.ndarray, run: np.ndarray, ends: np.ndarray, cuts: np.ndarray) -> np.ndarray:
    a, b = cuts[:-1], cuts[1:]
    i = np.clip(np.searchsorted(ends, (a + b) / 2, "right") - 1, 0, len(c) - 1)
    ta, tb = (np.array([np.interp(u, run[k], _T) for u, k in zip(us, i)]) for us in (a, b))
    out = _piece(c[i], ta, tb)
    out[1:, 0] = out[:-1, 3]
    return out


def _backwards(c: np.ndarray) -> np.ndarray:
    return c[::-1, ::-1]


def _turned_to(first: np.ndarray, c: np.ndarray) -> np.ndarray:
    """A closed outline of as many cubics, from the one of its corners, and the way round, that lies most like the first's."""
    n, a = len(c), first[:, 0] - first[:, 0].mean(0)
    best, cost = c, .8 * np.sum((c[:, 0] - c[:, 0].mean(0) - a) ** 2)  # as it was drawn, unless another way is clearly nearer
    for way in (c, _backwards(c)):
        q = way[:, 0] - way[:, 0].mean(0)
        at = [np.sum((np.roll(q, -k, axis=0) - a) ** 2) for k in range(n)]
        k = int(np.argmin(at))
        if at[k] < cost:
            best, cost = np.roll(way, -k, axis=0), at[k]
    return best


def _started_like(first: np.ndarray, c: np.ndarray, n: int = 128) -> np.ndarray:
    """A closed outline begun, and gone round, so that it lies most like the first."""
    def evenly(w):
        run, ends = _measure(w)
        u = np.arange(n) / n
        i = np.clip(np.searchsorted(ends, u, "right") - 1, 0, len(w) - 1)
        t = np.array([np.interp(v, run[k], _T) for v, k in zip(u, i)])
        p = np.einsum("nk,nkd->nd", np.stack([(1 - t) ** 3, 3 * t * (1 - t) ** 2, 3 * t ** 2 * (1 - t), t ** 3], axis=1), w[i])
        return p - p.mean(0), ends

    a, _ = evenly(first)
    best, cost = c, math.inf
    for way in (c, _backwards(c)):
        q, ends = evenly(way)
        at = np.array([np.sum((np.roll(q, -k, axis=0) - a) ** 2) for k in range(n)])
        k = int(np.argmin(at))
        if way is c and at[0] <= 1.1 * at[k]:
            k = 0  # as it was drawn, unless another way is clearly nearer
        if at[k] < cost:
            u = k / n
            near = ends[np.argmin(np.minimum(abs(ends - u), 1 - abs(ends - u)))]
            u = float(near) if min(abs(near - u), 1 - abs(near - u)) < 1.5 / n else u
            best, cost = _begun_at(way, u % 1.0), at[k]
    return best


def _begun_at(c: np.ndarray, u: float) -> np.ndarray:
    run, ends = _measure(c)
    k = int(np.argmin(abs(ends - u)))
    if abs(ends[k] - u) < 1e-9:
        return np.roll(c, -(k % len(c)), axis=0)
    out = _at_cuts(c, run, ends, np.sort(np.r_[ends, u]))
    return np.roll(out, -int(np.searchsorted(ends, u)), axis=0)


__all__ = ["Drawings"]

"""What goes along with another thing (`cup.attach_to(hand)`), from one moment to another.

Above what draws the cup stand two nodes, Carriers, for each time that it goes along with something. Until then they leave all as
it is; from then on the upper one stands where the hand is and the lower one takes back where the hand was at that moment, so what
is done to the cup goes on under them, in the hand; and at `detach()` they stay as they are then. Neither the hand nor the cup is
changed, and the cup joins nothing.

A Carrier is none of the author's: while the build works out who is on the screen and in what order all is drawn, the cup stands
where it stood without one (`put_aside`).
"""

from __future__ import annotations

from dataclasses import dataclass

import numpy as np

from palladion.animation.attach import FIRST, AttachRefused, from_the_start, holder
from palladion.animation.follows import Follows, From
from palladion.core import Group, Node
from palladion.core import timing as T
from palladion.core.nodes import _Container
from palladion.core.properties import PLACING
from palladion.mobject.effects import cast_by, tie
from palladion.mobject.frame import carried, inverse, is_live, matmul3
from palladion.mobject.in_frame import held_with, is_held
from palladion.mobject.membership import CARRIER, _is_root, register_owner
from palladion.mobject.values import fold, is_expr
from palladion.mobject.world import stands_by

from .mapped import _apart, _numbers
from .members import _said, each, which
from .moves import Edit, _Anywhere
from .seats import _tops as _all_tops


@dataclass(eq=False, slots=True)
class Carried:
    """`what`, which `drawn` draws, goes along with `by`, from where `since` begins (None: the film) until `until` does (None: its
    end). `late`: from, or until, where that ends. `node`: the Carrier that stands where `by` does, and `inner` the one in it."""

    what: object
    drawn: Node
    by: object
    site: tuple
    since: object = None
    late: bool = False
    until: object = None
    until_late: bool = False
    node: Node = None
    inner: Node = None


class Carriers:
    def __init__(self, compiler):
        self.compiler = compiler
        self.of: dict[int, list[Carried]] = {}  # id of what draws something that goes along -> its times
        self._aside: list[tuple] = []

    # -- when -------------------------------------------------------------------------------------------
    def take(self) -> None:
        """Works out what goes along with what, and puts the nodes in, before anything is planned."""
        c = self.compiler
        lines = [item for item in c.items if "_attach" in vars(item)]
        first = [(h, got) for h in c._declaring_handles() if h in FIRST and (got := from_the_start(h)) is not None] if FIRST else []
        if not lines and not first:
            return
        lens, now = c.lens, {}  # id of what draws -> the time that goes on
        self._following = {id(n) for item in c.items if isinstance(item, Follows) for _, n, prop, value, _ in item._sets
                           if prop in PLACING and is_live(*(v.by if isinstance(v, From) else v for v in _components(value)))}
        changes = {id(change.item): change for moment in lens.members.moments for change in moment.changes if change.went}
        events: list[tuple] = []
        for change in changes.values():
            lens._put(events, (change.item, lens.late(change.item)))
        for item in lines:
            lens._put(events, (item, False))
        for h, (to, site) in first:
            self._goes(now, h, to, None, site)
        for item, late in events:
            if "_attach" in vars(item):
                self._goes(now, *(None if x is None else lens.at(item, x).tree for x in item._attach), item, item.site[:2])
            else:
                self._replaced(now, changes[id(item)], late)
        for times in self.of.values():
            self._put_in(times)
        for h in c._declaring_handles():  # a shadow falls as it did, however that turns which goes along
            if cast_by(h) and any(hasattr(x, CARRIER) for x in _above(h.node)):
                tie(h)
        lens.moved()

    def _goes(self, now: dict, h, to, item, site) -> None:
        by = None if to is None else holder(to)
        if to is not None and by is None:
            raise AttachRefused(f"{which(to)}, which {which(h)} is to go along with, draws nothing then", site)
        for n in _tops(h):
            self._ends(now, n, item, False)
            if by is not None:
                self._begin(now, n, h, by, site, item, False)

    def _begin(self, now: dict, n: Node, h, by, site, item, late: bool) -> None:
        self._check(n, h, by, site)
        now[id(n)] = got = Carried(h, n, by, site, item, late)
        self.of.setdefault(id(n), []).append(got)

    @staticmethod
    def _ends(now: dict, n: Node, item, late: bool) -> None:
        if (got := now.pop(id(n), None)) is not None:
            got.until, got.until_late = item, late

    def _replaced(self, now: dict, change, late: bool) -> None:
        """What takes the place of something goes along as that did; and with what took the place of what it went along with."""
        for source, target in change.went:
            if (its := next((now[id(n)] for n in _tops(source) if id(n) in now), None)) is not None:
                for t in each(target):
                    for n in _tops(t):
                        if id(n) not in now:
                            self._begin(now, n, t, its.by, its.site, change.item, late)
        for got in list(now.values()):
            target = change.over.get(id(got.by))
            target = target if target is not None else next((t for _, those, t in change.several if id(got.by) in those), None)
            if target is not None and (by := holder(each(target)[0])) is not None and by is not got.by:
                self._ends(now, got.drawn, change.item, late)
                self._begin(now, got.drawn, got.what, by, got.site, change.item, late)

    @staticmethod
    def _refuse(h, by, why: str, site) -> None:
        raise AttachRefused(f"{which(h)} can't go along with {which(by)}: {why}", site)

    def _check(self, n: Node, h, by, site) -> None:
        def refuse(why: str):
            self._refuse(h, by, why, site)

        own = next((x for x in h.get_family() if x.node is n), h)
        if is_held(n) is not is_held(by.node) or stands_by(own) is not stands_by(by):
            refuse("each stands before the camera by itself (`at_distance`, `fix_in_frame`). Say that of a group of the two")
        if any(x is by.node for x in _above(n)):
            refuse("it is a part of that, and goes with it as it is")
        if isinstance(n.parent, _Container):
            refuse("its layout says where it is. Have the whole layout go along, or a copy of it that is in none")
        if is_live(*(v for prop in PLACING for v in _components(n.base(prop)))) or id(n) in self._following:
            refuse("it follows something else in this film. Have a layer of it go along (`P.Layer(x).attach_to(y)`), in which that "
                   "goes on")
        if any(x is n for x in self._goes_by([by.node], so_far=True)):
            refuse("that goes along with it, or did before. Of two objects only one can go along with the other in a film")

    def _put_in(self, times: list[Carried]) -> None:
        under = times[0].drawn
        for time in times:  # a later one above the one before
            for name in ("inner", "node"):
                node = Group(type_name="Carrier")
                setattr(time, name, node)
                node.site = time.site
                setattr(node, CARRIER, time)
                held_with(time.drawn, node)
                register_owner(time.by, node)
                _instead(under, node)
                under.parent = node
                node.children[:] = [under]
                under = node

    # -- what an action does to both ----------------------------------------------------------------------
    def changes(self, item, changes: list) -> list:
        """`changes`, of `item`, but for those of the place of what goes along with something it moves too: that has them already."""
        if not self.of or not any(id(c.node) in self.of for c in changes):
            return changes
        moved: dict[int, dict] = {}
        edit = Edit(item, None, 0, 1)
        for c in changes:
            if c.prop in PLACING:
                edit.takes(c.node, c.prop, lambda p, *cur, c=c: c.value(p, cur), adds=c.adds)
                for by in c.by or (item,):
                    moved.setdefault(id(by), {})[id(c.node)] = c.node
        with_it = {id(c.node): [self._moves(c.node, by, moved[id(by)]) for by in (c.by or (item,))]
                   for c in changes if c.prop in PLACING and id(c.node) in self.of}
        for n, its in with_it.items():
            for time, up in filter(None, its):
                if not edit.as_one({n: time.drawn, id(up): up}):
                    raise AttachRefused(f"{_said(item)} moves {which(time.what)} and {which(time.by)}, with which it goes along, each by a "
                                        "way of its own. Move the second and have the first go along, or end that before "
                                        f"(`x.detach()`)", item.site)
        return [c for c in changes if c.prop not in PLACING or None in with_it.get(id(c.node), (None,))]

    def _moves(self, n: Node, item, moved: dict) -> tuple | None:
        """`(the time, the node)`: one of the nodes `moved` holds what `n` goes along with as `item` begins."""
        stack, first = [n], None
        while stack:
            for x in _above(stack.pop()):
                if (time := next((t for t in self.of.get(id(x), ()) if self._now(t, item)), None)) is not None:
                    first = first or time
                    if (up := next((moved[id(up)] for up in reversed(_above(time.by.node)) if id(up) in moved), None)) is not None:
                        return first, up
                    stack.append(time.by.node)
        return None

    def _now(self, time: Carried, item) -> bool:
        """Whether `time` goes on as `item` begins."""
        def begun(play, late: bool) -> bool:
            lens = self.compiler.lens
            return play is None or (lens.over(play, item) if late else lens.begun(play, item) is not False)

        return begun(time.since, time.late) and not (time.until is not None and begun(time.until, time.until_late))

    # -- what says where something stands --------------------------------------------------------------------
    def goes_by(self, node: Node) -> list[Node]:
        """What says how `node`, a Carrier, stands."""
        return self._goes_by([getattr(node, CARRIER).by.node, *[n for n in _above(node)[1:] if not hasattr(n, CARRIER)][:1]])

    def _goes_by(self, nodes: list[Node], so_far: bool = False) -> list[Node]:
        """What says where `nodes` stand: they and what holds them, and what those go along with at any time. `so_far`: before
        the Carriers are put in, by the times worked out until now."""
        out, stack = {}, list(nodes)
        while stack:
            for x in _above(stack.pop()):
                if id(x) not in out:
                    out[id(x)] = x
                    times = self.of.get(id(x), ()) if so_far else [getattr(x, CARRIER)] if hasattr(x, CARRIER) else ()
                    stack += [time.by.node for time in times]
        return [x for x in out.values() if not hasattr(x, CARRIER)]

    # -- where it stands ------------------------------------------------------------------------------------
    def write(self) -> None:
        for times in self.of.values():
            above = _above(times[-1].node)[1:]
            for time in times:
                self._write(time, above)

    def _write(self, time: Carried, above: list[Node]) -> None:
        """What goes along stands at `P(t)⁻¹ H(t) · H(0)⁻¹ P(0)`, by two nodes: `H` is where what it goes along with stands, `P`
        what holds it. Of what else is played at the frames of `0` and of the end each line finds what the lines before it left
        (`Maps`)."""
        c, by, p = self.compiler, time.by.node, above[0] if above else None
        nodes = self._goes_by([by, *above[:1]])
        if any(clip.kind == "step" and self._places(time, prop, clip) for prop in PLACING for clip in time.drawn.clips(prop)):
            self._refuse(time.what, time.by, "an updater says where it is in this film, and not only by how much it moves on", time.site)
        if not any(x.clips(prop) or is_live(*_components(x.base(prop))) for x in nodes for prop in PLACING):
            return  # nothing moves it
        flat = not any(x.clips("rotation") or not _upright(x) for x in nodes)
        begin, end = self._moment(time.since, time.late), None if time.until is None else self._moment(time.until, time.until_late)
        self._put(time.inner, begin, _from(_at(by, True), _at(p, True)), flat)
        now = _from(_at(p, False), _at(by, False))
        self._put(time.node, begin, now, flat)
        if end is None or not self._no_time(time, begin, end):
            stop = c.core.timeline.end if end is None else end.start
            self._put(time.node, self._beat(begin.end, stop, T.Flicks(T.INT64_MAX)), now, flat)
            if end is not None and any(self._instant(x) for x in nodes):  # until it is let go, it goes along at that frame too
                self._put(time.node, self._point(stop, None, end), now, flat)
        if end is not None:
            self._put(time.node, end, _from(_at(p, True), _at(by, True)), flat)

    @staticmethod
    def _places(time: Carried, prop: str, clip) -> bool:
        """Whether a step puts what goes along at a place of the scene, wherever that has gone, and does not only move it on."""
        away = {id(time.node): (time.node, {"translation": np.ones(3, dtype=bool)})}
        for seed in range(2):
            there = _Anywhere(seed, away)
            if _apart(*(_numbers(clip.expr, there.leaf(time.drawn, prop, 0.5, k)) for k in (0, 1))).any():
                return True
        return False

    def _instant(self, n: Node) -> bool:
        """Whether a change of no length places `n` anew."""
        return any(self.compiler.lens.interval(leaf).max == 0 for prop in PLACING
                   for leaf, *_ in self.compiler.written.get((id(n), prop), ()))

    def _moment(self, item, late: bool):
        """The moment that `item` begins, or ends (`late`), as an interval of no length; that of the film for None."""
        c = self.compiler
        iv = c.core.timeline if item is None else c.lens.interval(item)
        return iv if item is not None and iv.max == 0 else self._point(iv.end if late else iv.start, item, iv, late)

    def _point(self, edge, item, near, late: bool = False):
        """An interval of no length at `edge`, the start of `near` or its end (`late`). At its frame it comes right after `item`
        does, before all else for None."""
        c, out = self.compiler, self._beat(edge, edge, 0)
        if item is not None:
            c.item_of[id(out)] = item
        c.turns[id(out)] = item
        c.brief.add(id(out))
        if (got := vars(c).get("_solved")) is not None:
            frames = c._interval_frames(near, got) or (0, 0)
            vars(c).setdefault("_span_frames", {})[id(out)] = (frames[late],) * 2
        return out

    def _beat(self, start, end, longest):
        core = self.compiler.core
        out = core.beat(0, min=0, max=longest, weight=0, label="carried")
        for a, b in ((start, out.start), (end, out.end)):
            core.constrain(a, b, lo=0, hi=0, label="carried")
        return out

    def _no_time(self, time: Carried, begin, end) -> bool:
        """Whether `time` begins and ends at one frame."""
        c = self.compiler
        if c._frames(need=False) is not None:
            a, b = c._solved_pair(begin, end)
            return a[0] == b[0]
        return time.since is not None and c._instant_of(time.since, "end" if time.late else "start") == c._instant_of(
            time.until, "end" if time.until_late else "start")

    @staticmethod
    def _put(node: Node, during, to: tuple, flat: bool) -> None:
        """Has `node` stand so over `during`."""
        L, t = to
        if flat:
            L = np.array(L, dtype=object)
            L[0, 2] = L[1, 2] = L[2, 0] = L[2, 1] = 0.0
        rotation, angle, skew, scale = carried((0.0, 0.0, 0.0, 1.0), 0.0, (0.0, 0.0, 0.0), (1.0, 1.0, 1.0), L)
        for prop, v in {"translation": t, "rotation": rotation, "angle": (angle,), "skew": skew, "scale": scale}.items():
            v = tuple(map(fold, v))
            if node.clips(prop) or any(is_expr(a) or abs(a - b) > 1e-15 for a, b in zip(v, _components(node.base(prop)), strict=True)):
                node.progress(prop, lambda p, *_, v=v: v, during=during, site=node.site)

    # -- who is on the screen, and in what order ---------------------------------------------------------------
    def put_aside(self) -> None:
        """Takes the Carriers out of the tree, until `put_back`."""
        for times in self.of.values():
            _instead(times[-1].node, times[0].drawn)
            self._aside.append(times)

    def put_back(self) -> None:
        while self._aside:
            times = self._aside.pop()
            n, outer = times[0].drawn, times[-1].node
            its = [x for x in n.parent.children if x is n or x.casts is not None and getattr(x.fill_paint.node, "source", None) is n]
            n.parent.children[:] = [x for x in n.parent.children if x is n or not any(x is y for y in its)]
            _instead(n, outer)
            for x in its:  # what it casts goes with it
                x.parent = times[0].inner
            times[0].inner.children[:] = its
            outer.z_index = n.read("z_index", 0)

    def exprs(self) -> list:
        """What the Carriers go by, while they are out of the tree."""
        return [e for n in self.nodes() for clip in n.clips() for e in clip.expr if is_expr(e)]

    def nodes(self) -> list[Node]:
        return [n for times in self.of.values() for time in times for n in (time.node, time.inner)]


def _tops(h) -> list[Node]:
    """What draws `h`, each by itself, but for what it casts: that goes with it."""
    return [n for n in _all_tops(h) if n.casts is None]


def _above(n: Node) -> list[Node]:
    """`n` and the nodes that hold it, the scene's root left out."""
    out = []
    while n is not None and not _is_root(n):
        out.append(n)
        n = n.parent
    return out


def _instead(old: Node, new: Node) -> None:
    """Has `new` stand where `old` does."""
    up = old.parent
    if up is not None:
        up.children[next(k for k, x in enumerate(up.children) if x is old)] = new
    new.parent, old.parent = up, None


def _at(n: Node | None, captured: bool) -> tuple:
    """Where `n` stands: `(its linear part, its place)`. `captured`: at the moment of what reads it."""
    if n is None:
        return np.identity(3), [0.0, 0.0, 0.0]
    at = [[n.read_world(4 * col + row, captured=captured) for col in range(4)] for row in range(3)]
    return np.array([row[:3] for row in at], dtype=object), [row[3] for row in at]


def _from(a: tuple, b: tuple) -> tuple:
    """`a⁻¹ b`."""
    (A, p), (B, q) = a, b
    Ai = inverse(A)
    return matmul3(Ai, B), [row[0] for row in matmul3(Ai, np.array([[y - x, 0.0, 0.0] for x, y in zip(p, q)], dtype=object))]


def _upright(n: Node) -> bool:
    return all(isinstance(c, (int, float)) and abs(c) <= 1e-12 for c in map(fold, n.base("rotation")[:2]))


def _components(v) -> tuple:
    return v if isinstance(v, (tuple, list)) else (v,)


__all__ = ["Carriers"]

"""What goes along with another thing (`cup.attach_to(hand)`), from one moment to another.

Above what draws the cup stand two nodes, Carriers, for each time that it goes along with something. Until then they leave all as
it is; from then on the upper one stands where the hand is and the lower one takes back where the hand was at that moment, so what
is done to the cup goes on under them, in the hand; and at `detach()` they stay as they are then. Neither the hand nor the cup is
changed, and the cup joins nothing.

A Carrier is none of the author's: while the build works out who is on the screen and in what order all is drawn, the cup stands
where it stood without one (`put_aside`).
"""

from __future__ import annotations

import operator
from dataclasses import dataclass, field
from functools import partial

import numpy as np

from palladion import expr as X
from palladion.animation.attach import FIRST, AttachRefused, from_the_start, goes_by_itself, holder
from palladion.animation.follows import Follows, From
from palladion.core import Group, Node, Tracker
from palladion.core import timing as T
from palladion.core.nodes import _Container
from palladion.core.properties import LINEAR, PLACING
from palladion.mobject.effects import cast_by, tie
from palladion.mobject.frame import carried, inverse, is_live, matmul3
from palladion.mobject.in_frame import held_with, is_held
from palladion.mobject.membership import CARRIER, owner_of, register_owner
from palladion.mobject.values import fold, is_expr
from palladion.mobject.world import stands_by

from . import led
from .holding import after
from .led import Lead
from .led import above as _above
from .mapped import _Sum, ends_as_it_starts
from .lens import _operands
from .members import _said, each, which
from .presence import _subtree
from .seats import _tops as _all_tops
from .seats import flat_between, flat_then


@dataclass(eq=False, slots=True)
class Carried:
    """`what`, which `drawn` draws, goes along with `by`, from where `since` begins (None: the film) until `until` does (None: its
    end). `late`: from, or until, where that ends; `alone`: by its own time, and not by that of a lagged group it is a member of.
    `its`: all that draws of what it was said to go along with, of which `by` is the first. `waits`: what changes the two of them in
    time that it shares, until the end of which each goes its own way. `back`: what then takes it from where it was as a lagged group
    began, and until the end of that it goes back to it. `node`: the Carrier that stands where `by` does, and `inner`
    the one in it."""

    what: object
    drawn: Node
    by: object
    its: list
    site: tuple
    since: object = None
    late: bool = False
    until: object = None
    until_late: bool = False
    alone: bool = False
    until_alone: bool = False
    waits: tuple = ()
    back: object = None
    node: Node = None
    inner: Node = None
    was: Node = None
    turned: list = field(default_factory=list)  # `(the item, `its` then, whether that puts `by` in the place of what it went along
    # with before, whether another then takes the place of `by`)` for each change of the shape of `by`
    gone: tuple = ()  # what holds how far those took its outline, in its own coordinates, where no node goes that way: x and y, and z
    jump: tuple = (0.0, 0.0, 0.0)  # how far `by` stands from where it is drawn at first, in the place of the one before

    @property
    def own(self):
        """What `drawn` draws."""
        return next((x for x in self.what.get_family() if x.node is self.drawn), self.what)


class _Scene:
    """The scene, with which goes along what was taken out of an object drawn as one."""

    node = None


_SCENE = _Scene()


class Carriers:
    def __init__(self, compiler):
        self.compiler = compiler
        self.of: dict[int, list[Carried]] = {}  # id of what draws something that goes along -> its times
        self._out: set[int] = set()  # the ids of the nodes of what was taken out of an object drawn as one
        self._aside: list[tuple] = []
        self._depth: dict[int, int] = {}
        self._lines = led.Lines()
        self._leads: dict[int, list] = {}  # id of what draws a member of a group -> `(its lead, the lines that has gone by)`

    # -- when -------------------------------------------------------------------------------------------
    def take(self) -> None:
        """Works out what goes along with what, and puts the nodes in, before anything is planned."""
        c = self.compiler
        lines = [item for item in c.items if "_attach" in vars(item) or item._reshapes is not None or isinstance(item, Follows)]
        first = [(h, got) for h in c._declaring_handles() if h in FIRST and (got := from_the_start(h)) is not None] if FIRST else []
        lens, now = c.lens, {}  # id of what draws -> the time that goes on
        parts = {id(change.item): change for moment in lens.members.moments for change in moment.changes if change.leaves}
        if not first and not parts and not any("_attach" in vars(item) for item in lines) and not self._leading(lines):
            return
        c._frames(need=False)  # several lines of one frame are in turn, and which those are only the frames tell
        self._following = {id(n) for item in c.items if isinstance(item, Follows) for _, n, prop, value, _ in item._sets
                           if prop in PLACING and is_live(*(v.by if isinstance(v, From) else v for v in _components(value)))}
        changes = [change for moment in lens.members.moments for change in moment.changes if change.went]
        events: list[tuple] = []
        self._changers = {id(change.item): change.item for change in changes}
        for item in self._changers.values():
            lens._put(events, (item, lens.late(item)))
            if lens.late(item):
                lens._put(events, (item, False))
        self._changers |= {id(item): item for item in lines if item._reshapes is not None}
        self._change_of = {i: [change for change in changes if change.item is item] for i, item in self._changers.items()}
        for item in (*lines, *(change.item for change in parts.values())):
            lens._put(events, (item, False))
        for h, (to, its, site) in first:
            for n in _tops(h):
                self._begin(now, n, h, its[0], its, site, None, False)
        while events:
            at = [events.pop(0)]
            while events and all(lens._order(x, events[0]) is None for x in at):
                at.append(events.pop(0))
            items = {(id(item), late) for item, late in at}
            come = [change for change in changes if (id(change.item), lens.late(change.item)) in items]
            self._change(now, come, [item for item, late in at if not late and id(item) in self._changers])
            before = dict(now)
            for change in come:
                self._led(now, before, change, lens.late(change.item))
            for item, _ in at:
                if (change := parts.get(id(item))) is not None:  # it is drawn in that for all the film, and goes along with it no more
                    self._out |= {id(n) for h in change.leaves for n in _tops(h)}
                    for h, n in ((h, n) for h in change.leaves for n in _tops(h)):
                        if id(n) not in now:
                            self._begin(now, n, h, _SCENE, [], item.site[:2], item, False)
                if "_attach" in vars(item):
                    self._goes(now, *(None if x is None else lens.at(item, x).tree for x in item._attach), item, item.site[:2])
                elif isinstance(item, Follows):
                    self._lines.take(item)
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
            if by is not None or id(n) in self._out:
                self._begin(now, n, h, by or _SCENE, [] if by is None else _draws(to), site, item, False)

    def _begin(self, now: dict, n: Node, h, by, its: list, site, item, late: bool, waits: tuple = ()) -> Carried:
        if not isinstance(by, Lead) and by is not _SCENE:
            self._check(n, h, by, site)
        now[id(n)] = got = Carried(h, n, by, its, site, item, late, alone=bool(waits), waits=waits)
        self.of.setdefault(id(n), []).append(got)
        return got

    @staticmethod
    def _ends(now: dict, n: Node, item, late: bool, alone: bool = False) -> None:
        if (got := now.pop(id(n), None)) is not None:
            got.until, got.until_late, got.until_alone = item, late, alone

    def _change(self, now: dict, changes: list, begins: list) -> None:
        """What becomes of who goes along with what where `changes`, all that takes another's place at one moment, come
        (`holding.after`) and `begins` begin, which change shapes or put one in another's place. A change of the cup in time that it
        shares with one of its hand goes its own way, from where it begins until the later of the two is over (`_window`)."""
        lens, held = self.compiler.lens, [got for got in now.values() if not isinstance(got.by, Lead) and got.by is not _SCENE]
        there, goes = {id(got.drawn) for got in held}, {id(got.drawn) for got in held if any(c.instead(got.own) is not None for c in changes)}
        comes, gone, now_at = [], [], [*begins, *(c.item for c in changes)]
        for got, x in zip(held, after([(got.own, got.by, got.its) for got in held], changes), strict=True):
            if x.why is not None:
                raise AttachRefused(f"{_said(x.why[1])} {x.why[0]}", x.why[1].site)
            turns = [item for item in begins if item._reshapes is not None and self._changes(item, got.by)]
            if got.waits and not any(item is y for item in now_at for y in got.waits):
                got.waits = ()  # all of that is over
            waits = got.waits or self._window(got, begins)
            if waits:
                own, last = waits[0], waits[-1]
                if got.waits:  # each has gone its own way until now, and does so on: only who they are has changed
                    del now[id(got.drawn)]
                    self.of[id(got.drawn)].remove(got)
                elif not self._later(own):
                    self._ends(now, got.drawn, own, False, True)
                else:  # until its own begins it goes along still, and that takes it from where it was as the group began
                    if x.takes:
                        gone.append((got.drawn, own))
                    else:
                        self._goes_on(now, got, x, turns)
                    for n in {id(n): n for d, _ in x.takes for n in _tops(d)}.values() if x.takes else (got.drawn,):
                        if x.takes:
                            self._begin(now, n, next(d for d, _ in x.takes if any(n is m for m in _tops(d))), x.now, x.its, got.site, own, False
                                        ).turned = [(x.by_what, x.its, True, False)] * (x.now is not got.by) + [(y, x.its, False, False) for y in turns]
                        now[id(n)].back = own
                        self._ends(now, n, own, False, True)
                if not x.ends:
                    comes += [(n, h, x, got, last, True, waits) for n, h in [
                        (n, d) for d, _ in x.takes for n in _tops(d)] or [(got.drawn, got.what)]]
            elif x.ends or x.takes:
                item = x.takes[0][1] if x.takes else next(c.item for c in changes if c.instead(got.own) is not None)
                gone.append((got.drawn, item))
                comes += [(n, d, x, got, item, lens.late(item), ()) for d, item in x.takes for n in _tops(d)]
                got.turned += [(item, got.its, False, False) for item in turns]
            else:
                self._goes_on(now, got, x, turns)
        for n, h, x, was, since, late, waits in comes:
            if id(n) not in there or id(n) in goes or n is was.drawn:  # else it goes along with something already
                self._ends(now, n, since, late)
                self._begin(now, n, h, x.now, x.its, was.site, since, late, waits)
        for n, item in gone:  # it goes along with nothing any more, which is seen where it comes on again
            if all(n is not other for other, *_ in comes):
                if any(play is not item and not self.compiler.before(play, item) for _, play in lens._reach.get(id(n), ())):
                    self._ends(now, n, item, True, True)
                now.pop(id(n), None)

    def _goes_on(self, now: dict, got: Carried, x, turns: list) -> None:
        """`got` goes on with what stands for its hand now, as `x` says, or with the hand as `turns` change its shape."""
        if x.now is not got.by:
            late = self.compiler.lens.late(x.by_what)
            self._ends(now, got.drawn, x.by_what, late)
            got.turned += [(x.by_what, got.its, False, True)] if late else []
            self._begin(now, got.drawn, got.what, x.now, x.its, got.site, x.by_what, late).turned = [(x.by_what, x.its, True, False)]
        else:
            got.its = x.its
            got.turned += [(item, got.its, False, False) for item in turns]

    def _changes(self, item, h, brings: bool = False) -> bool:
        """Whether `item` gives `h` another shape, or puts something in its place, or (`brings`) has begun to put it in another's."""
        lens = self.compiler.lens
        if item._reshapes is not None:
            return any(x is h or x.node is not None and x.node is h.node for x in lens.family(item, item._reshapes))
        return any(change.instead(h) is not None or brings and not lens.late(item) and any(
            x is h for _, t in change.went for x in t.get_family()) for change in self._change_of[id(item)])

    def _window(self, got: Carried, begins: list) -> tuple:
        """What changes what goes along, as one of `begins`, and what it goes along with, in time that the two share: first that one,
        last the one that ends last. Nothing where no two do."""
        if (own := next((item for item in begins if self._changes(item, got.own)), None)) is None:
            return ()
        both = self._changes(own, got.by, brings=True)
        its, last, hands, mine, left = [own], own, [got.by], [got.own] * both, [x for x in self._changers.values() if x is not own]
        while (item := next((x for x in left if any(self._changes(x, h, brings=True) for h in (*hands, *mine)) and any(
                self._share(x, y) for y in its)), None)) is not None:
            left.remove(item)
            its.append(item)
            mine = mine or [got.own]  # what changes it after that goes on with that
            for those in (hands, mine):
                those += [t for change in self._change_of[id(item)] for h in tuple(those) if (to := change.instead(h)) is not None
                          for t in _draws(to)]
            last = item if self._ends_after(item, last) else last
        return (*(x for x in its if x is not last or x is own), last) if both or len(its) > 1 else ()

    def _frames(self, a, b) -> tuple | None:
        """The frames of each of the two, by its own time."""
        c = self.compiler
        return None if c._frames(need=False) is None else c._solved_pair(c._timed(a), c._timed(b))

    def _share(self, a, b) -> bool:
        """Whether some of the time of `a` is of `b` too, or the two are at one moment; or `b` comes after `a` in a lagged group, as whose
        start it finds all."""
        c, lens = self.compiler, self.compiler.lens
        if (got := self._frames(a, b)) is None:
            return lens.begun(a, b) is None or not (lens.over(a, b) or lens.over(b, a))
        (p, q), (r, s) = got
        return max(p, r) < min(q, s) or q <= r and lens.interval(a) is lens.interval(b) and self._later(b) or p == r and not (c._before(a, b) or c._before(b, a))

    def _ends_after(self, a, b) -> bool:
        """Whether `a` ends after `b`, or at one frame with it and is written after it."""
        c = self.compiler
        if (got := self._frames(a, b)) is None:
            first = c.lens._order((b, True), (a, True))
            return c.listed(a) > c.listed(b) if first is None else first
        return (got[0][1], c.listed(a)) > (got[1][1], c.listed(b))

    def _later(self, item) -> bool:
        """Whether `item` begins after the lagged group does that it is a member of, from which on it goes by what it found there."""
        c = self.compiler
        got = None if c._frames(need=False) is None else c._solved_pair(c.lens.interval(item), c._timed(item))
        return got is not None and got[0][0] < got[1][0]

    # -- in a group that follows something ----------------------------------------------------------------
    def _leading(self, lines: list) -> bool:
        """Whether something takes the place of what a group, or a layout, may have stand by a value."""
        members, its = self.compiler.lens.members, any(isinstance(item, Follows) for item in lines)
        return any(its or "_follows" in vars(h) or getattr(owner_of(h), "LAYS_OUT", False) for moment in members.moments
                   for change in moment.changes for s, _ in change.went for h in s.get_family() if h.node is not None)

    def leads(self, node: Node, line) -> list[Node]:
        """The nodes that stand where a group's follow alone has what `node` draws, and go by `line`."""
        return [got.node for got, its in self._leads.get(id(node), ()) if any(x is line for x in its)]

    def _led(self, now: dict, before: dict, change, late: bool) -> None:
        """What takes the place of a member of a group that follows something goes along from there on as the rest of that does.
        `before`: what went along then."""
        lens = self.compiler.lens
        went = {id(x): x for s, _ in change.went for x in lens.family(change.item, s)}
        for t, its in led.comers(change, went):
            found = {}
            for x in its:
                got = before[id(x.node)].by if id(x.node) in before else None
                got = led.lead(x, went, self._lines) if not isinstance(got, Lead) else None if got.goes(went) else got
                found.setdefault(None if got is None else got.by, got)
            if (got := next(filter(None, found.values()), None)) is None:
                continue
            exprs = self._lines.exprs(got.source)
            if not self._moves(exprs, change.item):
                continue
            nodes = led.goes_by(exprs=exprs)[0]
            why = got.why or (len(found) > 1 and "it comes in the place of something else too, which does not")
            for h in each(t):
                for n in _tops(h):
                    if id(n) in now or id(n) in nodes or isinstance(n.parent, _Container):
                        continue  # it goes along with something already, or that follows it, or a layout says where it is
                    mine = self._lines.ways(n)
                    if mine.keys() >= self._lines.ways(got.source).keys():
                        continue  # it follows something itself
                    if mine or id(n) in self._following:
                        why = why or "it follows something itself in this film"
                    if is_held(n) is not is_held(got.source) or (stands_by(h) is None) is not (stands_by(got.h) is None):
                        why = why or "only one of the two stands before the camera by itself (`at_distance`, `fix_in_frame`)"
                    if why:
                        raise AttachRefused(
                            f"{_said(change.item)} puts {which(h)} in the place of {which(got.h)}, whose group follows something that "
                            f"moves later, and {which(h)} can't go along with the group: {why}. Say what {which(h)} itself follows, "
                            "before the first play, or have a `P.Layer` of the group follow", change.item.site)
                    if got.node is None:
                        got.made(change.item.site)
                        self._leads.setdefault(id(got.source), []).append((got, [x for x, _ in self._lines.of.get(id(got.source), ())]))
                    self._begin(now, n, h, got, [got], change.item.site, change.item, late)

    def _depends(self, nodes=(), exprs=(), item=None, values=True) -> tuple[dict, bool]:
        """All that says where `nodes` stand and what `exprs` are as `item` begins (None: at any time), and whether time does
        (`led.goes_by`). Without `values`, only what holds them and what they go along with."""
        lines, follow = self._lines, self.compiler.lens.followers

        def said(n) -> list:
            return [] if not values else lines.exprs(n) if item is None else [v for prop in PLACING for v in lines.now(
                n, prop, lambda line: self._begun(line, False, item)) if is_expr(v)]

        return led.goes_by(nodes, exprs, said=said, stands=lambda r: [x.node for x in follow.now(r, item)], hands=lambda n: [
            t.by.node for t in self.of.get(id(n), ()) if item is None or self._now(t, item)])

    def _moves(self, exprs: list, item) -> bool:
        """Whether what `exprs` go by moves, or may, once `item` has begun."""
        c, (its, by_time) = self.compiler, self._depends(exprs=exprs)
        view = c.s.__dict__.get("_view")
        return by_time or view is not None and id(view) in its or any(
            id(n) in its for h in c._declaring_handles() if vars(h).get("_updaters") for n in h.family_nodes()) or any(
            x.node is not None and id(x.node) in its for play in c.items if not c.lens.over(play, item)
            for h in _operands(play) for x in c.lens.family(play, h))

    @staticmethod
    def _refuse(h, by, why: str, site) -> None:
        raise AttachRefused(f"{which(h)} can't go along with {which(by)}: {why}", site)

    def _check(self, n: Node, h, by, site) -> None:
        def refuse(why: str):
            self._refuse(h, by, why, site)

        if (how := goes_by_itself(by.node)) in ("cloth", "many"):
            refuse("that is cloth, of which every point goes its own way. Attach to what it is pinned to" if how == "cloth" else
                   "that is many things, a rope's rods or copies, of which each goes its own way. Attach to one that is a thing by itself")
        if any(goes_by_itself(x) in ("loose", "many") for x in _subtree(n)):
            refuse("it falls and rolls by itself, as a thing of a P.Loose. Name it in that one's held= and move it with `.animate` until "
                   "`loose.release(x)`, or leave it out of the things and name it in touches=")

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
        if id(n) in self._depends([by.node])[0]:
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
                register_owner(time.what if time.by is _SCENE else time.by, node)
                _instead(under, node)
                under.parent = node
                node.children[:] = [under]
                under = node

    # -- what an action does to both ----------------------------------------------------------------------
    def changes(self, item, changes: list) -> list:
        """`changes`, of `item`, but for those of the place of what goes along with something it moves too, itself or by what that
        follows: they have come to it already."""
        along = {id(c.node): time for c in changes if self.of and c.prop in PLACING and (time := self._time(c.node, item)) is not None}
        if not along:
            return changes
        self._refuse_turned(item, changes)
        mine: dict[int, tuple] = {}  # by the id of an edit: it, and what it moves
        for c in changes:
            for by in c.by or (item,) if c.prop in PLACING else ():
                mine.setdefault(id(by), (by, {}))[1][id(c.node)] = c.node
        led_by = {(i, k): self._leads_it(item, by, moved[i], time, moved) for k, (by, moved) in mine.items() for i, time in along.items() if i in moved}

        def stays(c) -> bool:
            its = {led_by[id(c.node), id(by)] for by in c.by or (item,)} if id(c.node) in along and c.prop in PLACING else {False}
            if len(its) > 1:
                time = along[id(c.node)]
                raise AttachRefused(f"{_said(item)} moves {which(time.what)} by itself and together with {which(time.by)}, with which it "
                                    "goes along, in one group. Play the two apart", item.site)
            return not its.pop()

        return [c for c in changes if stays(c)]

    def _leads_it(self, item, edit, n: Node, time: Carried, moved: dict) -> bool:
        """Whether `edit`, of `item`, which moves `n` and all of `moved`, moves what `n` goes along with too, as `time` says: then it comes to `n`
        only by that. It is told by who is moved, and never by how."""
        by = time.by
        its = self._depends([by.node], item=item, values=False)[0]
        if (both := its.keys() & moved.keys()):
            if _each_its_own(edit, n, both):
                raise AttachRefused(f"{_said(edit)} moves {which(time.what)} and {which(by)}, with which it goes along, each by a way of its "
                                    "own. Move the second and have the first go along, or end that before (`x.detach()`)", edit.site)
            return True
        its = self._depends([by.node], item=item)[0]
        if (both := its.keys() & moved.keys()):
            what = which(next(x for h in self.compiler._declaring_handles() for x in h.get_family() if x.node is not None and id(x.node) in both))
            raise AttachRefused(f"{_said(edit)} moves {which(time.what)}, and {which(by)}, with which it goes along, only through what that "
                                f"follows. Move {what} alone, or name {which(by)} in the group too", edit.site)
        return False

    def _time(self, n: Node, item) -> Carried | None:
        """By which `n`, or what holds it, goes along with something as `item` begins."""
        return next((t for x in _above(n) for t in self.of.get(id(x), ()) if self._now(t, item)), None)

    def _refuse_turned(self, item, changes: list) -> None:
        """What goes along with the turn or the size of a group's follow has that about a point of its own, which `item`, a move of
        the group, would take along for the others."""
        for c in changes:
            got = next((t for t in self.of.get(id(c.node), ()) if isinstance(t.by, Lead) and t.since is not item and self._now(t, item)), None)
            if got is None or c.prop not in PLACING or ends_as_it_starts(c):
                continue
            turns = [e for (prop, _), es in self._lines.ways(got.by.source).items() if prop in LINEAR for e in es]
            if self._moves(turns, item):
                raise AttachRefused(
                    f"{_said(item)} moves {which(got.what)}, which {_said(got.since)} put in the place of {which(got.by.h)}, and the group "
                    "of that turns, or is sized, by a value that changes later. Have a `P.Layer` of the group follow, in which each "
                    "has its place", item.site)

    def _now(self, time: Carried, item) -> bool:
        """Whether `time` goes on as `item` begins."""
        return self.begun(time, item) and not (time.until is not None and self._begun(time.until, time.until_late, item, time.until_alone))

    def begun(self, time: Carried, item) -> bool:
        """Whether `time` has begun as `item` does: until then its Carriers leave all as it is."""
        return self._begun(time.since, time.late, item, time.alone)

    def _begun(self, play, late: bool, item, alone: bool = False) -> bool:
        lens = self.compiler.lens
        if alone and play is not item and (got := self._frames(play, item)) is not None and (late or got[0][0] != got[1][0]):
            return got[0][late] <= got[1][0]
        return play is None or (lens.over(play, item) if late else lens.begun(play, item) is not False)

    # -- what says where something stands --------------------------------------------------------------------
    def goes_by(self, node: Node) -> list[Node]:
        """What says how `node`, a Carrier, stands."""
        return self._goes_by([getattr(node, CARRIER).by.node, *[n for n in _above(node)[1:] if not hasattr(n, CARRIER)][:1]])

    def _goes_by(self, nodes: list[Node]) -> list[Node]:
        """What says where `nodes` stand: they and what holds them, and what those go along with at any time."""
        return [x for x in self._depends(nodes, values=False)[0].values() if not hasattr(x, CARRIER)]

    def _chain(self, node: Node) -> list[Carried]:
        """The times by which `node`, or what holds it, goes along with something, and those by which that does."""
        out, stack = {}, [node]
        while stack:
            for x in _above(stack.pop()):
                if (time := getattr(x, CARRIER, None)) is not None and id(time) not in out:
                    out[id(time)] = time
                    stack.append(time.by.node)
        return list(out.values())

    def _deep(self, time: Carried) -> int:
        """In how many steps `time` goes along with something: 1 where that goes along with nothing."""
        if (got := self._depth.get(id(time))) is None:
            got = self._depth[id(time)] = 1 + max((self._deep(t) for n in (time.by.node, self.of[id(time.drawn)][-1].node.parent)
                                                   if n is not None for t in self._chain(n)), default=0)
        return got

    # -- where it stands ------------------------------------------------------------------------------------
    def go_there(self) -> None:
        """Writes what no node goes of the way of a change of shape: a part goes elsewhere than the whole, each part goes there by
        itself, or the change takes no time."""
        c = self.compiler
        for time in (time for times in self.of.values() for time in times):
            for item, its, over, passes in time.turned:  # `passes`: it is where it was at its end, for another stands there
                c.current = item
                if (got := c.shapes.beside_the_way(item, {id(x.node) for x in its}, time.by.node, over)) is None:
                    continue
                far, beyond, clock, brief = got
                if over:
                    time.jump = (*far, 0.0)[:3]
                if not beyond or brief and (over or passes):
                    continue
                deep = not self._flat(time.by.node) or any(is_expr(z) or z for (_, _, *up), _ in beyond for z in up)
                time.gone += tuple(_none_yet(time.site) for _ in range(1 + deep - len(time.gone)))
                back, ways = inverse(_at(time.by.node, True)[0]), []
                for (x, y, *up), share in beyond:
                    ways.append((matmul3(back, np.array([[x, -y, 0.0], [y, x, 0.0], [*up, 0.0, 0.0, 0.0][:3]], dtype=object)), share))

                def fn(p, *cur, rows, clock=clock, over=over, brief=brief):
                    p, out = clock.progress(p), list(cur)
                    for its, share in rows:
                        u, v = (1.0, 0.0) if brief else share(p)
                        u = u - 1.0 if over else u
                        out = [a + u * row[0] + v * row[1] for a, row in zip(out, its, strict=True)]
                    return tuple(out)

                for held, pick in zip(time.gone, (lambda m: m[:2], lambda m: [m[2], (0.0, 0.0)])):
                    held.progress("value", partial(fn, rows=[(pick(m), share) for m, share in ways]), during=clock.interval,
                                  release=passes, site=item.site)
        c.current = None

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
        nodes, gone = self._goes_by([by, *above[:1]]), time.gone
        if any(clip.kind == "step" and self._places(time, prop, clip) for prop in PLACING for clip in time.drawn.clips(prop)):
            self._refuse(time.what, time.by, "an updater says where it is in this film, and not only by how much it moves on", time.site)
        for clip in by.clips("geometry") if hasattr(by, "warp") else ():
            item = c.item_of.get(id(clip.interval))
            if not clip.release and (item is None or self._now(time, item)) and not self._rests(by, clip) and _bent(clip):
                raise AttachRefused(f"{_said(item) if item else 'an animation'} bends {which(time.by)}, with which {which(time.what)} "
                                    "goes along, and a bend has no place, turn or size to go by. Write a change into the bent shape, "
                                    "whose way it goes, `Transform(x, x.copy().apply_function(f))`, or end that before "
                                    "(`x.detach()`)", item.site if item else time.site)
        chain = {id(t): t for n in (time.by.node, *above[:1]) for t in self._chain(n)}.values()
        shaped = any(t.gone for t in (time, *chain))
        if not shaped and not any(is_expr(x) or x for t in (time, *chain) for x in t.jump) and not any(
                c.changed(x, prop) or is_live(*_components(x.base(prop))) for x in nodes for prop in PLACING) and not any(map(goes_by_itself, nodes)):
            return  # nothing moves it
        self._refuse_flat(time, by, p)
        flat = self._flat(*nodes)
        begin, end = self._moment(time, time.since, time.late, time.alone), None if time.until is None else self._moment(
            time, time.until, time.until_late, time.until_alone)
        A, at = _at(p, True)
        there = _from(_at(by, True, gone), (A, [x + d for x, d in zip(at, time.jump)]))
        fresh = time.back is not None and time.since is not None and c.lens.interval(time.since) is c.lens.interval(time.back)
        self._put(time.inner, begin, there if not fresh else _from(_at(by, True, gone), (A, at)), flat)
        now = _from(_at(p, False), _at(by, False, gone))
        self._put(time.node, begin, now, flat)
        if end is None or not self._no_time(time, begin, end):
            stop = c.core.timeline.end if end is None else end.start
            during = self._beat(begin.end, stop, T.Flicks(T.INT64_MAX))
            self._put(time.node, during, now, flat)
            if fresh:  # what `back` takes at that very moment is from before `by` jumps
                self._put(time.inner, during, there, flat)
            if end is not None:  # until it is let go, it goes along at that frame too
                self._put(time.node, self._point(time, stop, None, end), now, flat)
        if end is not None:
            self._put(time.node, end, _from(_at(p, True), _at(by, True, gone)), flat)
        if time.back is not None:
            time.was = Group(type_name="Was")
            time.was.site = time.site
            B, at = _at(by, True, gone)
            jump = time.jump if fresh else (0.0,) * 3
            first = self._moment(time, time.back, False, False)
            c.turns[id(first)] = time.back, .45  # once all that begins there has
            self._put(time.was, first, _from(_at(p, True), (B, [x - d for x, d in zip(at, jump)])), flat)
            for prop in PLACING:
                n = getattr(Group, prop).components
                time.node.progress(prop, lambda p, *cur, prop=prop, n=n: tuple(a + (time.was.read(prop, k) - a) * time.back.alpha(p)
                                   for k, a in zip(range(n), cur, strict=True)),
                                   during=self._beat(end.end, c._timed(time.back).end, T.Flicks(T.INT64_MAX)), site=time.site)

    def _refuse_flat(self, time: Carried, by: Node, p: Node | None) -> None:
        """What has no size has no place on it that another could keep."""
        c = self.compiler

        def flat(n, item, late=False) -> bool:
            return flat_then(c, [x for x in _above(n) if not hasattr(x, CARRIER)], item, late)

        if flat(by, time.since, time.late) or any(flat(by, item) for item, *_ in time.turned):
            self._refuse(time.what, time.by, "that has no size at that moment, so nothing says how the one lies on the other. Write the "
                         "line once it has one", time.site)
        if p is not None and time.until is not None and flat(p, time.until, time.until_late):
            self._refuse(time.what, time.by, f"it is let go in {which(getattr(p, '_palladion_owner', None) or time.what)}, which has no "
                         "size at that moment. Let it go once that has one", time.site)
        if p is not None and c._frames(need=False) is not None:
            (a, b), (_, last) = (c._solved_pair(iv, iv)[0] for iv in (
                c.core.timeline if time.since is None else c.lens.interval(time.since), c.core.timeline if time.until is None else
                c.lens.interval(time.until)))
            if (at := flat_between(c, [x for x in _above(p) if not hasattr(x, CARRIER)], b if time.late else a, last)) is not None:
                self._refuse(time.what, time.by, f"what it is drawn in has no size on frame {at}, and is still to leave it where that is. "
                             "End that before (`x.detach()`), or let it have a size there", time.site)

    def _flat(self, *nodes: Node) -> bool:
        """Whether nothing by which `nodes` stand is ever turned out of the plane."""
        return not any(self.compiler.changed(x, "rotation") or not _upright(x) or goes_by_itself(x) for x in self._goes_by(nodes))

    @staticmethod
    def _places(time: Carried, prop: str, clip) -> bool:
        """Whether a step puts what goes along at a place of the scene, wherever that has gone, and does not only move it on: by how
        it is written, more of what that reads goes on with it than its own place does, or that isn't told."""
        def goes(r) -> dict | None:
            if r.channel == "property":
                return None if r.node is time.node else {}
            its, by = ([] if n is None else _above(n) for n in (r.node, r.frame))
            mine, framed = (any(n is time.node for n in x) for x in (its, by))
            if not mine:
                return None if framed or r.channel != "world" and any(n is r.node for n in _above(time.node)) else {}
            if framed or r.channel == "world" and r.component < 12:
                return {}
            return {(id(r.frame), r.captured, r.component % (4 if r.channel == "world" else 3)): 1.} if (
                r.channel == "world" or r.channel.endswith("_box")) else None

        try:
            return any(_goes_on_by(e, goes, {}) != {} for e in clip.expr)
        except RecursionError:
            return True

    def _rests(self, by: Node, clip) -> bool:
        """Whether what bends `by` says that it has passed over it by then (a wave)."""
        its = [item for item in self.compiler.writers(by, "geometry") if item.site[:2] == clip.site[:2]]
        return bool(its) and all(hasattr(item, "_passes") and item._passes() for item in its)

    def _moment(self, time: Carried, item, late: bool, alone: bool):
        """The moment that `item` begins, or ends (`late`), as an interval of no length; that of the film for None."""
        c = self.compiler
        iv = c.core.timeline if item is None else c._timed(item) if alone else c.lens.interval(item)
        return iv if item is not None and "_attach" in vars(item) else self._point(time, iv.end if late else iv.start, item, iv, late)

    def _point(self, time: Carried, edge, item, near, late: bool = False):
        """An interval of no length at `edge`, the start of `near` or its end (`late`). At its frame it comes right after `item`
        does, before all else for None."""
        c, out = self.compiler, self._beat(edge, edge, 0)
        if item is not None:
            c.item_of[id(out)] = item
        # What goes along with what goes along finds that as it was before; and where an item is over is after where it begins.
        c.turns[id(out)] = item, .5 * late + .4 / self._deep(time)
        c.brief.add(id(out))
        if late:
            c.ends.add(id(out))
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
            beside = n.parent.children if n.parent is not None else [n]  # (None: it never comes on the screen)
            its = [x for x in beside if x is n or x.casts is not None and getattr(x.fill_paint.node, "source", None) is n]
            beside[:] = [x for x in beside if x is n or not any(x is y for y in its)]
            _instead(n, outer)
            for x in its:  # what it casts goes with it
                x.parent = times[0].inner
            times[0].inner.children[:] = its
            outer.z_index = n.read("z_index", 0)
            if n.clips("paint_rank") or n.base("paint_rank"):
                outer.paint_rank = n.read("paint_rank", 0)
        self.compiler.core.root.add(*(time.was for times in self.of.values() for time in times if time.was is not None))
        for its in self._leads.values():  # they draw nothing, and are only read
            self.compiler.core.root.add(*(got.node for got, _ in its))

    def exprs(self) -> list:
        """What the Carriers go by, while they are out of the tree."""
        return [e for n in self.nodes() for clip in n.clips() for e in clip.expr if is_expr(e)]

    def nodes(self) -> list[Node]:
        return [n for times in self.of.values() for time in times for n in (time.node, time.inner, time.was, *time.gone) if n is not None]


def _tops(h) -> list[Node]:
    """What draws `h`, each by itself, but for what it casts: that goes with it."""
    return [n for n in _all_tops(h) if n.casts is None]


def _each_its_own(edit, n: Node, others) -> bool:
    """Whether `edit` puts `n` and one of `others`, by their ids, each in a place of its own: it says so itself (`Swap`), or its chain
    recorded for one another edit than for the other (`arrange`), where a move of a group is one for all."""
    if (views := getattr(edit, "_views", None)) is None:
        return getattr(edit, "EACH_ITS_OWN", False)
    ops = {id(v._real.node): [op[:-1] for op in v._ops] for v in views.views.values() if v._ops}
    return any(not _alike(ops.get(id(n), []), ops[i]) for i in others if i in ops)


def _alike(a, b) -> bool:
    if isinstance(a, (list, tuple, np.ndarray)) and isinstance(b, (list, tuple, np.ndarray)):
        return len(a) == len(b) and all(map(_alike, a, b))
    return a is b or not is_expr(a) and not is_expr(b) and type(a) is type(b) and bool(a == b)


def _instead(old: Node, new: Node) -> None:
    """Has `new` stand where `old` does."""
    up = old.parent
    if up is not None:
        up.children[next(k for k, x in enumerate(up.children) if x is old)] = new
    new.parent, old.parent = up, None


def _bent(clip) -> bool:
    """Whether `clip`, which bends an outline, leaves it bent: at its end, as it is written, a point is not itself."""
    try:
        return any(_some_left(_chosen(e, {}) - X.param(k + 1)) for k, e in enumerate(X.substitute(clip.expr, {0: 1.0})))
    except RecursionError:
        return True


def _some_left(v) -> bool:
    """Whether `v`, as it is written, is not 0."""
    its = _Sum()
    its.TERMS = 4096  # several turns and sizes, one in the other
    return any(k or abs(share) > 1e-9 for k, share in its._terms(X.lift(v)).items())


def _chosen(e, done: dict):
    """`e`, with what is taken wherever that is known by now."""
    if id(e) not in done:
        if e.op == X.Op.Select and not is_expr(on := fold(e.args[0])):
            got = _chosen(e.args[1 if on else 2], done)
        elif e.op in _DOES:
            got = _DOES[e.op](*(_chosen(a, done) for a in e.args))
        else:
            got = e
        done[id(e)] = got, e
    return done[id(e)][0]


def _goes_on_by(e, goes, done: dict) -> dict | None:
    """By how much `e` goes on as what it reads does, by how it is written: `{what goes on: its share}`; None where it does by no
    share. `goes(r)`: that of a read. What only says which of two is taken has no part in it."""
    if id(e) in done:
        return done[id(e)][0]
    if e.op == X.Op.Read:
        got = goes(e.owner)
    elif e.op in (X.Op.Select, X.Op.Min, X.Op.Max):  # whichever it is, where all go on alike
        a, b = (_goes_on_by(x, goes, done) for x in e.args[-2:])
        got = a if None not in (a, b) and not any(_some_left(a.get(k, 0.0) - b.get(k, 0.0)) for k in {**a, **b}) else None
    else:
        its = [_goes_on_by(a, goes, done) for a in e.args]
        a, b = its[0] if its else {}, its[-1] if its else {}
        if None in its:
            got = None
        elif not any(its):
            got = {}
        elif e.op in (X.Op.Add, X.Op.Sub):
            got = {k: _DOES[e.op](a.get(k, 0.0), b.get(k, 0.0)) for k in {**a, **b}}
        elif e.op == X.Op.Neg:
            got = {k: -v for k, v in a.items()}
        elif e.op == X.Op.Mul and not (a and b):
            got = {k: v * fold(e.args[0 if b else 1]) for k, v in (a or b).items()}
        elif e.op == X.Op.Div and not b:
            got = {k: v / fold(e.args[1]) for k, v in a.items()}
        else:
            got = None
        got = got and {k: v for k, v in got.items() if _some_left(v)}
    done[id(e)] = got, e
    return got


_DOES = {X.Op.Add: operator.add, X.Op.Sub: operator.sub, X.Op.Mul: operator.mul, X.Op.Div: operator.truediv, X.Op.Neg: operator.neg}


def _none_yet(site) -> Tracker:
    out = Tracker(type_name="Gone")
    out.site, out.value = site, (0.0, 0.0)
    return out


def _draws(h) -> list:
    return [m for m in h.get_family() if m.node is not None]


def _at(n: Node | None, captured: bool, gone: tuple = ()) -> tuple:
    """Where `n` stands: `(its linear part, its place)`, as far on as `gone` says in its own coordinates. `captured`: at the
    moment of what reads it."""
    if n is None:
        return np.identity(3), [0.0, 0.0, 0.0]
    at = [[n.read_world(4 * col + row, captured=captured) for col in range(4)] for row in range(3)]
    d = ([held.read("value", k, captured=captured) for held in gone for k in range(2)] + [0.0] * 3)[:3]
    return np.array([row[:3] for row in at], dtype=object), [row[3] + sum(a * x for a, x in zip(row, d)) for row in at]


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

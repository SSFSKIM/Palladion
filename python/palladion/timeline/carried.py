"""What goes along with another thing (`cup.attach_to(hand)`), from one moment to another.

Above what draws the cup stand two nodes, Carriers, for each time that it goes along with something. Until then they leave all as
it is; from then on the upper one stands where the hand is and the lower one takes back where the hand was at that moment, so what
is done to the cup goes on under them, in the hand; and at `detach()` they stay as they are then. Neither the hand nor the cup is
changed, and the cup joins nothing.

A Carrier is none of the author's: while the build works out who is on the screen and in what order all is drawn, the cup stands
where it stood without one (`put_aside`).
"""

from __future__ import annotations

from dataclasses import dataclass, field, replace
from functools import partial

import numpy as np

from palladion import expr as X
from palladion.animation.attach import FIRST, AttachRefused, from_the_start, holder
from palladion.animation.follows import Follows, From
from palladion.core import Group, Node, Tracker
from palladion.core import timing as T
from palladion.core.nodes import _Container
from palladion.core.properties import LINEAR, PLACING
from palladion.mobject.effects import cast_by, tie
from palladion.mobject.frame import carried, inverse, is_live, matmul3
from palladion.mobject.in_frame import held_with, is_held
from palladion.mobject.membership import CARRIER, _is_root, owner_of, register_owner
from palladion.mobject.values import fold, is_expr
from palladion.mobject.world import stands_by

from . import led
from .holding import after
from .led import Lead
from .mapped import _apart, _numbers, ends_as_it_starts
from .lens import _operands
from .members import _said, each, which
from .moves import Edit, _Anywhere, same_way
from .seats import _tops as _all_tops
from .seats import flat_between, flat_then


@dataclass(eq=False, slots=True)
class Carried:
    """`what`, which `drawn` draws, goes along with `by`, from where `since` begins (None: the film) until `until` does (None: its
    end). `late`: from, or until, where that ends. `its`: all that draws of what it was said to go along with, of which `by` is the
    first. `node`: the Carrier that stands where `by` does, and `inner` the one in it."""

    what: object
    drawn: Node
    by: object
    its: list
    site: tuple
    since: object = None
    late: bool = False
    until: object = None
    until_late: bool = False
    node: Node = None
    inner: Node = None
    turned: list = field(default_factory=list)  # `(the item, `its` then, whether that puts `by` in the place of what it went along
    # with before, whether another then takes the place of `by`)` for each change of the shape of `by`
    gone: tuple = ()  # what holds how far those took its outline, in its own coordinates, where no node goes that way: x and y, and z
    jump: tuple = (0.0, 0.0)  # how far `by` stands from where it is drawn at first, in the place of the one before

    @property
    def own(self):
        """What `drawn` draws."""
        return next((x for x in self.what.get_family() if x.node is self.drawn), self.what)


class Carriers:
    def __init__(self, compiler):
        self.compiler = compiler
        self.of: dict[int, list[Carried]] = {}  # id of what draws something that goes along -> its times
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
        if not first and not any("_attach" in vars(item) for item in lines) and not self._leading(lines):
            return
        c._frames(need=False)  # several lines of one frame are in turn, and which those are only the frames tell
        self._following = {id(n) for item in c.items if isinstance(item, Follows) for _, n, prop, value, _ in item._sets
                           if prop in PLACING and is_live(*(v.by if isinstance(v, From) else v for v in _components(value)))}
        changes = [change for moment in lens.members.moments for change in moment.changes if change.went]
        events: list[tuple] = []
        for item in {id(change.item): change.item for change in changes}.values():
            lens._put(events, (item, lens.late(item)))
        for item in lines:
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
            self._change(now, come, [item for item, _ in at if item._reshapes is not None])
            before = dict(now)
            for change in come:
                self._led(now, before, change, lens.late(change.item))
            for item, _ in at:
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
            if by is not None:
                self._begin(now, n, h, by, _draws(to), site, item, False)

    def _begin(self, now: dict, n: Node, h, by, its: list, site, item, late: bool) -> Carried:
        if not isinstance(by, Lead):
            self._check(n, h, by, site)
        now[id(n)] = got = Carried(h, n, by, its, site, item, late)
        self.of.setdefault(id(n), []).append(got)
        return got

    @staticmethod
    def _ends(now: dict, n: Node, item, late: bool) -> None:
        if (got := now.pop(id(n), None)) is not None:
            got.until, got.until_late = item, late

    def _change(self, now: dict, changes: list, shaped: list) -> None:
        """What `changes` and `shaped`, all that takes another's place or another shape at one moment, make of who goes along with
        what (`holding.after`)."""
        lens, held = self.compiler.lens, [got for got in now.values() if not isinstance(got.by, Lead)]
        if not held:
            return
        ids = [(item, {i for h in lens.family(item, item._reshapes) if h.node is not None for i in (id(h), id(h.node))}) for item in shaped]
        begins = []
        for got, x in zip(held, after([(got.own, got.by, got.its) for got in held], changes, ids), strict=True):
            if x.why is not None:
                raise AttachRefused(f"{_said(x.why[1])} {x.why[0]}", x.why[1].site)
            own = x.takes[0][1] if x.takes else next((item for item, i in ids if id(got.own) in i or id(got.drawn) in i), None)
            if x.ends:
                self._ends(now, got.drawn, next(c.item for c in changes if c.instead(got.own) is not None), any(
                    lens.late(c.item) for c in changes if c.instead(got.own) is not None))
                continue
            if x.both:  # each goes there by itself, and from the end of that on they go along
                self._ends(now, got.drawn, own, False)
                since = max((own, x.by_what), key=lambda item: (not lens.late(item), next(
                    k for k, other in enumerate(self.compiler.items) if other is item)))  # the last of the two to end
                begins += [(x, got, n, h, since, True) for n, h in (
                    [(n, d) for d, _ in x.takes for n in _tops(d)] or [(got.drawn, got.what)])]
            elif x.takes:
                begins += [(x, got, n, d, item, lens.late(item)) for d, item in x.takes for n in _tops(d)]
            elif x.now is not got.by:
                late = lens.late(x.by_what)
                self._ends(now, got.drawn, x.by_what, late)
                got.turned += [(x.by_what, got.its, False, True)] if late else []
                begins.append((x, got, got.drawn, got.what, x.by_what, late))
            elif x.by_what is not None:
                got.turned.append((x.by_what, got.its, False, False))
            else:
                got.its = x.its
        there, goes = {id(got.drawn) for got in held}, {id(got.drawn) for got in held if any(c.instead(got.own) is not None for c in changes)}
        for x, was, n, h, since, late in begins:
            if x.takes and not x.both and id(n) in there and id(n) not in goes:
                continue  # it goes along with something already
            self._ends(now, n, since, late)
            got = self._begin(now, n, h, x.now, x.its, was.site, since, late)
            got.turned += [] if x.takes or x.both else [(x.by_what, x.its, True, False)]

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
            nodes, by_time = led.reads(exprs)
            if not by_time and not self._moved(nodes, change.item):
                continue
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

    def _moved(self, nodes: dict, item) -> bool:
        """Whether something moves one of `nodes`, or may, once `item` has begun; or what ever takes the place of one."""
        c, nodes, stack = self.compiler, dict(nodes), list(nodes.values())
        while stack:
            h, changes = c.lens.went.get(id(stack.pop()), (None, ()))
            for m in (m for change in changes if (t := change.instead(h)) is not None for m in t.get_family() if m.node is not None):
                if id(m.node) not in nodes:
                    nodes[id(m.node)] = m.node
                    stack.append(m.node)
        ids = set(nodes)
        ids |= {id(x) for x in self._goes_by(list(nodes.values()), so_far=True)}
        view = c.s.__dict__.get("_view")
        return view is not None and id(view) in ids or any(
            id(n) in ids for h in c._declaring_handles() if vars(h).get("_updaters") for n in h.family_nodes()) or any(
            x.node is not None and id(x.node) in ids for play in c.items if not c.lens.over(play, item)
            for h in _operands(play) for x in c.lens.family(play, h))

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
        """`changes`, of `item`, but for those of the place of what goes along with something it moves too, itself or by what that
        follows: they have come to it already."""
        along = {id(c.node): time for c in changes if self.of and c.prop in PLACING and (time := self._time(c.node, item)) is not None}
        if not along:
            return changes
        self._refuse_turned(item, changes)
        moved = {id(c.node) for c in changes if c.prop in PLACING}
        if not any(moved & self._led_by(time.by.node, item).keys() for time in along.values()):
            return changes  # what it does is their own
        edits: dict[int, Edit] = {}
        for c in changes:
            for by in c.by or (item,) if c.prop in PLACING else ():
                edits.setdefault(id(by), Edit(item, None, 0, 1)).takes(c.node, c.prop, lambda p, *cur, c=c: c.value(p, cur), adds=c.adds)
        stood: dict[tuple, tuple] = {}
        return [c for c in changes if id(c.node) not in along or c.prop not in PLACING or not all(
            self._has_it(item, c.node, along[id(c.node)], edits[id(by)], stood) for by in c.by or (item,))]

    def _has_it(self, item, n: Node, time: Carried, edit: Edit, stood: dict) -> bool:
        """Whether `n` has all that `edit` does to it by what it goes along with, as `time` says. That is told from what the edit is
        written by, in each span of its time (`Edit.spans`), wherever things stand."""
        ways = [edit.nodes[i] for i in edit.nodes.keys() & self._led_by(time.by.node, item).keys()]
        if not ways:
            return False
        if (at := edit.spans([n, *ways])) is not None:
            for p in at:
                if (id(edit), p) not in stood:
                    stood[id(edit), p] = _Stood.on_the_way(self, edit, p)
            states = [stood[id(edit), p] for p in at]
            its = [_taken(time.by.node, was, now) for was, now in states]
            if all(same_way(m, edit.takes_to(n, was, p)) for m, (was, _), p in zip(its, states, at, strict=True)):
                return True
            if all(same_way(m, np.identity(4)) for m in its):
                return False
        what = "" if any(id(x) in edit.nodes for x in _above(time.by.node)) else "what "
        raise AttachRefused(f"{_said(item)} moves {which(time.what)} and {what}{which(time.by)}, with which it goes along"
                            f"{what and ', goes by'}, each by a way of its own. Move the second and have the first go along, or end that "
                            "before (`x.detach()`)", item.site)

    def _led_by(self, n: Node, item) -> dict[int, Node]:
        """What says where `n` stands as `item` begins: it and what holds it, what those follow, and what they go along with."""
        out, stack, lens = {}, [n], self.compiler.lens
        while stack:
            for x in _above(stack.pop()):
                if id(x) in out:
                    continue
                out[id(x)] = x
                stack += [t.by.node for t in self.of.get(id(x), ()) if self._now(t, item)]
                said = [v for prop in PLACING for v in self._lines.now(x, prop, lambda line: self._begun(line, False, item)) if is_expr(v)]
                stack += [m for read in led.reads(said)[0].values() for m in lens.stands(read, item)] if said else []
        return out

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
            nodes, by_time = led.reads(turns)
            if by_time or self._moved(nodes, item):
                raise AttachRefused(
                    f"{_said(item)} moves {which(got.what)}, which {_said(got.since)} put in the place of {which(got.by.h)}, and the group "
                    "of that turns, or is sized, by a value that changes later. Have a `P.Layer` of the group follow, in which each "
                    "has its place", item.site)

    def _now(self, time: Carried, item) -> bool:
        """Whether `time` goes on as `item` begins."""
        return self.begun(time, item) and not (time.until is not None and self._begun(time.until, time.until_late, item))

    def begun(self, time: Carried, item) -> bool:
        """Whether `time` has begun as `item` does: until then its Carriers leave all as it is."""
        return self._begun(time.since, time.late, item)

    def _begun(self, play, late: bool, item) -> bool:
        lens = self.compiler.lens
        return play is None or (lens.over(play, item) if late else lens.begun(play, item) is not False)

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
                    time.jump = far
                if not beyond or brief and (over or passes):
                    continue
                time.gone = time.gone or tuple(_none_yet(time.site) for _ in range(2 - self._flat(time.by.node)))
                back, ways = inverse(_at(time.by.node, True)[0]), []
                for (x, y), share in beyond:
                    ways.append((matmul3(back, np.array([[x, -y, 0.0], [y, x, 0.0], [0.0, 0.0, 0.0]], dtype=object)), share))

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
            if not clip.release and _bent(clip) and (item is None or self._now(time, item)):
                raise AttachRefused(f"{_said(item) if item else 'an animation'} bends {which(time.by)}, with which {which(time.what)} "
                                    "goes along, and a bend has no place, turn or size to go by. Write a change into the bent shape, "
                                    "whose way it goes, `Transform(x, x.copy().apply_function(f))`, or end that before "
                                    "(`x.detach()`)", item.site if item else time.site)
        chain = {id(t): t for n in (time.by.node, *above[:1]) for t in self._chain(n)}.values()
        shaped = any(t.gone for t in (time, *chain))
        if not shaped and not any(is_expr(x) or x for t in (time, *chain) for x in t.jump) and not any(
                c.changed(x, prop) or is_live(*_components(x.base(prop))) for x in nodes for prop in PLACING):
            return  # nothing moves it
        self._refuse_flat(time, by, p)
        flat = self._flat(*nodes)
        begin, end = self._moment(time, time.since, time.late), None if time.until is None else self._moment(time, time.until, time.until_late)
        A, at = _at(p, True)
        self._put(time.inner, begin, _from(_at(by, True, gone), (A, [x + d for x, d in zip(at, (*time.jump, 0.0))])), flat)
        now = _from(_at(p, False), _at(by, False, gone))
        self._put(time.node, begin, now, flat)
        if end is None or not self._no_time(time, begin, end):
            stop = c.core.timeline.end if end is None else end.start
            self._put(time.node, self._beat(begin.end, stop, T.Flicks(T.INT64_MAX)), now, flat)
            if end is not None and (shaped or any(self._instant(x) for x in nodes)):  # until it is let go, it goes along at that frame too
                self._put(time.node, self._point(time, stop, None, end), now, flat)
        if end is not None:
            self._put(time.node, end, _from(_at(p, True), _at(by, True, gone)), flat)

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
        return not any(self.compiler.changed(x, "rotation") or not _upright(x) for x in self._goes_by(nodes))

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

    def _moment(self, time: Carried, item, late: bool):
        """The moment that `item` begins, or ends (`late`), as an interval of no length; that of the film for None."""
        c = self.compiler
        iv = c.core.timeline if item is None else c.lens.interval(item)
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
        for its in self._leads.values():  # they draw nothing, and are only read
            self.compiler.core.root.add(*(got.node for got, _ in its))

    def exprs(self) -> list:
        """What the Carriers go by, while they are out of the tree."""
        return [e for n in self.nodes() for clip in n.clips() for e in clip.expr if is_expr(e)]

    def nodes(self) -> list[Node]:
        return [n for times in self.of.values() for time in times for n in (time.node, time.inner, *time.gone)]


def _tops(h) -> list[Node]:
    """What draws `h`, each by itself, but for what it casts: that goes with it."""
    return [n for n in _all_tops(h) if n.casts is None]


class _Stood(_Anywhere):
    """All of the scene somewhere as `edit` begins, with each that follows something where that has it; or, given how that `was`,
    once the edit has come to `p`: what it moves is there, what follows that too, and what goes along with one of them."""

    def __init__(self, carriers: Carriers, edit: Edit, p: float, was: _Stood | None = None):
        super().__init__(int(p * 1e6), turned=True)
        self.carriers, self.item, self.was, somewhere = carriers, edit.item, was, self.base
        self.some = self.some if was is None else was.some
        new = {} if was is None else {(i, prop): tuple(edit.at(edit.nodes[i], prop, was, p)) for i, prop in edit.values}

        def base(node, name):
            said = new.get((id(node), name)) or carriers._lines.now(node, name, lambda line: carriers._begun(line, False, edit.item))
            return said if (id(node), name) in new or is_live(*said) else somewhere(node, name)

        self.base = base

    @classmethod
    def on_the_way(cls, carriers, edit, p) -> tuple:
        return (was := cls(carriers, edit, p)), cls(carriers, edit, p, was)

    def read(self, r) -> tuple:
        its = self.carriers.compiler.lens.stands(r.node, self.item) if r.channel.endswith("_box") else [r.node]
        if len(its) == 1 and its[0] is r.node:
            return super().read(r)
        return tuple(map(min if r.component < 3 else max, zip(*(super(_Stood, self).read(replace(r, node=n)) for n in its), strict=True)))

    def world(self, node, frame) -> tuple:
        if self.was is not None and node is not None and frame is None and (id(node), id(None)) not in self.worlds and any(
                t for t in self.carriers.of.get(id(node), ()) if self.carriers._now(t, self.item)):
            time = self.carriers._time(node, self.item)
            here = self.worlds[id(node), id(None)] = (self.was.world(node, None)[0],) * 2
            self.worlds[id(node), id(None)] = (_taken(time.by.node, self.was, self) @ here[0],) * 2
        return super().world(node, frame)


def _taken(n: Node, was: _Stood, now: _Stood) -> np.ndarray:
    """The map of the scene that has taken `n` from where it `was` to where it is `now`."""
    return now.world(n, None)[0] @ np.linalg.inv(was.world(n, None)[0])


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


def _bent(clip) -> bool:
    """Whether `clip`, which bends an outline, leaves it bent, whatever it reads."""
    rng = np.random.default_rng(0)
    for _ in range(3):
        at, read = rng.uniform(-2.0, 2.0, 2), {}

        def leaf(e, read=read):  # a box around the point, and any other number
            low = e.op == X.Op.Read and e.owner.channel.endswith("_box") and e.owner.component < 3
            return None if e.op != X.Op.Read else X.lift(read.setdefault(e.owner, float(rng.uniform(2.0, 3.0)) * (-1.0 if low else 1.0)))

        try:
            end = [X._evaluate(x) for x in X.substitute(X.replace_leaves(tuple(map(X.lift, clip.expr)), leaf),
                                                        {0: 1.0, 1: float(at[0]), 2: float(at[1])})]
        except (LookupError, TypeError, ValueError, AttributeError, ArithmeticError):  # by what no number stands for
            return True
        if np.abs(at - end).max() > 1e-9:
            return True
    return False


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

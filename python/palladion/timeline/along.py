"""What goes along with another thing (`cup.attach_to(hand)`), as a line of the script reads it: after each change of a play, what
goes along has gone where the thing took it (`timeline.carried` is the film's half)."""

from __future__ import annotations

from dataclasses import dataclass

import numpy as np

from palladion.animation.attach import FIRST, from_the_start
from palladion.mobject.membership import reachable

from . import led
from .holding import after
from .animation import TRANSFORM
from .lens import _operands
from .members import each, swaps

_TOL = 1e-12


@dataclass(eq=False, slots=True)
class _Held:
    what: list  # what draws what goes along
    to: object  # the object it goes along with, which draws
    at: object  # how that stood last: three rows of a matrix, or None where that is not known
    up: dict  # id of each of `what` -> how what draws it stood last (`_up`)
    its: list  # what was named to go along with, as handles that draw; `to` is the first
    turn: tuple | None = None  # (a leaf that changes the shape of `to`, the middle of that before, what draws it after)


class Along:
    def __init__(self, state):
        self.state, self.all, self.begun = state, [], set()
        self.came: list[tuple] = []  # `(what came into an object drawn as one, that, None)`, or into a group: the member it goes
        # along as, and what says where the group stands
        self._lines = led.Lines()
        self.ever = False  # whether anything has gone along with something, so that the film has nodes of its own above what draws it
        self.goes: list[tuple] = []  # `(what goes along, with what)` at some time of the play at hand
        self.fresh: dict = {}  # of what goes by itself in that play, for what it goes along with changes at once: its id -> by what items

    # -- a play ------------------------------------------------------------------------------------
    def begin(self, play, leaves, order) -> None:
        """Before `play` is taken: what goes along from the film's start, and what goes where updaters take it."""
        self._leaves, self._order, self._done = leaves, order, set()
        if len(FIRST) > len(self.begun):  # of whatever film: those of this one have to do with what it plays
            state = self.state
            its = {id(x) for leaf in leaves for h in _operands(leaf.item) for x in reachable([h])}
            for h in [h for h in FIRST if h not in self.begun]:
                to = FIRST[h][1]
                if any(id(x) in its or id(x) in state.facts.pinned or id(x) in state.memo for x in reachable([h, to])):
                    from_the_start(h)
                    self.begun.add(h)
                    self._go(h, to)
        self._goes_with([], play)
        self._driven([], play)
        for leaf in leaves:
            for target in (grows := vars(leaf.item).get("_grows") or (None, ()))[1]:
                self._comes_in(grows[0], target, leaf.item)
        self.fresh.clear()
        self.goes = [(h.what, h.to) for h in self.all] + [
            ([h], by) for leaf in leaves for h, to in [vars(leaf.item).get("_attach", (None, None))]
            if to is not None and (by := self._holder(to)) is not None]
        for what, to in self.goes:
            if self._updated(to):
                for x in what:
                    self.state.mark_unknown(x, play, f"goes along with {to!r}, which an updater moves")

    def writes(self, writes: set) -> set:
        """`writes`, the ids of what a leaf writes, with those of what goes along with it."""
        out = self._whole(writes, [to for _, to in self.goes])
        while more := {id(x) for what, to in self.goes if self._chain(to) & out for x in reachable(what)} - out:
            out |= more
        return out

    def before(self, unit: list) -> None:
        """What of `unit`, leaves that are taken together, begins or ends that something goes along, or changes the shape of what
        it goes along with."""
        state = self.state
        state._answers.clear()
        for leaf in unit if self.all else ():
            self._change(leaf)
        for leaf in unit:
            self._lines.take(leaf.item)
            if (got := vars(leaf.item).get("_attach")) is not None:
                self._go(*got)
            elif swaps(leaf.item):
                for change in [c for m in state.facts.members.moments for c in m.changes if c.went and c.item is leaf.item]:
                    self._joins(change, leaf.item)
            for source, target in swaps(leaf.item):
                self._comes_in(state.facts.drawn_in(source), target, leaf.item)

    def _comes_in(self, whole, target, item, goes_by: list | None = None) -> None:
        if whole is not None:
            self.came.append((target, whole, goes_by))
            self._goes_with([], item)

    def _joins(self, change, item) -> None:
        """What takes the place of a member of a group that follows something goes along as that does (`timeline.led`)."""
        went = {id(x): x for s, _ in change.went for x in reachable([s])}
        for target, its in led.comers(change, went):
            for x in its:
                by = next(((h, exprs) for what, h, exprs in self.came if exprs and any(x is m for m in reachable([what]))), None)
                if by is None and (got := led.lead(x, went, self._lines)) is not None:
                    by = x, self._lines.exprs(got.source)
                if by is not None and not any(self._lines.ways(t.node) for t in reachable([target]) if t.node is not None):
                    self._comes_in(by[0], target, item, by[1])

    def _nodes(self, unit: list) -> set:
        """The ids of the nodes of what `unit` may touch, and of what goes along with that."""
        its = {id(x): x for leaf in unit for h in self.state._may_touch(leaf) for x in reachable([h])}
        its |= {id(x): x for i in [self.writes(set(its))] for what, _ in self.goes for x in reachable(what) if id(x) in i}
        return {id(x.node) for x in its.values() if x.node is not None}

    def _driven(self, unit: list, item) -> set:
        """What goes along with something that stands by a value which `unit`, or time, changes: to a place not known here. The ids
        of that."""
        out, moved = set(), self._nodes(unit) if self.all else set()
        for h in self._in_turn():
            if self._chain(h.to) & out or self.where(h.to) is None and self._led(h.to, moved):
                for x in h.what:
                    self._lost(x, item, f"moves what {h.to!r} follows, and that takes it along to a place that is not known here")
                    out.add(id(x))
        return out

    def _lost(self, x, item, why: str) -> None:
        for m in self._with(x):
            self.state.mark_unknown(m, item, why)

    def _with(self, x) -> list:
        """`x`, which draws, and what came into it and has a place of its own here."""
        out = [x]
        for m in out:
            out += [t for what, whole, by in self.came if by is None and whole is m
                    for t in self._tops(what, now=False) if self._in(t) is m and all(t is not o for o in out)]
        return out

    def _goes_with(self, unit: list, item) -> None:
        """What came into an object drawn as one goes with that, to a place not known here where that follows something that
        `unit`, or time, moves."""
        moved = self._nodes(unit) if self.came else set()
        for what, whole, goes_by in self.came:
            if self._led(whole if goes_by is None else goes_by, moved):
                self.state.mark_unknown(what, item, f"moves what {whole!r} follows, in which it is since it came" if goes_by is None
                                        else f"moves what the group of {whole!r} follows, in whose place it is")

    def _led(self, by, moved: set) -> bool:
        """Whether `by`, an object or expressions, or what holds it, stands by one of the nodes `moved`, by their ids, by time, or
        by one that an updater may move."""
        from palladion.core.properties import PLACING
        from palladion.mobject.values import is_expr

        from .presence import _above

        exprs = by if isinstance(by, list) else [
            v for n in _above(self.state.state(by).node) if hasattr(n, "translation") for prop in PLACING
            for v in _components(n.base(prop)) if is_expr(v)]
        its, by_time = led.reads(exprs)
        facts, now = self.state.facts, {}
        for m in (m for moment in facts.members.moments for c in moment.changes for s, _ in c.went for m in reachable([s])):
            if m.node is not None and id(m.node) in its:  # what has taken the place of one that is read
                now |= {id(x.node): x for x in reachable([facts.members.name(m, facts)]) if x.node is not None}
        return by_time or not moved.isdisjoint(its.keys() | now.keys()) or bool(its) and bool(self.state.updated or self.state._updater_seen)

    def after(self, unit: list) -> None:
        """Has what goes along with something that `unit` moved stand where that took it."""
        moved = [self._whole({i for x in reachable(self.state._may_touch(leaf)) for i in (id(x), id(self.state.made_for(x)))},
                             [h.to for h in self.all]) for leaf in unit]
        took = [set(ids) for ids in moved]  # and what went along with that
        self.state._answers.clear()
        self.state._standing.clear()
        self._goes_with(unit, unit[0].item)
        driven = self._driven(unit, unit[0].item)
        for h in self._in_turn():
            now, was = self.where(h.to), h.at
            turned = h.turn is not None and any(leaf is h.turn[0] for leaf in unit)
            if turned:  # it goes the way of the change, whatever that did besides to what draws it
                (leaf, first, its), h.turn = h.turn, None
                alone = not any(ids & self._chain(h.to) for x, ids in zip(unit, moved, strict=True) if x is not leaf)
                then = self._middle(its) if alone and first is not None and now is not None else None
                was = None if then is None else np.c_[now[:, :3], now[:, 3] - [*(then - first), 0.0]]
            h.at, chain = now, self._chain(h.to)
            for ids in took:
                ids.update(id(x) for x in h.what if chain & ids)
            for x in h.what:
                up, h.up[id(x)] = h.up[id(x)], self._up(x)
                if any(id(x) in ids and chain & all_of and not (self._chain(x) - {id(x)}) & ids
                       for ids, all_of in zip(moved, took, strict=True)):
                    continue  # one change reached both
                if any(leaf.item in self.fresh.get(id(x), ()) for leaf in unit):
                    continue
                stood = now is None and was is None and not any((chain | self._chain(x)) & ids for ids in took)
                if stood or id(x) in driven or now is not None and self._same(now, was) and self._same(up, h.up[id(x)]):
                    continue
                if now is None or was is None or not all(
                        self._carry(m, now, was, *((up, h.up[id(x)]) if m is x else (None, None)), alone=m is not x) for m in self._with(x)):
                    self._lost(x, unit[0].item, f"moves {h.to!r}, with which it goes along, to a place that is not known here")
        self.state._standing.clear()
        self.state._answers.clear()

    @staticmethod
    def _same(a, b) -> bool:
        return a is b if a is None or b is None else np.abs(a - b).max() < _TOL

    # -- who ------------------------------------------------------------------------------------------
    def _tops(self, h, now: bool = True) -> list:
        """What draws what `h` means at this line (not `now`: what it was made of), each by itself."""
        out, stack = [], [self.state.stands(h) if now else h]
        while stack:
            x = stack.pop()
            if (made := self.state.made_for(x)).node is not None:
                out.append(made)
            else:
                stack += reversed(x._submobjects)
        return out

    def _holder(self, h):
        return next(iter(self._tops(h)), None)

    def _go(self, h, to) -> None:
        its = self._tops(h)
        self._leave(its)
        if to is not None and (by := self._holder(to)) is not None:
            self.ever = True
            self.all.append(_Held(its, by, self.where(by), {id(x): self._up(x) for x in its}, _draws(self.state.stands(to))))
            self.state.pinned += [*its, by]

    def _leave(self, its: list) -> None:
        ids = {id(x) for x in its}
        for h in self.all:
            h.what = [x for x in h.what if id(x) not in ids]
        self.all = [h for h in self.all if h.what]

    def _change(self, leaf) -> None:
        """What all that takes another's place, or another shape, with `leaf` makes of who goes along with what (`holding.after`)."""
        state, moments = self.state, self.state.facts.members.moments
        its = [x for x in self._leaves if x is leaf or x.item._reshapes is not None and self._together(x, leaf)]
        shaped = [x for x in its if x.item._reshapes is not None and id(x) not in self._done]
        items = {id(leaf.item)} if swaps(leaf.item) or leaf.item._reshapes is None else {
            id(x.item) for x in self._leaves if swaps(x.item) and self._together(x, leaf)}
        changes = [c for m in moments if any(c.went and id(c.item) in items for c in m.changes) for c in m.changes
                   if c.went and id(c) not in self._done]
        if not changes and not shaped:
            return
        self._done.update(map(id, (*changes, *shaped)))
        ids = [(x.item, {id(h) for h in reachable([state.stands(x.item._reshapes)])}) for x in shaped]
        held = [(h, x) for h in self.all for x in h.what]
        got = after([(x, h.to, h.its) for h, x in held], changes, ids)
        goes = {id(x) for _, x in held if any(c.instead(x) is not None for c in changes)}
        there = {id(x) for _, x in held}
        for (h, x), then in zip(held, got, strict=True):
            comes = [] if then.ends else [d for d, _ in then.takes if then.both or id(d) not in there or id(d) in goes]
            for o in self.all:  # it went along with something else until now
                o.what = [d for d in o.what if all(d is not c for c in comes)]
            h.what += comes
            h.up.update((id(d), self._up(d)) for d in comes)
            if then.ends:
                h.what.remove(x)
            if then.both:
                own = [item for _, item in then.takes] or [item for item, i in ids if id(x) in i]
                self.fresh.update((id(d), [*own, then.by_what]) for d in comes or [x])
        for h in list(self.all):
            if not h.what:
                self.all.remove(h)
                continue
            then = next(t for (o, _), t in zip(held, got, strict=True) if o is h)
            if then.by_what is None:
                h.its = then.its
                continue
            by = next(x for x in self._leaves if x.item is then.by_what)
            if then.now is h.to:  # another shape
                ways = next(i for item, i in ids if item is then.by_what)
                went = come = [x for x in h.its if id(x) in ways]
            else:
                change = next(c for c in changes if c.item is then.by_what and c.instead(h.to) is not None)
                if id(h.to) in change.over:
                    went = [x for x in h.its if id(x) in change.over]
                    come = [t for x in went for t in each(change.over[id(x)])]
                else:
                    target = change.instead(h.to)
                    went, come = [next(s for s, t in change.went if t is target)], each(target)
            h.turn = by, self._middle(went, itself=then.now is not h.to), come
            if then.now is not h.to:
                h.to, h.at = then.now, self.where(then.now)
            h.its = then.its

    def _together(self, a, b) -> bool:
        """Whether two leaves of the play begin at one moment, and nothing puts one after the other."""
        order, share = self._order, lambda x: x.span[0] if x.span else 0.0
        if a.place is b.place or order is None:
            return a.place is b.place and share(a) == share(b)
        p, q = ((id(x.place), "start") for x in (a, b))
        return not share(a) and not share(b) and order.listed(a.place, b.place) is None and order._least_after(p, q, 0) \
            and order._least_after(q, p, 0)

    def _middle(self, handles: list, itself: bool = False):
        """The middle of the box of `handles` in the plane; None where that is not known here. `itself`: of what gives its place
        away, as it stood."""
        from palladion.ir.diagnostics import DiagnosticError
        from palladion.mobject.plain_reads import Off

        ends = []
        for h in handles:
            try:
                if itself:
                    if any(self.where(x) is None for x in _draws(h)):
                        return None
                    its = self.state.state(h)
                else:
                    its = self.state.answer(h, "get_corner") or h
                with Off():
                    ends.append([its.get_corner(d)[:2] for d in ((-1., -1., 0.), (1., 1., 0.))])
            except DiagnosticError:
                return None
        got = np.array(ends, float)
        return (got[:, 0].min(axis=0) + got[:, 1].max(axis=0)) / 2 if len(got) else None

    def _in_turn(self) -> list:
        """What goes along, each after what it goes along with does."""
        out, left = [], list(self.all)
        while left:
            now = next((h for h in left if not any(
                set.union(*map(self._chain, (h.to, *h.what))) & {id(x) for x in o.what} for o in left if o is not h)), left[0])
            left.remove(now)
            out.append(now)
        return out

    def _chain(self, h) -> set:
        """The ids of `h` and of what draws it now."""
        out = set()
        while h is not None:
            out.add(id(h))
            h = self._in(h)
        return out

    def _whole(self, ids: set, its: list) -> set:
        """`ids` with those of the layers among `its` and what draws them whose members have changed and are all among `ids`: who
        moves all of them moves the layer."""
        out, members = set(ids), self.state.facts.members
        for h in its:
            while h is not None:
                if h._owns_members() and members.touches(h) and (acts := members.acts(h, self.state.facts)) and all(id(x) in out for x in acts):
                    out.add(id(h))
                h = self._in(h)
        return out

    def _in(self, h):
        """The object drawn as one that `h` is a part of now."""
        by = self.state.facts.drawn_in(h)
        return by if by is None or not self.state.facts.members.touches(by) or any(
            x is h for x in self.state.facts.members.acts(by, self.state.facts)) else None

    # -- where --------------------------------------------------------------------------------------------
    def where(self, h):
        """How `h`, which draws, stands in the scene, in numbers; None where that is not known here."""
        from palladion.mobject.values import fold, is_expr

        from .script_state import _contributors, _placed
        from .settled import _world

        state = self.state
        if h._owns_members() and state.facts.members.touches(h):  # its parts were moved, and not it
            if (got := state._frame(h)) is None:
                return None
            A, t = got
            k, d = state.depths.get(id(h), (1., 0.))
            return np.array([[*A[0], 0., t[0]], [*A[1], 0., t[1]], [0., 0., k, d]])
        marks = [state.unknown.get(id(x)) for x in _contributors([h])]
        if any(mark is not None and (mark.fields is None or mark.fields.keys() & TRANSFORM) for mark in marks) or self._updated(h):
            return None
        if _placed(h) is not None:
            return None
        its = [_world(state.state(h), 4 * col + row) for row in range(3) for col in range(4)]
        if any(map(is_expr, its)):
            its = list(map(fold, state.resolve_controls(tuple(its))))
        return None if any(map(is_expr, its)) else np.array(its, float).reshape(3, 4)

    def _updated(self, h) -> bool:
        """Whether an updater may move `h`."""
        from .script_state import _carries_updater, _contributors

        return any(id(x) in self.state.updated or _carries_updater(x) is not None for x in _contributors([h]))

    def _up(self, x):
        """How what draws `x` stands, in numbers; None where nothing does, or that is not known."""
        return None if (up := self._in(x)) is None else self.where(up)

    def _carry(self, x, now, was, up, over, alone: bool = False) -> bool:
        """Has `x` stand where the map from `was` to `now` takes it, whatever became of what draws it, `up` before and `over` now.
        `alone`: it stands here by itself, in the scene's coordinates."""
        from palladion.mobject.frame import edit
        from palladion.mobject.handle import settling
        from palladion.mobject.membership import scene_affine

        from .script_state import _placed

        state = self.state
        if _placed(x) is not None or not alone and self._in(x) is not None and (up is None or over is None):
            return False
        A, b = scene_affine(state.state(x)) or (np.identity(3), (0., 0., 0.))  # as the script has what draws it
        now, was, up, over, its = (np.identity(4) if m is None else np.vstack([np.asarray(m, float), [0., 0., 0., 1.]])
                                   for m in (now, was, up, over, np.c_[A, np.asarray(b)]))
        if min(abs(np.linalg.det(m)) for m in (was, over, its)) < 1e-18:
            return False
        M = np.linalg.inv(its) @ now @ np.linalg.inv(was) @ up @ np.linalg.inv(over) @ its
        L, t = M[:3, :3], M[:3, 3]
        with settling():
            shadow = state.touch(x)
            edit(shadow.node, L, (0., 0., 0.), None)
            edit(shadow.node, None, None, tuple(map(float, t)))
        if (frame := state.frames.get(id(x))) is not None:
            state.frames[id(x)] = L[:2, :2] @ frame[0], L[:2, :2] @ frame[1] + t[:2]
            k, d = state.depths.get(id(x), (1., 0.))
            state.depths[id(x)] = L[2, 2] * k, L[2, 2] * d + t[2]
        return True


def _components(v) -> tuple:
    return v if isinstance(v, (tuple, list)) else (v,)


def _draws(h) -> list:
    return [x for x in reachable([h]) if x.node is not None]


__all__ = ["Along"]

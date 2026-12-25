"""What goes along with another thing (`cup.attach_to(hand)`), as a line of the script reads it: after each change of a play, what
goes along has gone where the thing took it (`timeline.carried` is the film's half)."""

from __future__ import annotations

from dataclasses import dataclass

import numpy as np

from palladion.animation.attach import FIRST, from_the_start
from palladion.mobject.membership import reachable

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


class Along:
    def __init__(self, state):
        self.state, self.all, self.begun = state, [], set()
        self.goes: list[tuple] = []  # `(what goes along, with what)` at some time of the play at hand

    # -- a play ------------------------------------------------------------------------------------
    def begin(self, play, leaves) -> None:
        """Before `play` is taken: what goes along from the film's start, and what goes where updaters take it."""
        if len(FIRST) > len(self.begun):  # of whatever film: those of this one have to do with what it plays
            state = self.state
            its = {id(x) for leaf in leaves for h in _operands(leaf.item) for x in reachable([h])}
            for h in [h for h in FIRST if h not in self.begun]:
                to = FIRST[h][0]
                if any(id(x) in its or id(x) in state.facts.pinned or id(x) in state.memo for x in reachable([h, to])):
                    from_the_start(h)
                    self.begun.add(h)
                    self._go(h, to)
        self.goes = [(h.what, h.to) for h in self.all] + [
            ([h], by) for leaf in leaves for h, to in [vars(leaf.item).get("_attach", (None, None))]
            if to is not None and (by := self._holder(to)) is not None]
        for what, to in self.goes:
            if self._updated(to):
                for x in what:
                    self.state.mark_unknown(x, play, f"goes along with {to!r}, which an updater moves")

    def writes(self, writes: set) -> set:
        """`writes`, the ids of what a leaf writes, with those of what goes along with it."""
        out = set(writes)
        while more := {id(x) for what, to in self.goes if self._chain(to) & out for x in reachable(what)} - out:
            out |= more
        return out

    def before(self, unit: list) -> None:
        """What of `unit`, leaves that are taken together, begins or ends that something goes along."""
        for leaf in unit:
            if (got := vars(leaf.item).get("_attach")) is not None:
                self._go(*got)
            elif self.all and swaps(leaf.item):
                changes = [c for m in self.state.facts.members.moments for c in m.changes if c.went and c.item is leaf.item]
                for change in changes:
                    self._replaced(change)

    def after(self, unit: list) -> None:
        """Has what goes along with something that `unit` moved stand where that took it."""
        moved = [{i for x in reachable(self.state._may_touch(leaf)) for i in (id(x), id(self.state.made_for(x)))} for leaf in unit]
        took = [set(ids) for ids in moved]  # and what went along with that
        for h in self._in_turn():
            now, was = self.where(h.to), h.at
            h.at, chain = now, self._chain(h.to)
            for ids in took:
                ids.update(id(x) for x in h.what if chain & ids)
            for x in h.what:
                up, h.up[id(x)] = h.up[id(x)], self._up(x)
                if any(id(x) in ids and chain & all_of and not (self._chain(x) - {id(x)}) & ids
                       for ids, all_of in zip(moved, took, strict=True)):
                    continue  # one change reached both
                if self._same(now, was) and self._same(up, h.up[id(x)]) or now is None and was is None and not any(
                        (chain | self._chain(x)) & ids for ids in took):
                    continue
                if now is None or was is None or not self._carry(x, now, was, up, h.up[id(x)]):
                    self.state.mark_unknown(x, unit[0].item, f"moves {h.to!r}, with which it goes along, to a place that is not "
                                            "known here")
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
            self.all.append(_Held(its, by, self.where(by), {id(x): self._up(x) for x in its}))
            self.state.pinned += [*its, by]

    def _leave(self, its: list) -> None:
        ids = {id(x) for x in its}
        for h in self.all:
            h.what = [x for x in h.what if id(x) not in ids]
        self.all = [h for h in self.all if h.what]

    def _replaced(self, change) -> None:
        held = {id(x) for h in self.all for x in h.what}
        for source, target in change.went:
            its = {id(x) for x in self._tops(source, now=False)}
            for h in self.all:
                if any(id(x) in its for x in h.what):
                    new = [x for t in each(target) for x in self._tops(t, now=False) if id(x) not in held]
                    h.what += new
                    h.up.update((id(x), self._up(x)) for x in new)
        for h in self.all:
            target = change.over.get(id(h.to))
            target = target if target is not None else next((t for _, those, t in change.several if id(h.to) in those), None)
            if target is not None and (by := next(iter(self._tops(each(target)[0], now=False)), None)) is not None and by is not h.to:
                h.to, h.at = by, self.where(by)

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
            return np.array([[*A[0], 0., t[0]], [*A[1], 0., t[1]], [0., 0., 1., 0.]])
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

    def _carry(self, x, now, was, up, over) -> bool:
        """Has `x` stand where the map from `was` to `now` takes it, whatever became of what draws it, `up` before and `over` now."""
        from palladion.mobject.frame import edit
        from palladion.mobject.handle import settling
        from palladion.mobject.membership import scene_affine

        from .script_state import _placed

        state = self.state
        if _placed(x) is not None or self._in(x) is not None and (up is None or over is None):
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
        return True


__all__ = ["Along"]

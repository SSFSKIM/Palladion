"""What the script has said by a line that is no value of progress: who is on the stage and in the foreground, and
each object's `z_index` and whether it shows.

A play lists its actions in any order. Each fact goes by the last of them in time, as `Order` proves it, and at one
moment by the compile's rule (`presence._in_time`): what ends there, then the rest as listed. Where the script puts
two in no order, what they disagree about is not known, and a read of it says so."""

from __future__ import annotations

from dataclasses import dataclass

from palladion.core import timing as T
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject.named_order import said

WHOLE = 0.0, 1.0  # a leaf's part of the time of the group whose clock it is on
_LISTED = "foreground", None  # the order of what is in front, by which each change of it is taken in turn
_NOTHING = object()  # of the foreground
_INHERITED = object()  # the z_index of what an object takes the place of, which is known when it does


@dataclass(eq=False, slots=True)
class _Said:
    """One thing an item does to the facts, `do(*args)`, at a moment: an `edge` of `place`, an item with times of its
    own, or at `share` of its time (`edge` None). `ends`: whether what ends there lasted (None: not known here)."""

    item: object
    do: object
    args: tuple
    sets: dict  # (fact, id) -> what it becomes
    asks: tuple  # the (fact, id)s it goes by
    place: object
    edge: str | None
    share: float | None
    ends: bool | None
    begins: bool | None  # whether what begins there lasts (None: not known)
    turn: tuple  # (whether a group cleans up there, after all its members, the leaf as listed, its turn in that)


class _Taken:
    """What `new` takes over from `old`, whose place it takes."""

    def __init__(self, new, old, highest: bool):
        from palladion.mobject.membership import owner_of

        self.new, self.old, self.highest = new, old, highest
        inside = old.node is not None and owner_of(old) is not None  # it then lies where the whole does
        self.its = [] if inside else [m for m in _drawn(old) if m.node is not None]
        self.unknown = self.z = None


def swap(item):
    """The `_Taken` of an animation after which another object stands for its own, else None."""
    from palladion.animation.follows import Follows
    from palladion.morph.kin import TransformFromCopy
    from palladion.morph.transform import ReplacementTransform, Transform

    target = getattr(item, "target_mobject", None)
    if target is None or isinstance(item, (Transform, TransformFromCopy, Follows)):
        return None
    return _Taken(target, item.mobject, not isinstance(item, ReplacementTransform))


def _drawn(h) -> list:
    """`h` and its members at any depth, but for the parts of what is drawn as one."""
    out, stack = [], [h]
    while stack:
        out.append(h := stack.pop())
        if h.node is None or not h._owns_members():
            stack.extend(h._submobjects)
    return out


def own_z(h):
    """The `z_index` a handle holds itself."""
    return h._z_index if h.node is None else h.node.base("z_index")


def refuse_join(layout, x, item) -> None:
    """`item` gives `layout` the object `x`, which the film shows before that at a place of its own."""
    raise DiagnosticError(
        "MANIM_FORM_UNSUPPORTED", f"{x!r} joins {layout!r} here, and the scene shows it before that, at a place of its "
        "own. A layout holds an item for the whole film, so it would stand in its slot from the first frame. Give the "
        "layout a copy, which takes its place here: `y = x.copy()`, then `layout.add(y)` and `scene.replace(x, y)`, or, to "
        "have it fly there, `scene.play(layout.animate.add(y), ReplacementTransform(x, y))`", *item.site[:2])


def _family(handles) -> dict:
    """`{id: handle}` of `handles` and what each holds as it stands."""
    from palladion.mobject.animate import _members_as_they_stand

    out, stack = {}, list(handles)
    while stack:
        if id(h := stack.pop()) not in out:
            out[id(h)] = h
            stack += [*_members_as_they_stand(h), *h._taken_with()]
    return out


def _all(fact: str, ids, value) -> dict:
    return {(fact, k): value for k in ids}


class Facts:
    def __init__(self, state, scene):
        self.state = state
        self.pinned = _family(scene._handles)  # whatever is named by its id below, alive as long as this
        self.put = {id(h) for h in scene._handles}  # what was put on the stage by itself
        self.here = set(self.pinned)  # what came on, by itself or in a group, and has not left
        self.seen = set(self.pinned)  # what ever came on
        self.items: set = set()  # what joined a layout in the film
        self.holder: dict = {}  # id -> what took its place
        self.took: dict = {}  # id -> what it took the place of
        self.unlisted: dict = {}  # id -> each group whose members changed off the stage (`regroup.list_anew`)
        self.taken: dict = {}  # as `holder`, of what the play at hand has done so far
        self.front = list(scene._foreground)
        self.told: set = set()  # what was given a z_index in the film
        self.unknown: dict = {}  # (fact, id) -> the two items that nothing puts in order

    # -- reads ---------------------------------------------------------------------------------
    def on_stage(self, h) -> bool:
        """Whether `h` is on the stage at the script's line, by itself or in a group that was put there."""
        seen, stack = set(), [h]
        while stack:
            x = stack.pop()
            if id(x) in seen or not self.there(x):
                continue
            if id(x) in self.put:
                return True
            seen.add(id(x))
            stands_for = [x]
            while (old := self.took.get(id(stands_for[-1]))) is not None and all(old is not h for h in stands_for):
                stands_for.append(old)
            stack += [p for h in stands_for for ref in h._parents.values() if (p := ref()) is not None and any(
                m is x for m in self._members(p))]
        return False

    def _members(self, h) -> list:
        """What stands in the slots of `h` at the script's line."""
        slots = self.state._occupants
        return h._submobjects if slots is None or (held := slots.held.get(id(h))) is None else held.members

    def there(self, h) -> bool:
        """Whether `h` came on and has not left: of a group, whether one of its members did."""
        from palladion.mobject.membership import owner_of

        self.known(h, "stage")
        if h.node is None and h._submobjects:
            return any(map(self.there, self._members(h)))
        if id(h) in self.here:
            return True
        h = self.holder.get(id(h)) or owner_of(h)  # what took its place, or what draws a part made since
        return h is not None and self.there(h)

    def foreground(self) -> list:
        for fact, k in self.unknown:
            if fact == "foreground":
                self.known(self.pinned[k], fact)
        return list(self.front)

    def known(self, h, fact: str) -> None:
        """Refuses a read of a fact that two items of a play leave open."""
        if not self.unknown or (both := self.unknown.get((fact, id(h)))) is None:
            return
        from palladion.expr import call_site

        from .script_state import CODE, _where, _written

        one, other = (f"{_written(x)} at {_where(x.site)}" for x in both)
        what = {"stage": f"whether {h!r} is on the stage", "foreground": f"whether {h!r} is in the foreground"}.get(
            fact, f"{h!r}.{fact}")
        raise DiagnosticError(
            CODE, f"{what} goes by which comes last of the {one} and the {other}, and the play puts them in no order: "
                  "put the two in one `P.Sequential(...)`, or start the later one `.at(first.end)`", *call_site())

    # -- a play --------------------------------------------------------------------------------
    def play(self, leaves, order) -> None:
        self.taken = {}
        self._refuse_joins(leaves, order)
        said = [s for i, leaf in enumerate(leaves) for s in self._says(i, leaf, order)]
        said, rivals = self._in_time(said, order) if len(leaves) > 1 and len(said) > 1 else (said, {})
        for s in said:
            beside = rivals.get(id(s), ())
            unasked = next((self.unknown[k] for k in s.asks if k in self.unknown), None) or next(
                ((r.item, s.item) for r in beside if any(k in r.sets for k in s.asks)), None)
            s.do(*s.args, unasked) if s.asks else s.do(*s.args)
            for key, value in s.sets.items():
                other = next((r for r in beside if key in r.sets and not self._agree(r.sets[key], value)), None)
                if other is not None:
                    self.unknown[key] = other.item, s.item
                elif value is not _INHERITED:
                    self.unknown.pop(key, None)

    def _refuse_joins(self, leaves, order) -> None:
        """A layout holds what is in it for the whole film, so nothing joins one that the film has shown before,
        at a place of its own (`refuse_join`)."""
        for leaf in leaves:
            if not getattr(leaf.item, "_layout_calls", None):
                continue
            layout, (joins, _) = leaf.item.mobject, leaf.item._presence()
            holds = _family(layout._submobjects)
            for x in joins:
                self.pinned[id(x)] = x
                if id(x) in self.items or id(x) in holds:  # a piece of an item has a refusal of its own
                    continue
                self.items.add(id(x))
                family = _family([x])
                if not self.seen.isdisjoint(family) or any(
                        getattr(other.item, "introducer", False) and not family.keys().isdisjoint(_family(other.item.mobjects))
                        and order.apart(other.place, leaf.place) for other in leaves if other is not leaf):
                    refuse_join(layout, x, leaf.item)

    def _says(self, i: int, leaf, order) -> list:
        from palladion.animation.remove import Remove

        item, out = leaf.written or leaf.item, []
        mobjects = list(getattr(item, "mobjects", ()))
        given = list(vars(item).get("_subjects_given") or mobjects)

        def say(turn: int, do, *args, sets, asks=(), edge="start", own=False) -> None:
            """`own`: at the start of the item itself, not of the group whose clock it is on."""
            apart = own or leaf.shown is not WHOLE
            part = (leaf.span if own else leaf.shown) if apart else None
            share = part and part[edge == "end"]
            at = {0.0: "start", 1.0: "end"}.get(share) if apart else edge
            ends = False if edge == "start" else None if apart else _lasts(order, leaf.place)
            begins = edge == "start" and (None if apart else _lasts(order, leaf.place))
            out.append(_Said(item, do, args, sets, asks, leaf.place, at, share, ends, begins,
                             (edge == "end" and not apart and bool(leaf.groups), i, turn)))

        if (place := swap(item)) is not None:
            asks = tuple(("z_index", id(m)) for m in place.its) or (("stage", id(place.old)),)
            taken = {("taken", id(place)): None}  # what it takes is known before it has it
            say(4 if place.highest else 0, self._take, place, sets={**_all("stage", _family([place.old]), False), **taken},
                asks=asks, edge="end" if place.highest else "start")
            say(5, self._place, place, edge="end", sets={**taken,
                **_all("stage", _family([place.new]), True), **_all("z_index", map(id, _drawn(place.new)), _INHERITED),
                ("foreground", id(place.old)): False, ("foreground", id(place.new)): _INHERITED, _LISTED: None})
        front = None if isinstance(item, Remove) else _NOTHING
        for what, h, value in leaf.item._said() if leaf.item is item else (  # of a group's slots now, and the group's own
                *(x for x in leaf.item._said() if x[1].node is not None), *(x for x in item._said() if x[1].node is None)):
            if what == "foreground":
                front = value
            elif what != "order":
                say(1, self._tell, h, what, value, sets={(what, id(h)): value}, own=leaf.item._writes_own_clips())
        if front is not _NOTHING:
            its = _family(given) if front is False else {id(h): h for h in given}
            say(1, self._forward, its, given if front else [], sets={**_all("foreground", its, bool(front)), _LISTED: None})
        joins, leaves = item._presence() if getattr(item, "_layout_calls", None) else ((), ())
        if getattr(item, "introducer", False):
            its = self._holds(mobjects)
            say(2, self._come, given, its, sets=_all("stage", {**its, **dict.fromkeys(map(id, given))}, True))
        elif type(item).__name__ == "TransformFromCopy":
            joins = [item.target_mobject]
        if joins:
            say(6, self._come, joins, _family(joins), sets=_all("stage", _family(joins), True), edge="end")
        if gone := self._holds([*(given if getattr(item, "remover", False) else ()), *leaves]):
            say(3, self._go, gone, given, sets=_all("stage", gone, False), edge="end")
        return sorted(out, key=lambda s: s.turn[-1])

    # -- what is said ----------------------------------------------------------------------------
    def _holds(self, handles) -> dict:
        """`{id: handle}` of `handles` and what each holds as the play begins: what took a member's place, not that."""
        out, slots = _family(handles), self.state._occupants
        if slots is None or not self.holder:
            return out
        now = _family([v for h in handles if (v := slots.view(h)) is not h])
        return {k: h for k, h in out.items() if h.node is None or k in now or any(h is x for x in handles)} | {
            k: h for k, h in now.items() if h.node is not None} if now else out

    def _by_now(self, family, given) -> dict:
        """`family` with what this play has put in the place of a member, of what it was `given`."""
        out, named = {}, set(map(id, given))
        for k, h in family.items():
            while id(h) in self.taken and id(h) not in named:
                h = self.taken[id(h)]
            out |= {k: h} if id(h) == k else _family([h])
        return out

    def _come(self, given, family) -> None:
        family = self._by_now(family, given) if self.taken else family
        self.pinned.update(family)
        self.pinned.update((id(h), h) for h in given)
        self.put.update(map(id, given))
        self.here |= family.keys()
        self.seen |= family.keys()

    def _go(self, family, given=()) -> None:
        family = self._by_now(family, given) if self.taken else family
        self.pinned.update(family)
        self.put -= family.keys()
        self.here -= family.keys()

    def _tell(self, h, what: str, value) -> None:
        if what == "z_index":
            self.pinned[id(h)] = h
            self.told.add(id(h))
        self._have(h, what, value)

    def _have(self, h, what: str, value) -> None:
        from palladion.mobject.handle import settling

        with settling():
            getattr(self.state.touch(h), f"_put_{what}")(value)

    def _forward(self, its, given) -> None:
        from .scene import _restructured

        self.pinned.update(its)
        self.front = _restructured(self.front, set(its)) + list(given)

    def _take(self, swap: _Taken, unknown) -> None:
        zs = [own_z(self.state.state(m)) for m in swap.its if self.there(m)]
        if zs and swap.highest:
            zs.sort(key=lambda z: z if isinstance(z, (int, float)) else 0.0)
        swap.unknown, swap.z = unknown, zs[-1] if zs else None
        self._go(self._holds([swap.old]), [swap.old])

    def _place(self, swap: _Taken) -> None:
        new, old = swap.new, swap.old
        self._come([new], self._holds([new]))
        self.pinned[id(old)] = old
        self.holder[id(old)] = self.taken[id(old)] = new
        self.took[id(new)] = old
        self.front = [new if h is old else h for h in self.front]
        self._give_order(_drawn(old), _drawn(new))
        for m in _drawn(new) if swap.z is not None else ():
            if id(m) in self.told or m.node is not None and "_z_said" in vars(m.node) or not self._agree(own_z(m), 0):
                continue  # it was given one of its own
            self.unknown.pop(("z_index", id(m)), None)
            if swap.unknown is not None:
                self.unknown["z_index", id(m)] = swap.unknown
            elif not self._agree(own_z(self.state.state(m)), swap.z):
                self._have(m, "z_index", swap.z)

    def _give_order(self, old: list, new: list) -> None:
        """What takes another's place lies where it was told to, unless told itself (`named_order`)."""
        def its(h):
            node = None if h.node is None else self.state.state(h).node  # None: a play made a group of it
            return None if node is None else said(node)

        for m, to in zip(new, old if len(old) == len(new) else (old[0] for _ in new)):
            if m.node is not None and (word := its(to)) is not None and its(m) is None:
                self._have(m, "beside", word)

    @staticmethod
    def _agree(x, y) -> bool:
        from palladion.mobject.at_line import _same

        return _same(x, y) or isinstance(x, (int, float)) and isinstance(y, (int, float)) and x == y

    # -- the order ---------------------------------------------------------------------------------
    def _in_time(self, said: list, order) -> tuple:
        """`said`, each after what it follows of those it shares a fact with, and beside each those that nothing
        puts in an order with it: `{id(s): [others]}`."""
        from .script_state import _in_turn

        by: dict = {}
        for k, s in enumerate(said):
            for key in {*s.sets, *s.asks}:
                by.setdefault(key, []).append(k)
        after, rivals, seen = [set() for _ in said], {}, set()
        for its in by.values():
            for n, j in enumerate(its):
                for i in its[:n]:
                    if (i, j) in seen:
                        continue
                    seen.add((i, j))
                    first = self._first(said[i], said[j], order)
                    if first is None:
                        rivals.setdefault(id(said[i]), []).append(said[j])
                        rivals.setdefault(id(said[j]), []).append(said[i])
                    else:
                        after[j if first else i].add(i if first else j)
        turns = [said[i] for unit in _in_turn(after, []) for i in unit]
        done: set = set()
        for s in turns:  # beside each, only those already carried out
            if id(s) in rivals:
                rivals[id(s)] = [r for r in rivals[id(s)] if id(r) in done]
            done.add(id(s))
        return turns, rivals

    def _first(self, a: _Said, b: _Said, order) -> bool | None:
        """Whether `a` comes before `b`; None where nothing says."""
        if a.place is b.place:
            if a.edge is not None and b.edge is not None and a.edge != b.edge:
                return a.edge == "start"
            x, y = ({"start": 0.0, "end": 1.0}.get(s.edge, s.share) for s in (a, b))
            if None in (x, y):
                return None
            tie = self._ends_first(a, b, a.turn < b.turn)
            if x == y:
                return tie
            apart = abs(x - y) * T.to_flicks(a.place.run_time) >= 2 * order.core.frame  # each put on a whole frame
            return x < y if apart or tie is (x < y) else None
        if (listed := order.listed(a.place, b.place)) is not None:
            return listed
        for by in filter(None, (order, order.kept())):
            for one, other, sooner in ((a, b, True), (b, a, False)):
                p, q = (id(one.place), one.edge or "end"), (id(other.place), other.edge or "start")
                least = order.core.frame if by._least_after(p, q, order.core.frame) else 0 if by._least_after(
                    p, q, 0) and self._ends_first(one, other, one.turn[1] < other.turn[1]) else None
                if least is not None:
                    if by is not order:
                        order.assume(one.place, p[1], other.place, q[1], least)
                    return sooner
        return None

    @staticmethod
    def _ends_first(a: _Said, b: _Said, listed: bool) -> bool | None:
        """Whether `a` is taken first where the two are at one moment; None where that goes by what is not known."""
        stage = any(fact == "stage" for fact, _ in a.sets.keys() & b.sets.keys())

        def turns(s: _Said) -> tuple:  # what ends, what is done at once, and what begins to show or to leave
            if s.ends is not False:
                return (0,) if s.ends else (0, 1)
            return (1,) if not stage or s.begins is False else (2,) if s.begins else (1, 2)

        either = {x < y if x != y else listed for x in turns(a) for y in turns(b)}
        return either.pop() if len(either) == 1 else None


def _lasts(order, item) -> bool | None:
    """Whether `item` lasts, so that what it ends is taken before what else happens there."""
    from .composition import AnimationGroup

    if order is None:
        return None
    try:
        kind, lo, *_ = item.length
    except DiagnosticError:  # as long as an equation that is not compiled has glyphs
        return None
    if T.to_flicks(lo) == 0:
        return False if kind == "fixed" else None
    group = order.places.get(id(item), (None,))[0]
    return True if order.lasts(item) or not isinstance(group, AnimationGroup) else None


__all__ = ["WHOLE", "Facts"]

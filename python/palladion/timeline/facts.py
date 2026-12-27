"""What the script has said by a line that is no value of progress: who is on the stage and in the foreground, who stands
for whom (`members.Members`), and each object's `z_index` and whether it shows.

A play lists its actions in any order. Each fact goes by the last of them in time, as `Order` proves it, and at one
moment by the compile's rule (`presence._in_time`): what ends there, then the rest as listed; of who stands for whom, what
takes another's place, then what comes by its name, then what acts on what is there. Where the script puts
two in no order, what they disagree about is not known, and a read of it says so."""

from __future__ import annotations

import contextlib
from dataclasses import dataclass

from palladion.core import timing as T
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject.named_order import said

from .lens import _adds, _operands
from .members import Members, WhichOne, _said, each, swaps, which

WHOLE = 0.0, 1.0  # a leaf's part of the time of the group whose clock it is on
_LISTED = "foreground", None  # the order of what is in front, by which each change of it is taken in turn
_NOTHING = object()  # of the foreground
_INHERITED = object()  # the z_index of what an object takes the place of, which is known when it does


_SWAP, _COMES, _FINDS = range(3)  # at one moment: what takes another's place, what comes by its name, what acts on what is there


@dataclass(eq=False, slots=True)
class _Said:
    """One thing a leaf does to the facts, `do(*args)`, at a moment: an `edge` of `place`, an item with times of its
    own, or at `share` of its time (`edge` None). `ends`: whether what ends there lasted (None: not known here)."""

    leaf: object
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
    rank: int | None = None  # of who stands for whom
    made: list = None  # the changes of that it made


class _Swap:
    """`new` takes the place of `old` by `item`: where it begins, or, where `new` is in sight already (`late`), where it
    ends, as the compile has it (`Lens.late`). What fades or matches its parts into another leaves at its end (`fades`)."""

    def __init__(self, item, old, new):
        from palladion.morph.transform import ReplacementTransform

        self.item, self.old, self.new = item, old, new
        self.fades = not isinstance(item, ReplacementTransform)
        self.shape = getattr(item, "_changes_shape", False)
        self.late = False
        self.was = old  # what `old` means as this begins
        self.gone, self.unknown = {}, None
        self.drawn, self.over = [], {}  # `_drawn(was)`, and what takes the place of what, by its id
        self.z = {}  # by the id of each object of `new`: the `z_index` of the one whose place it takes
        self.apart = True  # whether what goes was put on the stage by itself, and not in a group


def _drawn(h, its=lambda h: h._submobjects) -> list:
    """`h` and its members at any depth, but for the parts of what is drawn as one. `its(h)`: what is in a group."""
    out, stack = [], [h]
    while stack:
        out.append(h := stack.pop())
        if h.node is None or not h._owns_members():
            stack.extend(reversed(its(h)))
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
        self.members = Members()  # who stands for whom, by the plays so far
        self.took: dict = {}  # id -> what it took the place of
        self.unsure: dict = {}  # id of a change of that -> it, and the two items that nothing puts in order
        self.edits: dict = {}  # id -> an object, what it meant when a line last changed it by its name, that method, the line
        self.moment = None  # of `members`, of what `play` takes now
        self.by, self.coming = None, []  # the item that asks, in a play, and what its replacements bring
        self.doubt = None  # two items that nothing puts in order, by which its answer goes
        self.front = list(scene._foreground)
        self.told: set = set()  # what was given a z_index in the film
        self.unknown: dict = {}  # (fact, id) -> the two items that nothing puts in order

    # -- who stands for whom (`Members`): asked of the plays so far, or of what the play at hand has done -------
    def counts(self, change) -> bool:
        if (got := self.unsure.get(id(change))) is not None:
            one, other = (_said(x) for x in got[1])
            self.refuse(f"goes by which comes last of {one} and {other}, and the play puts them in no order: put the two in "
                        "one `P.Sequential(...)`, or start the later one `.at(first.end)`")
        return True

    def leaves(self, h) -> bool:
        return False

    def refuse(self, why: str):
        from palladion.expr import call_site

        who, at = ("this line", call_site()) if self.by is None else (_said(self.by), self.by.site[:2])
        e = WhichOne("MANIM_FORM_UNSUPPORTED", f"{who} {why}", *at)
        e.why = why
        raise e

    def holds(self, h) -> list:
        """What is in `h`, for the script to index and to go through: what an action on `h` reaches."""
        return [x for m in self.members.acts(h, self) for x in each(m)]

    def inside(self, h) -> list:
        """What has a place in `h`, on the stage or off."""
        return [x for m in self.members.members(h, self) for x in each(m)]

    def took_over(self, h) -> list:
        """`inside`, but for one that is back what had taken its place."""
        return [x for p in self.members.places(h, self)[0] for m in self.members.others(p, self, gone=True) or [p.h] for x in each(m)]

    def lies(self, h) -> list:
        """`h`, by its own name, and at any depth what lies in it (`took_over`), or is drawn in that."""
        out, stack = {}, [h]
        while stack:
            if id(x := stack.pop()) not in out:
                out[id(x)] = x
                stack += self.took_over(x)
        return list(out.values())

    def family(self, h) -> list:
        """`h.get_family()` of what `h` means and of what is in that now."""
        from palladion.mobject.manim_math import remove_list_redundancies

        def its(x) -> list:
            return [x] if not x._submobjects else remove_list_redundancies([x] + [m for s in self.holds(x) for m in its(s)])

        h = self.members.name(h, self)
        return its(h) if self.members.touches(h) else h.get_family()

    def _its(self, handles, *, itself: bool = False) -> dict:
        """`{id: handle}` of what `handles` mean and what each holds. `itself`: to what brings them on, or takes them off by
        their names."""
        from palladion.mobject.animate import _members_as_they_stand

        members = self.members

        def its(x) -> list:
            held = _members_as_they_stand(x)
            if (held or members.grown(x)) and members.touches(x):
                held = [p.h for p in members.places(x, self, itself=itself)[0]]
            return [*held, *x._taken_with()]

        out, stack = {}, []
        for h in handles:
            try:
                stack.append(members.name(h, self, itself=itself))
            except WhichOne:  # the build says so
                stack.append(h)
        while stack:
            if id(h := stack.pop()) not in out:
                out[id(h)] = h
                stack += its(h)
        return out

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
            stack += [p for h in stands_for for p in (*(ref() for ref in h._parents.values()), self.members.within.get(id(h)))
                      if p is not None and any(m is x for m in self._in(p))]
        return False

    def drawn_in(self, h):
        """The object drawn as one that `h`, or what it took the place of, is a part of; None where there is none."""
        from palladion.mobject.membership import owner_of

        seen = set()
        while h is not None and id(h) not in seen:  # one that gave its place away may have it back
            if id(h) in self.members.left:
                return None
            owner = self.members.within.get(id(h)) or (owner_of(h) if h.node is not None else None)
            if owner is not None:
                return owner
            seen.add(id(h))
            h = self.took.get(id(h))
        return None

    def there(self, h) -> bool:
        """Whether `h` came on and has not left: of a group, whether something in it did."""
        from palladion.mobject.membership import members_now, owner_of

        seen, stack = set(), [h]
        while stack:
            x = stack.pop()
            if id(x) in seen:
                continue
            seen.add(id(x))
            self.known(x, "stage")
            if x.node is None and (its := members_now(x)):
                stack += its
                if self.members.touches(x):
                    stack += self.inside(x)
            elif id(x) in self.here:
                return True
            elif (up := owner_of(x)) is not None and id(x) not in self.seen:
                stack.append(up)  # what draws a part made since
        return False

    def foreground(self) -> list:
        for fact, k in self.unknown:
            if fact == "foreground":
                self.known(self.pinned[k], fact)
        return list(self.front)

    def known(self, h, fact: str) -> None:
        """Refuses a read of a fact that two items of a play leave open."""
        if not self.unknown or (both := self.unknown.get((fact, id(h)))) is None:
            return
        if self.by is not None:
            self.doubt = both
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
        """Takes one play, and has each of its leaves act on what is there as it begins (`ScriptState.finds`)."""
        for key in [k for k in self.unknown if k[0] == "who"]:
            del self.unknown[key]
        self._refuse_joins(leaves, order)
        self.swaps = [[_Swap(leaf.item, *x) for x in swaps(leaf.item)] for leaf in leaves]
        self.coming = [(_family([w.old]).keys(), w.new) for its in self.swaps for w in its]  # what may go in it, what then comes
        self.threads = self._threads()
        self.last = {}  # id -> the last thing in this play that began to take it off, or to bring it on
        ways = [getattr(leaf.item, "remover", False) for leaf in leaves
                if getattr(leaf.item, "remover", False) or getattr(leaf.item, "introducer", False)]
        self.both_ways = len(ways) > 1 and any(ways)
        self.brought = {k for leaf in leaves if self.threads and getattr(leaf.item, "introducer", False)
                        for k in _family(leaf.item.mobjects)}
        said = [s for i, leaf in enumerate(leaves) for s in self._says(i, leaf, order)]
        said, rivals = self._in_time(said, order) if len(leaves) > 1 and len(said) > 1 else (said, {})
        done: set = set()
        for n, s in enumerate(said):
            if id(s) in done:
                continue
            done.add(id(s))
            self.by, self.doubt, self.moment, now = s.item, None, None, [s]
            if s.rank in (_SWAP, _COMES):  # those of one moment each find what was there before all of them
                now += [x for x in said[n + 1:] if x.rank in (_SWAP, _COMES) and id(x) not in done and self._together(s, x, order)]
                done.update(map(id, now))
            if its := [x for x in now if x.rank == _SWAP]:
                self._change_places(its, rivals)
            for x in (x for x in now if x.rank != _SWAP):
                self.by, k = x.item, len(self.moment.changes) if self.moment is not None else 0
                x.do(*x.args, self._unasked(x, rivals)) if x.asks else x.do(*x.args)
                x.made = [] if self.moment is None else self.moment.changes[k:]
            for s in now:
                beside = [r for r in rivals.get(id(s), ()) if id(r) in done]
                for r in (r for r in beside if r.made and s.made):
                    self.unsure.update((id(c), (c, (r.item, s.item))) for c in (*r.made, *s.made))
                if self.doubt is not None:
                    self.unsure.update((id(c), (c, self.doubt)) for c in s.made or ())
                for key, value in s.sets.items():
                    other = next((r for r in beside if key in r.sets and not self._agree(r.sets[key], value)), None)
                    if other is not None:
                        self.unknown[key] = other.item, s.item
                    elif value is not _INHERITED:
                        self.unknown.pop(key, None)
        self.by, self.coming = None, []

    def _unasked(self, s: _Said, rivals: dict) -> tuple | None:
        """The two items that nothing puts in order, by which what `s` goes by is not known; None where it is."""
        return next((self.unknown[k] for k in s.asks if k in self.unknown), None) or next(
            ((r.item, s.item) for r in rivals.get(id(s), ()) if any(k in r.sets for k in s.asks)), None)

    def _threads(self) -> list:
        """The changes of who stands for whom in this play that have to do with one another: `(the ids of what may go, those
        of what may come)` of each lot."""
        out = []
        for w in (w for swaps in self.swaps for w in swaps):
            goes, comes = (set(self._ever([h])) for h in (w.old, w.new))
            apart = [x for x in out if (x[0] | x[1]).isdisjoint(goes | comes)]
            for gone, come in (x for x in out if all(x is not y for y in apart)):
                goes, comes = goes | gone, comes | come
            out = [*apart, (goes, comes)]
        return out

    def _ever(self, handles) -> dict:
        """`{id: handle}` of `handles`, of all that ever stood for one of them, in this play too, and of what these hold."""
        out, n = _family(self.members.ever(_family(handles).values()).values()), 0
        while self.coming and n != len(out):
            n = len(out)
            if more := [new for went, new in self.coming if id(new) not in out and not went.isdisjoint(out)]:
                out |= _family(self.members.ever(_family(more).values()).values())
        return out

    def _lots(self, ids) -> list:
        return [k for k, (goes, _) in enumerate(self.threads) if not goes.isdisjoint(ids)]

    def _asks_who(self, handles) -> tuple:
        """The facts that go into what `handles` mean in this play; none where they can only mean themselves."""
        if not self.threads and not self.members.named:
            return ()
        ids = set(self._ever(handles))
        if not (lots := self._lots(ids)) and self.members.named.isdisjoint(ids):
            return ()
        ids -= {i for i in _family(handles) if i not in self.members.named}  # whether those are there changes no name
        return *(("who", k) for k in lots), *(("stage", i) for i in ids.union(*(self.threads[k][1] for k in lots)))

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

        item, out = leaf.item, []
        mobjects = list(getattr(item, "mobjects", ()))
        given = list(vars(item).get("_subjects_given") or mobjects)

        def say(turn: int, do, *args, sets, asks=(), edge="start", own=False, rank=None) -> None:
            """`own`: at the start of the item itself, not of the group whose clock it is on."""
            apart = own or leaf.shown is not WHOLE
            part = (leaf.span if own else leaf.shown) if apart else None
            share = part and part[edge == "end"]
            at = {0.0: "start", 1.0: "end"}.get(share) if apart else edge
            ends = False if edge == "start" else None if apart else _lasts(order, leaf.place)
            begins = edge == "start" and (None if apart else _lasts(order, leaf.place))
            out.append(_Said(leaf, item, do, args, sets, asks, leaf.place, at, share, ends, begins,
                             (edge == "end" and not apart and bool(leaf.groups), i, turn), rank))

        if its := self.swaps[i]:
            goes, comes = self._ever([w.old for w in its]), _family([w.new for w in its])
            who = {("who", k): object() for k in self._lots(goes)}
            sets = {**_all("stage", goes, False), **_all("stage", comes, True), **who,
                    **_all("z_index", (id(m) for w in its for m in _drawn(w.new)), _INHERITED),
                    **_all("foreground", goes, False), ("foreground", id(its[0].new)): _INHERITED, _LISTED: None}
            zs = tuple(("z_index", i) for i in goes)
            say(0, None, its, "start", sets={**who, **_all("stage", comes, True)} if its[0].fades else sets, asks=zs, rank=_SWAP)
            if its[0].fades or its[0].shape and self._may_be_there(its):
                say(0, None, its, "end", sets=sets, asks=zs, edge="end", rank=_SWAP)
        says = [x for x in item._said() if x[0] != "order"]
        asks = self._asks_who(_operands(item)) if leaf.finds or says else ()
        if leaf.finds and asks:
            say(0, self.state.finds, leaf, sets={}, asks=asks, rank=_FINDS)
        front = None if isinstance(item, Remove) else _NOTHING
        for what, h, value in says:
            if what == "foreground":
                front = value
            elif not asks:
                say(1, self._tell, h, what, value, sets={(what, id(h)): value}, own=item._writes_own_clips())
        if asks and any(what != "foreground" for what, *_ in says):
            sets = {(what, k): value for what, h, value in says if what != "foreground" for k in self._ever([h])}
            say(1, self._tell_what_is_there, item, sets=sets, asks=asks, own=item._writes_own_clips(), rank=_FINDS)
        if front is not _NOTHING:
            its = self._ever(given) if front is False else {id(h): h for h in given}
            say(1, self._forward, given, front, asks=self._asks_who(given) if front is False else (), rank=_FINDS if front is False else None,
                sets={**_all("foreground", its, bool(front)), _LISTED: None})
        if grows := vars(item).get("_grows"):
            say(2, self._grow, *grows, sets={})
        joins, leaves = item._presence() if getattr(item, "_layout_calls", None) else ((), ())
        if getattr(item, "introducer", False):
            its = self._ever(mobjects)
            say(2, self._come, given, mobjects, rank=_COMES, sets={**_all("stage", {**its, **dict.fromkeys(map(id, given))}, True),
                                                                   **{("who", k): object() for k in self._lots(its)}})
        elif adds := _adds(item):
            its = self._ever(adds)
            say(2, self._add, adds, asks=self._asks_who(adds), rank=_FINDS, sets=_all("stage", its, True))
        elif type(item).__name__ == "TransformFromCopy":
            joins = [item.target_mobject]
            say(2, self._again, joins, rank=_COMES, sets={("who", k): object() for k in self._lots(self._ever(joins))})
        if joins:
            say(6, self._come, joins, joins, sets=_all("stage", _family(joins), True), edge="end")
        if self.both_ways and (its := given if getattr(item, "remover", False) else mobjects if getattr(item, "introducer", False) else ()):
            say(4, self._begin, its, sets=_all("way", self._ever(its), item), own=True)
        if gone := [*(given if getattr(item, "remover", False) else ()), *leaves]:
            say(3, self._go, gone, isinstance(item, Remove), sets=_all("stage", self._ever(gone), False),
                asks=(*self._asks_who(gone), *(_all("way", self._ever(gone), None) if self.both_ways else ())), edge="end")
        return sorted(out, key=lambda s: s.turn[-1])

    def _may_be_there(self, swaps) -> bool:
        """Whether something of what comes is on the stage by now, or may be by where it takes another's place."""
        ids = {k for w in swaps for k in _family([w.new])}
        return not (self.here | self.brought).isdisjoint(ids) or sum(
            not ids.isdisjoint(_family([w.new])) for its in self.swaps for w in its) > len(swaps)

    # -- what is said ----------------------------------------------------------------------------
    def edited(self, h, now, name: str) -> None:
        """A line changed by `h.<name>` what that means there, `now`."""
        from palladion.expr import call_site

        if now is h:
            self.edits.pop(id(h), None)
        else:
            self.edits[id(h)] = h, now, name, call_site()[:2]

    def _take(self, item, source, target) -> object:
        """`Members.take`, the change it made; warns where what comes back was meant to have been changed by its name."""
        import warnings

        from .presence import OffScreenWarning

        self.members.take(item, source, target, self)
        change = self.members.moments[-1].changes[-1]
        for i in self.edits.keys() & change.came:
            h, now, name, site = self.edits.pop(i)
            warnings.warn_explicit(OffScreenWarning(
                f"`{name}` of {which(h)} is made to {which(now)}, which stood for it by this line, and {_said(item)} then brings "
                "the first back as it was. To change that one, do it while it is on the screen itself, or once what stood for "
                "it is off (`scene.remove(b)`)"), OffScreenWarning, *site)
        return change

    def _again(self, handles) -> None:
        """`handles` come on by their own names."""
        its = [h for h in handles if self.members.touches(h)]
        if its:
            self._begins()
        for h in its:
            self._take(self.by, None, h)

    def _come(self, given, handles) -> None:
        its = self._its(handles, itself=True)
        self._again(handles)
        self._put(given, its)

    def _add(self, handles, unasked=None) -> None:
        """What a change of shape finds for `handles` is on the stage from there on: Manim's `Transform` adds its subject."""
        its = self._its(handles)
        if off := [x for x in its.values() if x.node is not None and id(x) not in self.here]:
            on = any(self.on_stage(x) for x in its.values())
            self._again(off)
            self._put([] if on else handles, its)

    def _begins(self) -> None:
        """What is said of who stands for whom from here on begins with what `play` takes with this."""
        if self.moment is None:
            self.members.begin()
            self.moment = self.members.moments[-1]

    def _grow(self, into, joins, before, leaves) -> None:
        self._begins()
        self.members.grow(self.by, into, joins, before, leaves)

    def _put(self, given, family) -> None:
        self.pinned.update(family)
        self.pinned.update((id(h), h) for h in given)
        self.put.update(map(id, given))
        self.here |= family.keys()
        self.seen |= family.keys()

    def _begin(self, handles) -> None:
        """`self.by` begins to take `handles` off, or to bring them on."""
        self.last.update(dict.fromkeys(self._its(handles), self.by))

    def _go(self, handles, itself: bool, unasked=None) -> None:
        """What brings one of `handles` on again, or takes it off itself, before this is done, has it (`takeover.Returns`)."""
        if itself:  # `scene.remove(a)` takes nothing off where all of `a` was replaced, which the build says
            handles = [h for h in handles if self.members.replaced(h, self) is None]
        self._off({k: h for k, h in self._its(handles, itself=itself).items() if self.last.get(k, self.by) is self.by})

    def _off(self, family) -> None:
        self.pinned.update(family)
        self.put -= family.keys()
        self.here -= family.keys()

    def _tell_what_is_there(self, item, unasked) -> None:
        try:
            now, _ = self.state.on_what_stands(item)
        except (DiagnosticError, NotImplementedError):  # the build says so
            now = item
        for what, h, value in now._said():
            if what not in ("foreground", "order"):
                self._tell(h, what, value)

    def _tell(self, h, what: str, value) -> None:
        h = self.state.made_for(h)
        if what == "z_index":
            self.pinned[id(h)] = h
            self.told.add(id(h))
        self._have(h, what, value)

    def _have(self, h, what: str, value) -> None:
        from palladion.mobject.handle import settling

        with settling():
            getattr(self.state.touch(h), f"_put_{what}")(value)

    def _forward(self, given, front, unasked=None) -> None:
        """`given` in front (`front`), or no more by itself (None), or with all it means and holds there (False)."""
        from .scene import _restructured

        its = self._its(given) if front is False else {id(h): h for h in given}
        self.pinned.update(its)
        now = _restructured(self.front, set(its), facts=self) + (list(given) if front else [])
        self.front = list({id(h): h for h in now}.values())

    def _change_places(self, its: list, rivals: dict) -> None:
        """What `its`, the beginnings or ends of animations at one moment, put in the place of another: each finds what was
        there before all of them."""
        names, places, come = [], [], set()  # who stands for whom from here on; who is there; what comes with these
        for s in its:
            swaps, edge = s.args
            for w in swaps:
                if edge == "start":
                    new = _family([w.new]).keys()
                    w.late = w.shape and (self.there(w.new) or not come.isdisjoint(new))
                    come |= new
                if w.late == (edge == "end"):
                    names.append((s, w))
                if (w.fades or w.late) == (edge == "end"):
                    places.append((s, w))
        for s, w in names:
            with contextlib.suppress(WhichOne):  # the build says so
                w.was = self.members.name(w.old, self)
            w.gone, w.drawn = self._its([w.was]), _drawn(w.was, self._in)
            w.apart = id(w.was) in self.put or not self.on_stage(w.was)
        for s, w in places:
            w.unknown, w.z = self._unasked(s, rivals), self._depths(w)
        if names:
            self._begins()
        for s, w in names:
            self.by = w.item
            s.made = [*(s.made or ()), change := self._take(w.item, w.old, w.new)]
            self.took.update((id(new), old) for old, new in change.went)
            w.over = {id(old): new for old, new in change.went}
            lies = [id(m) for m in w.drawn if m.node is not None]  # several that become one: it has the place of the first
            w.over = dict.fromkeys(lies if w.fades else lies[:1], w.new) | w.over
        for s, w in names:
            if w.fades:
                self._put([w.new], self._its([w.new], itself=True))
        for _, w in places:
            self._off(w.gone)
        come = {i: new for _, w in reversed(places) for i, new in w.over.items()}
        self.front = list({id(x): x for x in (come.get(id(h), h) for h in self.front)}.values())
        for _, w in places:
            self._place(w)

    def _place(self, w: _Swap) -> None:
        new, old = w.new, w.was
        self._put([new] if w.apart else [], self._its([new], itself=True))
        self.pinned[id(old)] = old
        self._give_order(w.drawn, _drawn(new))
        for m in (m for m in _drawn(new) if id(m) in w.z):
            if id(m) in self.told or m.node is not None and "_z_said" in vars(m.node) or not self._agree(own_z(m), 0):
                continue  # it was given one of its own
            self.unknown.pop(("z_index", id(m)), None)
            if w.unknown is not None:
                self.unknown["z_index", id(m)] = w.unknown
            elif not self._agree(own_z(self.state.state(m)), w.z[id(m)]):
                self._have(m, "z_index", w.z[id(m)])

    def _depths(self, w: _Swap) -> dict:
        """The `z_index` that each object of what comes finds in its place, by its id: that of the one it comes out of, or,
        of what fades into another's place, that of the highest."""
        from palladion.morph.family import _Mob, align, tree

        def stands(h):
            return _Mob(h, bool(h._has_own_points()), [stands(m) for m in self._in(h)])

        zs = {id(m): own_z(self.state.state(m)) for m in w.drawn if m.node is not None and self.there(m)}
        new = _drawn(w.new)
        if not zs:
            return {}
        z = max(zs.values(), key=lambda z: z if isinstance(z, (int, float)) else 0.0) if w.fades else next(iter(zs.values()))
        out = dict.fromkeys(map(id, new), z)
        if w.fades or all(self._agree(z, other) for other in zs.values()):
            return out
        old = {id(x): m for m in w.drawn if m.node is not None for x in m.get_family()}
        to = {id(x): m for m in new if m.node is not None for x in m.get_family()}
        found = {}
        with contextlib.suppress(ValueError):  # the build says so
            for a, b in align(stands(w.was), tree(w.new), type(w.item).__name__):
                if not b.faded and id(a.handle) in old and id(b.handle) in to:
                    found.setdefault(id(to[id(b.handle)]), zs.get(id(old[id(a.handle)])))
        out |= found
        return {k: z for k, z in out.items() if z is not None}

    def _in(self, h) -> list:
        """What is in `h` as things stand."""
        with contextlib.suppress(WhichOne):  # the build says so
            return self.inside(h) if h._submobjects and self.members.touches(h) else h._submobjects
        return h._submobjects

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
        return [said[i] for unit in _in_turn(after, []) for i in unit], rivals

    @staticmethod
    def _together(a: _Said, b: _Said, order) -> bool:
        """Whether the two are at one moment, and nothing puts one after the other."""
        if a.edge != b.edge or a.place is b.place:
            return a.edge == b.edge and a.share == b.share
        if a.edge is None or order.listed(a.place, b.place) is not None:
            return False
        p, q = (id(a.place), a.edge), (id(b.place), b.edge)
        return order._least_after(p, q, 0) and order._least_after(q, p, 0)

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
        # two that begin together each find what was there before them; else one begins a frame or more before the other
        alike = a.rank == b.rank == _SWAP and a.edge == b.edge and not self._together(a, b, order)
        for by in filter(None, (order, order.kept())):
            for one, other, sooner in ((a, b, True), (b, a, False)):
                p, q = (id(one.place), one.edge or "end"), (id(other.place), other.edge or "start")
                least = order.core.frame if by._least_after(p, q, order.core.frame) else 0 if not alike and by._least_after(
                    p, q, 0) and self._ends_first(one, other, one.turn[1] < other.turn[1]) else None
                if least is not None:
                    if by is not order:
                        order.assume(one.place, p[1], other.place, q[1], least)
                    return sooner
        return None

    @staticmethod
    def _ends_first(a: _Said, b: _Said, listed: bool) -> bool | None:
        """Whether `a` is taken first where the two are at one moment; None where that goes by what is not known."""
        if a.rank != b.rank and None not in (a.rank, b.rank) and a.ends is b.ends is False:
            return a.rank < b.rank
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

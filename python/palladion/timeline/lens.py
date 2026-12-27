"""What an authored handle stands for when a timeline item begins (AD15).

Who stands for whom is asked of `members.Members`: here are the moments it is asked for, by the times the compile has
worked out. From where a replacement begins, an action of what it took the place of, or of a group that held that, acts on
what stands there now. Nothing here changes an authored handle.

What a `Transform` makes of an object stays that object's (`shapes.py`). Two things of it are known only here: whether
each of its members has a fill now, and what draws an object that drew nothing before.
"""

from __future__ import annotations

from contextlib import contextmanager
from dataclasses import dataclass
from functools import cached_property

from palladion.mobject.collection import projection as _group
from palladion.mobject.handle import Mobject
from palladion.mobject.membership import CARRIER, members_now

from .members import Members, WhichOne, _said, by_the_author, declared, swaps, told_late, which
from .members import _family as _in
from .seats import drawn_now


@dataclass(frozen=True, eq=False)
class Stands:
    tree: Mobject
    nodes: tuple


def _site(item):
    path, line = item.site[:2]
    return f"{type(item).__name__} at {path}:{line}"


def _family(root):
    seen, stack = set(), [root]
    while stack:
        h = stack.pop()
        if id(h) not in seen:
            seen.add(id(h))
            yield h
            stack.extend(reversed(members_now(h)))


class _When:
    """The moment `item` begins (`members.Members`)."""

    def __init__(self, lens, item):
        self.lens, self.item = lens, item
        self._after: dict[tuple, bool] = {}
        self._there: dict[int, bool] = {}

    def counts(self, change) -> bool:
        return self.after(change.item, change.ends)

    def after(self, play, ends: bool | None = None) -> bool:
        """Whether `play`, which changes who stands for whom, has done it: it does as it begins, or at its end
        (`ends`; None: as `Lens.late` has it). At one time that nothing puts in order it comes before all but its like,
        what starts as a copy, and what only says something (`x.animate(run_time=0).set_order(...)`) and is written before
        it."""
        got = self._after.get((id(play), ends))
        if got is None:
            if self.lens.late(play) if ends is None else ends:
                return play is not self.item and self.lens.over(play, self.item, need=True)
            got = None if play is self.item else self.lens.begun(play, self.item)
            if got is None:
                listed = self.lens.compiler.listed
                got = not _takes_as_it_was(self.lens, self.item) and not (
                    play is not self.item and only_says(self.item) and listed(self.item) < listed(play))
            self._after[id(play), ends] = got
        return got

    def there(self, h) -> bool:
        got = self._there.get(id(h))
        if got is None:
            got = self._there[id(h)] = self.lens.there(h, self)
            if not got and self.lens.members.touches(h):  # what it brought may all have been replaced since
                got = self._there[id(h)] = any(map(self.there, self.lens.members.members(h, self)))
        return got

    def leaves(self, h) -> bool:
        """Whether something that takes `h` off has begun."""
        return self.lens.leaves(h, self)

    def refuse(self, why: str):
        raise WhichOne("MANIM_FORM_UNSUPPORTED", f"{_said(self.item)} {why}", *self.item.site[:2])


class _Takers:
    """What may come to stand for what, whenever that is: `pairs` of what is named as changing and what then takes its place
    (None: nothing). By a name that is used twice, what took the place of that changes too."""

    def __init__(self, pairs):
        self.to: dict[int, list] = {}  # by the id of what is named as changing: what takes its place
        for h, target in pairs:
            self.to.setdefault(id(h), []).append(target)
        self.by: dict[int, set] = {}  # by the id of what took a place: the ids of those by whose names it may change
        names, grew = [i for i, its in self.to.items() if len(its) > 1], True
        while grew:
            grew = False
            for i in names:
                for m in self.reach(self.to[i]):
                    if i not in (by := self.by.setdefault(id(m), set())):
                        by.add(i)
                        grew = True

    def reach(self, handles) -> list:
        """`handles`, what each holds, and all that may stand for one of these."""
        out, named, stack = {}, set(), [h for h in handles if h is not None]
        while stack:
            for m in _family(stack.pop()):
                if id(m) not in out:
                    out[id(m)] = m
                    for i in {id(m), *self.by.get(id(m), ())} - named:
                        named.add(i)
                        stack += [t for t in self.to.get(i, ()) if t is not None]
        return list(out.values())


class Lens:
    """One compile's answer to who stands for whom at any point of it."""

    def __init__(self, compiler):
        self.compiler = compiler
        self._restore: list[tuple] = []
        self._bound: list[tuple] = []
        self._origins: dict[int, tuple] = {}
        self._begun: dict[tuple, bool | None] = {}
        self._moments: dict[int, _When] = {}
        self._swaps: dict[int, list] = {}
        self._rows: dict[tuple, set] = {}  # what an item brings on or takes off, by the ids of the nodes
        self._absent: dict[tuple, set] = {}
        self._late: set[int] = set()  # the ids of the replacements that put something in its place where they end
        self._ending: dict[int, list] = {}  # id of one of these -> those that end with it
        # What a `set(placement=...)` puts back, and what goes beside a layout of those once one of its items stands apart.
        self._put_back = {id(h) for it in compiler.items for targets in vars(it).get("_placements", ()) for h, _ in targets}
        self._besides: dict[int, Mobject] = {}

    def moved(self) -> None:
        """Some objects have another node above them now (`Seats.take`)."""
        self._moments.clear()
        self._rows.clear()

    # -- the moments ------------------------------------------------------------------------------
    def begun(self, play, item) -> bool | None:
        """Whether `play` has begun when `item` begins; None where they begin at one time and nothing puts them in order."""
        key = id(play), id(item)
        if key not in self._begun:
            self._begun[key] = self._has_begun(play, item)
        return self._begun[key]

    def _has_begun(self, play, item) -> bool | None:
        c = self.compiler
        if play is item or c._holds(play, item) or c._holds(item, play):
            return False
        if c._before(play, item):
            return True
        if c._before(item, play):
            return False
        a, b = self.interval(play), self.interval(item)
        if a is b or c._instant_of(c.item_of[id(a)], "start") == c._instant_of(c.item_of[id(b)], "start"):
            return None
        (first, _), (second, _) = self._spans(play, item, "begins")
        return None if first == second else first < second

    def _spans(self, play, item, what: str) -> tuple:
        """The frames over which each of the two plays."""
        c = self.compiler
        if c._frames(need=False) is None or (got := c._solved_pair(self.interval(play), self.interval(item))) is None:
            from .shapes import ShapeOrder

            raise ShapeOrder(
                "MANIM_FORM_UNSUPPORTED",
                f"{_said(item)} reaches what {_said(play)} changes, and the timeline does not say which {what} first. "
                "Put the two in a Sequential, or start one `.at(other.start + seconds)`", *item.site[:2])
        return got

    def interval(self, item):
        return self.compiler._timed(self.played(item))

    def played(self, item):
        """`item`, or the lagged group it is a member of, with which it begins (`Compiler.clock`)."""
        while (group := self.compiler.member_group.get(id(item))) is not None:
            item = group
        return item

    def moment(self, item) -> _When:
        got = self._moments.get(id(item))
        if got is None:
            got = self._moments[id(item)] = _When(self, item)
        return got

    @cached_property
    def went(self) -> dict[int, tuple]:
        """Of each that something takes the place of, by the id of its node: that, and the changes that do so."""
        out: dict[int, tuple] = {}
        for change in (c for moment in self.members.moments for c in moment.changes):
            for m in {id(m): m for s, _ in change.went for m in s.get_family() if m.node is not None}.values():
                out.setdefault(id(m.node), (m, []))[1].append(change)
        return out

    def stands(self, node, item) -> list:
        """What draws in the place of `node` as `item` begins, for what follows it (`followers`)."""
        if (got := self.went.get(id(node))) is None:
            return [node]
        return [x.node for x in self.members.name(got[0], self.moment(item)).get_family() if x.node is not None] or [node]

    def swaps(self, item) -> list:
        """`(what goes, what takes its place)` of each replacement that `item` is."""
        got = self._swaps.get(id(item))
        if got is None:
            got = self._swaps[id(item)] = swaps(item)
        return got

    @property
    def changers(self) -> bool:
        """Whether anything changes who stands for whom."""
        return bool(self.members.moments)

    def late(self, play) -> bool:
        """Whether what `play` puts in the place of another is in sight as it begins, or comes at that time by one written
        before. It stays where it is, and the other one goes there, and gives way to it at the end."""
        self.members  # worked out with them
        return id(play) in self._late

    def puts(self, item) -> list:
        """What stays where `item` ends: what it puts in the place of another, and what those do that end with it, where
        they do so then."""
        return [t for x in self._ending.get(id(item), (item,)) for _, t in self.swaps(x)]

    @cached_property
    def members(self) -> Members:
        """The changes in time, each worked out from those before it."""
        out = self.__dict__["members"] = Members()
        items = self.compiler.items
        gone = self._takers.to.keys() | self._takers.by.keys()
        waits: list[tuple] = []  # (what changes who stands for whom, whether it does so at its end), in time
        for item in items if gone or any("_grows" in vars(item) for item in items) else ():
            for ends in (False, True):
                if not ends and (self.swaps(item) or "_grows" in vars(item)) or any(
                        id(m) in gone for h in _comes(item, "end" if ends else "start") for m in _family(h)):
                    self._put(waits, (item, ends))
        while waits:
            now = [waits.pop(0)]
            while waits and all(self._order(x, waits[0]) is None for x in now):
                now.append(waits.pop(0))
            whens = {id(item): _When(self, item) for item, _ in now}
            for k, (item, ends) in enumerate(now):
                if not ends and getattr(item, "_changes_shape", False) and any(
                        self.shows(self._draws(item, t), whens[id(item)]) or _put_by(self, now[:k], t)
                        for _, t in self.swaps(item)):
                    self._late.add(id(item))
            puts = [item for item, ends in now if ends == self.late(item)]
            comes = [(item, x, ends) for item, ends in now for h in (_comes(item, "end") if ends else () if self.late(item) else
                                                                     _comes(item))
                     for x in ([h] if all(h is not a for a in _adds(item)) else self._off(out, h, whens[id(item)]))]
            if len(ends_now := [item for item in puts if self.late(item)]) > 1:
                self._ending.update((id(item), ends_now) for item in ends_now)
            for item, other in ((x, y) for x in puts if self.late(x) for y, ends in waits if ends and self.late(y)):
                if t := next((t for _, t in self.swaps(item) for s, _ in self.swaps(other) if not _in(t).keys().isdisjoint(
                        _in(out.name(s, _When(self, other))))), None):
                    whens[id(item)].refuse(f"puts {which(t)} in its place where it ends, and {_said(other)} still changes that into "
                                           "another then. Give the two one length, or have one begin after the other")
            if puts or comes:
                out.begin()
            for item in puts:
                for source, target in self.swaps(item):
                    out.take(item, source, target, whens[id(item)])
            for item, h, ends in comes:
                out.take(item, None, h, whens[id(item)], ends)
            for item, ends in now:
                if not ends and (grows := vars(item).get("_grows")):
                    out.grow(item, *grows)
            for item, ends in now:
                if not ends and self.late(item):
                    self._put(waits, (item, True))
        return out

    def _off(self, members: Members, h, when: _When) -> list:
        """What `h` means and holds then that is not on the screen."""
        its = _in(members.name(h, when), lambda x: members.members(x, when)).values()
        return [x for x in its if x.node is not None and not self.there(x, when)]

    def _in_group(self, play, item) -> tuple | None:
        """When each of the two plays within the lagged group that both begin with, `(start, end)` in parts of its time."""
        from .composition import AnimationGroup

        group = self.played(item)
        if self.interval(play) is not self.interval(item) or not isinstance(group, AnimationGroup):
            return None
        its = _within(group, play), _within(group, item)
        return None if None in its else its

    def _draws(self, item, h) -> set:
        """The ids of the nodes that draw `h` as `item` begins."""
        from palladion.core.nodes import DRAWS

        from .presence import _subtree

        return {id(n) for top in self.at(item, h, itself=True).nodes for n in _subtree(top) if isinstance(n, DRAWS)}

    def _put(self, waits: list, x: tuple) -> None:
        """`x` among `waits`, by its time."""
        k = len(waits)
        while k and self._order(x, waits[k - 1]):
            k -= 1
        waits.insert(k, x)

    def _order(self, x: tuple, y: tuple) -> bool | None:
        """Whether the change `x`, `(its item, whether at its end)`, comes before `y`; None where they come at one time."""
        (a, ends), (b, end) = x, y
        if ends != end:
            return self.over(a, b, need=True) if ends else not self.over(b, a, need=True)
        if not ends:
            return self.begun(a, b)
        if (a is b) or self.interval(a) is self.interval(b):
            return None
        c = self.compiler
        if c._before(a, b) or c._before(b, a):
            return c._before(a, b)
        (_, first), (_, second) = self._spans(a, b, "ends")
        return None if first == second else first < second

    # -- who is on the screen, for the few questions that go by it ------------------------------------
    @cached_property
    def _takers(self) -> _Takers:
        return _Takers((h, t) for item in self.compiler.items for h, t in (
            *((m, t) for source, t in self.swaps(item) for m in _family(source)),
            *((grows[0], t) for grows in [vars(item).get("_grows")] if grows for t in grows[1])))

    @cached_property
    def _reach(self) -> dict[int, list]:
        """By the id of a node: what may bring it on or take it off, `(its place in the script, the item)`."""
        from .presence import _subtree

        out, self._reached = {}, {}
        for k, item in enumerate(self.compiler.items):
            nodes = set()
            for m in self._takers.reach([*_comes(item), *_comes(item, "end"), *_goes(item), *(
                    h for pair in self.swaps(item) for h in pair)]):
                if m.node is not None and id(m.node) not in nodes:
                    nodes.update(id(n) for n in _subtree(m.node))
            for i in nodes:
                out.setdefault(i, []).append((k, item))
            self._reached[id(item)] = nodes
        return out

    def beside(self, item) -> list:
        """What else may bring on, or take off, something of what `item` does."""
        reach = self._reach
        return list({id(x): x for i in self._reached.get(id(item), ()) for _, x in reach[i] if x is not item}.values())

    def there(self, h, when: _When) -> bool:
        """Whether `h`, or something in it, is on the screen as `when.item` begins, by what has begun and what is over."""
        return self.shows({id(n) for n in h.family_nodes()}, when)

    def shows(self, mine: set, when: _When) -> bool:
        """`there`, of the nodes with the ids `mine`."""
        from .presence import _Event, first_what_gives_way

        c, item, events = self.compiler, when.item, []  # `(edge, kind, the ids of what of `mine` comes or goes)`
        plays = {k: play for i in mine for k, play in self._reach.get(i, ()) if play is not item}
        for k in sorted(plays):
            play = plays[k]
            begun = self.begun(play, item) is True or bool(self.swaps(play)) and not self.late(play) and when.after(play)
            window = self._in_group(play, item)
            for edge in ("start", "end") if begun or window and window[0][0] < window[1][0] else ():
                its = [(kind, ids) for kind in ("out", "in") if (ids := self.row(play, kind, edge) & mine)]
                if its and (edge == "start" or (window[0][1] <= window[1][0] if window else self.over(play, item, need=True))):
                    events += [(_Event(0.0, self.interval(play), edge, play, 2 * k + (edge == "end")), *x) for x in its]
        here = mine & (vars(c).get("present") or c._present_now())
        for group in c._in_time(events):
            for _, kind, ids in first_what_gives_way(group, c):
                here = here | ids if kind == "in" else here - ids
        return bool(here)

    def stays(self, item, node) -> bool:
        """Whether `node` is in sight as `item` begins, and nothing takes its place then."""
        from .presence import _subtree

        return self.shows({id(n) for n in _subtree(node)}, self.moment(item)) and not any(
            self.begun(play, item) is None and id(node) in self.row(play, "out", "start")
            for _, play in self._reach.get(id(node), ()) if play is not item and self.swaps(play))

    def leaves(self, h, when: _When) -> bool:
        """Whether something is taking `h` off: it has begun, and isn't over."""
        mine = {id(n) for n in h.family_nodes()}
        return any(play is not when.item and self.begun(play, when.item) is not False and not self.over(play, when.item) and
                   not self.row(play, "out", "end", over=False).isdisjoint(mine)
                   for play in {k: play for i in mine for k, play in self._reach.get(i, ())}.values())

    def over(self, play, item, need: bool = False) -> bool:
        """Whether `play` is over when `item` begins. `need`: refuses where the timeline does not say."""
        c = self.compiler
        if c.before(play, item):
            return True
        if play is item or c._before(item, play) or c._holds(play, item) or c._holds(item, play) \
                or self.interval(play) is self.interval(item):
            return False
        got = self._spans(play, item, "comes") if need else c._solved_pair(self.interval(play), self.interval(item))
        return got is not None and got[0][1] <= got[1][0]

    def row(self, play, kind: str, edge: str, over: bool = True) -> set:
        """The ids of the nodes that `play` brings on (`kind` "in") or takes off at its `edge`, by the names it was given: what it
        puts in another's place is there from where it does. What something brings in again before it is gone never goes, which
        can be told once `play` is `over`."""
        from .presence import _subtree

        got = self._rows.get(key := (id(play), kind, edge, over, late := self.late(play)))  # which may not be told yet
        if got is None:
            goes, comes = zip(*self.swaps(play)) if self.swaps(play) else ((), ())
            start, returns = edge == "start", self.compiler.returns
            if kind == "in":
                its = [*(((h, not late) for h in (goes if late else comes)) if start else ((h, True) for h in comes) if late else ()),
                       *((h, self.itself(play, h)) for h in _comes(play, edge))]
            else:
                its = [(h, False) for h in (() if start and late else goes if start else [*_goes(play), *(goes if late else ())])]
            tops = [n for h, itself in its for n in self.at(play, h, itself=itself).nodes]
            got = {id(n) for top in tops if kind == "in" or start or not over or returns.of(play, top) is None for n in _subtree(top)}
            self._rows[key] = got
        return got

    # -- the question ----------------------------------------------------------------------------------
    def origin(self, h):
        return self._origins[id(h)][1] if id(h) in self._origins else h

    def itself(self, item, h) -> bool:
        """Whether `item` means `h` itself, whatever stands for it: it brings it on, or takes it off as `scene.remove`
        does, or turns something into it."""
        return h is getattr(item, "target_mobject", None) or _is_remove(item) or all(h is not x for x in _adds(item)) and any(
            h is x for x in (*_comes(item), *_comes(item, "end"), *(t for _, t in self.swaps(item))))

    def name(self, item, handle):
        """What the name `handle` means in `item`."""
        h = self.origin(handle)
        return self.members.name(h, self.moment(item), itself=self.itself(item, h))

    def family(self, item, handle, but=()) -> list:
        """What `handle` means in `item` and what that holds then, at any depth. `but`: the ids of nodes, what is in the
        objects of which is left out."""
        h, when = self.name(item, handle), self.moment(item)
        if not but and not self.members.touches(h):
            return h.get_family()
        return list(_in(h, lambda x: () if x.node is not None and id(x.node) in but else self.members.members(x, when)).values())

    def slots(self, item, h, itself: bool = False) -> tuple[tuple, frozenset]:
        """What is in `h` as `item` begins, and by which changes. `itself`: for what `item` means by its own name."""
        when = self.moment(item)
        return tuple(self.members.members(h, when, itself=itself)), self.members.changes(h, when)

    def changes(self, item, h) -> frozenset:
        """The changes that put into `h` what is in it as `item` begins."""
        return self.members.changes(h, self.moment(item))

    def at(self, item, handle, *, itself: bool | None = None) -> Stands:
        """What `handle` stands for as `item` begins: itself, or a stand-in with what is in it then."""
        root, members, shapes = self.origin(handle), self.members, self.compiler.shapes
        if getattr(item, "_layout_calls", None) and any(shapes.last_of(h, item) is not None for h in _family(root)):
            raise NotImplementedError(
                f"TRANSFORM_OWNER: {_site(item)} sets the slots of {root!r} after a Transform of one of its items, and a "
                "layout gives each item the room of the shape it was made with. Play the pose before the Transform, or "
                "move the items themselves (`item.animate.shift(...)`).")
        if not members.touches(root) and not shapes.carries:
            return Stands(root, tuple(root.family_nodes()))
        when = self.moment(item)
        itself = self.itself(item, root) if itself is None else itself
        if _is_remove(item) and members.replaced(root, when) is not None:
            return Stands(root, tuple(root.family_nodes()))  # none of it is there any more
        answers, seen, its = {}, set(), {id(m) for m in _family(root)}

        def inside(h) -> list:
            if itself:
                places, lacks = members.places(h, when, itself=True)
                if not _is_remove(item):
                    members._refuse_part(h, lacks, when)
                places = [p.h for p in places]
            else:
                places = members.acts(h, when)
            had, seats = {id(m) for m in members_now(h)}, self.compiler.__dict__.get("seats")
            return [m for m in places if (id(m) in had or id(m) not in its)  # what came into it and is elsewhere in the root
                    and (h.node is not None or seats is None or (s := seats.seat_of(m)) is None or id(s.owner) not in its - seen)]

        def resolve(h):  # what draws an object that comes later is in it for the whole film, and counts from then on
            key = id(h)
            if key in answers:
                return answers[key]
            if key in seen:
                raise RuntimeError("a cycle in a substituted family")
            seen.add(key)
            old = tuple(members_now(h))
            now = tuple(resolve(self.origin(k)) for k in (*inside(h), *shapes.drawn_for(item, h)))
            if len(old) == len(now) and all(a is b for a, b in zip(old, now)) and not (
                    h.node is not None and h._owns_members() and self._holds_seats(h.node)):
                view = h
            elif h.node is None or stands_apart(h, item):
                view = _group(h, now)
                if h.node is not None and id(h) in self._put_back:
                    from palladion.mobject.pose import Beside

                    if id(h) not in self._besides:
                        self._besides[id(h)] = Beside(h, self.compiler)
                    self._besides[id(h)].stand_beside(view, item)
            elif getattr(item, "_layout_calls", None):
                raise NotImplementedError(
                    f"TRANSFORM_OWNER: {_site(item)} sets the slots of {h!r} after a ReplacementTransform of one of "
                    "its items, whose new shape stands where the target stood and has no slot. Play the pose before the "
                    "transform, or move the items themselves (`item.animate.shift(...)`).")
            elif h._owns_members() and any(id(m) not in {id(x) for x in old} and id(m) not in self._origins and (
                    (s := self.compiler.seats.seat_of(m)) is None or s.owner is not h) for m in now):
                view = h  # what came stands beside it, in the scene (`seats.py`)
            else:
                view = _beside(h, now)
                if h._owns_members():
                    view._drawn_now = [(n, alone) for n, _, alone in drawn_now(h, members, when)]
            if view is not h:
                self._origins[id(view)] = (view, h)
            answers[key] = view
            seen.remove(key)
            return view

        tree = resolve(members.name(root, when, itself=itself))
        return Stands(tree, tuple(tree.family_nodes()))

    def _holds_seats(self, node) -> bool:
        seats = self.compiler.__dict__.get("seats")
        return seats is not None and id(node) in seats.over

    def out_of(self, item, top) -> set:
        """The ids of the nodes under `top`, one that `item` brings on, of what isn't in it then: what another took the
        place of, and what takes a place in it later."""
        from .presence import _subtree

        got = self._absent.get((id(item), id(top)))
        if got is None:
            got, seats = set(), self.compiler.__dict__.get("seats")
            for owner in {id(o): o for n in _subtree(top) if (o := getattr(n, "_palladion_owner", None)) is not None
                          and o.node is n and not getattr(o, "LAYS_OUT", False) and self.members.touches(o)}.values():
                its = {id(m.node) for m in owner.get_family() if m.node is not None}
                its |= {k for k, s in (seats.under if seats is not None else {}).items() if s.owner is owner}
                got |= its - {id(m.node) for m in self.at(item, owner, itself=True).tree.get_family() if m.node is not None}
            self._absent[id(item), id(top)] = got
        return got

    def left_by(self, item) -> list:
        """`(what a scene.remove was given, what took its place and stays on the screen)` for each it finds replaced."""
        if not _is_remove(item) or not self.changers:
            return []
        when, out = self.moment(item), []
        gone = {id(n) for h in item.removes() for n in self.at(item, h).nodes}
        for h in item.removes():
            its = self.members.replaced(h, when) or ()
            if stays := [x for x in its if self.there(x, when) and not all(id(n) in gone for n in x.family_nodes())]:
                out.append((h, stays))
        return out

    def view(self, item, handle):
        return self.at(item, handle).tree

    def prepare(self, item):
        """Has `item` act on what stands for what it names, through planning, emission and checking, until the compile ends."""
        from palladion.mobject.handle import settling

        old, its = vars(item).copy(), _operands(item)
        self._restore.append((item, old))
        for h in its:
            self.compiler.shapes.settle(item, h)
        views = {id(h): self.view(item, h) for h in its}
        changed = any(id(v) != key for key, v in views.items())
        if not _can_prepare(item):
            if changed and _changes_something(item):
                raise NotImplementedError(
                    f"TRANSFORM_CONSUMER: {_site(item)} uses a prebuilt shape or copy of an object one of whose "
                    "members was replaced. Name a VGroup of the replacement's target and the other members.")
            return

        if (check := getattr(item, "_check_view_operands", None)) is not None:
            check(views)
        if (check := getattr(item, "_check_view_defaults", None)) is not None:
            check(views[id(item.mobject)])
        with settling():
            replay = getattr(item, "_replay_views", None)
            if replay is not None and (changed or item._says_anew()):
                replay(views)
            if changed:
                operands = {k: v for k, v in old.items() if id(v) in views and views[id(v)] is not v}
                self._bound.append((item, operands, old["mobjects"]))
                # Stage compile-local views, never author new operands on a played item.
                vars(item)["mobjects"] = tuple(views.get(id(h), h) for h in old["mobjects"])
                vars(item).update((k, views[id(v)]) for k, v in operands.items())
            if replay is None:
                item._prepare()

    def check_named(self) -> None:
        """Refuses what changes an object into itself while another stands for it: the name would mean both. And refuses what a class of the author's own says only once it is planned of who comes and who goes, where another
        object stands for one of those: the others were planned by who stands for whom."""
        from .animation import Animation

        for item in self.compiler.items if self.members.named else ():
            h = getattr(item, "target_mobject", None)
            if h is not None and h is item.mobject and (now := self.members.name(h, when := self.moment(item))) is not h:
                when.refuse(f"changes {which(h)} into itself, and {which(now)} stands for it there. Name that one as what "
                            f"changes: `{type(item).__name__}(b, a)`")
        if not (its := [(x, k) for x in self.compiler.items for k in ("replaces", "introduces", "introduces_at_end", "removes")
                        if isinstance(x, Animation) and told_late(x, k)]):
            return
        known = self.members.named.union(*(c.came for moment in self.members.moments for c in moment.changes))
        for item, what in its:
            for x in getattr(item, what)():
                h = x[1] if what == "replaces" else x[0] if isinstance(x, tuple) else x
                mine = {id(m) for m in _family(h)}
                if not known.isdisjoint(mine) or what == "replaces" and any(
                        not mine.isdisjoint(_in(o)) for y in self.compiler.items if y is not item and
                        self.begun(y, item) is not True for o in _operands(y)):
                    self.moment(item).refuse(
                        f"says in `{what}` what becomes of {which(h)} only once it is planned, and who stands for whom is worked "
                        "out before that. Say it by an animation of its own beside this one (`FadeOut(x)`, `Remove(x)`, "
                        "`ReplacementTransform(a, b)`), or leave `_plan` and `_prepare` out of the class")

    def check_live(self):
        """A live read of a point that Python worked out from the shape an object was made with keeps to that shape after a
        `Transform` of it, and one of a point of what another took the place of stays with that one: the first is refused
        and the second warned of, where what reads it is seen after that began."""
        from .followers import warn_left
        from .presence import _above, _read_targets, _stated_exprs, _subtree
        from .view import _exprs

        compiler = self.compiler
        redrawn = compiler.shapes.redraws() if "shapes" in compiler.__dict__ else {}
        left = {id(m.node): c for moment in self.members.moments for c in moment.changes for s, _ in c.went
                for m in _family(s) if m.node is not None}
        if not redrawn and not left:
            return

        made = compiler.shapes.made if redrawn else lambda n: n
        consumers, points, stays = {}, {}, {}
        frames = compiler.model_frames() or {}

        def before(item, play):
            if item is None:
                return False
            if compiler.before(item, play):
                return True
            # The tree alone cannot order siblings under Parallel.
            a, b = frames.get(id(item)), frames.get(id(play))
            return a is not None and b is not None and a[1] <= b[0]

        shapes = compiler.__dict__.get("shapes")
        begins = {id(s.clock.interval) for s in shapes.all} if shapes is not None else ()

        def check(node, exprs, item=None, taken=False):
            """`taken`: a change of shape's own clip, which takes how its ends stand as it begins."""
            for read in _read_targets(exprs):
                if read.drawing is not None:
                    continue  # a change of shape's, taken once as it begins
                consumers.setdefault(id(read.node), []).append((node, item))
                if taken or read.channel != "world" or read.captured or hasattr(node, CARRIER) or any(made(n) is read.node for x in (
                        node, *vars(node).get("_moves", ())) for n in _above(x)):
                    continue
                if (play := redrawn.get(id(read.node))) is not None and item is not play and not before(item, play):
                    points[id(node), id(play)] = node, read.node, play
                if not read.captured and (change := left.get(id(read.node))) is not None and item is not change.item \
                        and id(node) not in left and not before(item, change.item):
                    stays[id(node), id(change)] = node, change

        nodes = _subtree(compiler.core.root)
        if (view := compiler.s.__dict__.get("_view")) is not None:
            nodes += _subtree(view)
        # What a replacement draws itself shows while it plays, and reads its two ends for that.
        drawn_by = {id(n): it for it in compiler.items if getattr(it, "_own_changes", None) is not None
                    for m in it._between.submobjects for n in _subtree(m.node)} | compiler.__dict__.get("_kept_for", {})
        for node in nodes:
            if node.casts is not None or node.parent is not None and node.parent.casts is not None:
                continue  # an object's shadow, which leaves with the drawing it reads
            # Where a change of shape finds its two ends is read once, as it begins.
            taken = {id(x) for d in getattr(node, "drawings", ()) for x in (*d.source.move, *d.target.move)}
            check(node, [x for x in _stated_exprs(node) if id(x) not in taken], drawn_by.get(id(node)))
            for clip in node.clips():
                fields = (clip.start, clip.end, clip.rate, clip.expr, clip.spring)
                item = compiler.item_of.get(id(clip.interval))
                check(node, _exprs(fields, []), item, getattr(item, "_changes_shape", False) or id(clip.interval) in begins)

        def gone(follower, play):
            # Presence retains removed nodes. A leaf may go before the
            # replacement yet still feed another, visible follower.
            stack, seen = [follower], set()
            while stack:
                node = stack.pop()
                if id(node) in seen:
                    continue
                seen.add(id(node))
                if node.parent is not compiler.core.root or node.children:
                    return False
                if any(off is None or not before(off[0], play) for _, off in compiler.on_screen(node)):
                    return False
                stack.extend(n for n, item in consumers.get(id(node), ()) if not before(item, play))
            return True

        for node, of, play in points.values():
            if not gone(node, play):
                name = of.key or of.type_name
                raise NotImplementedError(
                    f"TRANSFORM_LIVE: {node.key or node.type_name} follows a point of {name} worked out from the shape it "
                    f"was made with, and {_site(play)} gives it another. Follow its box, which is that of the shape it "
                    f"has at each moment (`x.always.next_to({name}, UP)`, `{name}.live.get_right()`), or write "
                    "`ReplacementTransform(a, b)` there and follow b.")
        for node, change in stays.values():
            if not gone(node, change.item):
                warn_left(node, change)

    @contextmanager
    def authored_operands(self):
        """A membership query reads the score, not a partially projected plan."""
        planned = []
        try:
            for item, operands, subjects in reversed(self._bound):
                state = vars(item)
                planned.append((state, {k: state[k] for k in (*operands, "mobjects")}))
                state.update(operands, mobjects=subjects)
            yield
        finally:
            for state, saved in reversed(planned):
                state.update(saved)

    @property
    def prepared(self) -> bool:
        """Whether an item stands with what is there in the place of what it names."""
        return bool(self._bound)

    def restore_operands(self):
        for item, operands, subjects in reversed(self._bound):
            vars(item)["mobjects"] = subjects
            vars(item).update(operands)
        self._bound.clear()

    def close(self):
        self.restore_operands()
        for item, old in reversed(self._restore):
            vars(item).clear()
            vars(item).update(old)
        self._restore.clear()


def _operands(item) -> list:
    """What `item` itself acts on or reads. A lagged group's members each have their own start, so of a group these are the
    `group` it was given and what it names beside its members (what a `Circumscribe` goes round)."""
    from .composition import AnimationGroup

    out = [h for h in item._handles() if isinstance(h, Mobject)]
    if isinstance(item, AnimationGroup):
        inner = {id(_real(m)) for a in item.animations for m in a._handles() if isinstance(m, Mobject)}
        out = [_real(h) for h in (item.group, *out) if isinstance(h, Mobject) and (h is item.group or id(_real(h)) not in inner)]
    if (source := item.__dict__.get("_copied_source")) is not None:
        out.append(source)
    return list({id(h): h for h in out}.values())


def changed_by(item) -> list:
    """The objects that `item` moves, fades, takes off, gives another shape or puts in an order: not those it only paints, or goes by."""
    from palladion.mobject.animate import AnimationBuilder

    from .composition import AnimationGroup

    if isinstance(item, AnimationGroup):
        return [h for a in item.animations for h in changed_by(a)]
    paints = type(item) is AnimationBuilder and not item._layout_calls and not any(
        v._ops or v.__dict__.get("_cast_ends") for v in item._views.views.values())
    out = [*_taken_off(item), *(() if paints else getattr(item, "mobjects", ()))]
    return list({id(h): h for h in map(_real, out) if isinstance(h, Mobject)}.values())


def takes_off(item) -> bool:
    """Whether `item` takes something off, puts another in its place, or says what order it is in."""
    from .composition import AnimationGroup

    return any(map(takes_off, item.animations)) if isinstance(item, AnimationGroup) else bool(_taken_off(item))


def _taken_off(item) -> list:
    return [*_goes(item), *(h for h, _ in swaps(item)), *(h for h, _ in declared(item, "places")), *(h for _, h, _ in item._said())]


def _real(h):
    """The handle of a view (`.animate`'s, `.live`'s), else `h`."""
    return h.__dict__.get("_real", h)


def _takes_as_it_was(lens, item) -> bool:
    """Whether `item` starts from its object as that is before all that begins with it: a replacement, or a copy's change."""
    from palladion.morph.morphing import Morphing

    return bool(lens.swaps(item)) or isinstance(item, Morphing) and item._reshapes is None


def only_says(item) -> bool:
    """Whether `item` changes nothing but what is said of an object: its `z_index`, its order, whether it shows."""
    from palladion.mobject.animate import AnimationBuilder

    return type(item) is AnimationBuilder and not item._layout_calls and bool(item._said()) and not any(
        v._ops or v._paint or v._values or v.__dict__.get("_cast_ends") for v in item._views.views.values())


def _within(group, item) -> tuple | None:
    """When `item` plays in the lagged `group`, `(start, end)` in parts of the group's own time."""
    from .composition import AnimationGroup

    whole = group.max_end_time
    for (start, end), a in zip(group.timings, group._played(), strict=True) if whole else ():
        got = (0, 1) if a is item else _within(a, item) if isinstance(a, AnimationGroup) else None
        if got is not None:
            return tuple((start + (end - start) * x) / whole for x in got)
    return None


def _put_by(lens, plays: list, h) -> bool:
    """Whether one of `plays`, `(item, whether it is at its end)`, puts `h`, or something in it, on as it begins."""
    mine = {id(m) for m in _family(h)}
    return any(id(m) in mine for item, ends in plays if not ends
               for x in ([t for _, t in lens.swaps(item)] or getattr(item, "_comes_on", tuple)()) for m in _family(x))


def _comes(item, edge: str = "start") -> list:
    """What `item` brings on by its own name, at its start or at its end."""
    name = "introduces" if edge == "start" else "introduces_at_end"
    if _by_flags(item, "introducer", name):
        return [*(item.mobjects if item.introducer else ()), *getattr(item, "_comes_on", tuple)()] if edge == "start" else []
    its = declared(item, name)
    return its if edge == "start" else [h for h, _ in its]


def _adds(item) -> list:
    """What `item` changes as it stands, and puts on the screen where nothing is there that its name means: Manim's
    `Transform` adds its subject."""
    return [h for h in getattr(item, "_comes_on", tuple)() if h is getattr(item, "mobject", None)]


def _goes(item) -> list:
    """What `item` takes off at its end."""
    if _by_flags(item, "remover", "removes"):
        return list(item.mobjects if item.remover else ())
    return declared(item, "removes")


def _by_flags(item, flag: str, name: str) -> bool:
    """Whether `item` says who comes or goes by its `introducer` or `remover`, and not by a method of its author's."""
    from .animation import Animation
    from .composition import AnimationGroup

    return isinstance(item, Animation) and not isinstance(item, AnimationGroup) and getattr(
        item, flag, None) is not None and not by_the_author(item, name)


def _is_remove(item) -> bool:
    from palladion.animation.remove import Remove

    return isinstance(item, Remove)


def _beside(h, now) -> Mobject:
    """A stand-in for `h`, which draws something itself, with `now` beside that."""
    out = object.__new__(type(h))
    vars(out).update({k: v for k, v in vars(h).items() if k != "_members_view"}, _submobjects=list(now), _parents={})
    return out


def _can_prepare(item):
    from .composition import AnimationGroup, LaggedStart

    # A plain group's group= is a suspension operand, not a precomputed
    # family like LaggedStartMap's. Each member prepares its own operands.
    plain = type(item) in (AnimationGroup, LaggedStart) and item.group is not None
    return plain or hasattr(item, "_replay_views") or getattr(item, "_can_defer", False)


def _changes_something(item) -> bool:
    """Whether `item` does more than say what comes and what goes, which presence asks of what stands there now."""
    from .animation import Animation

    return not isinstance(item, Animation) or any(
        getattr(type(item), k) is not getattr(Animation, k) for k in ("changes", "_plan", "_write_clips", "emit"))


def stands_apart(h, item) -> bool:
    """Whether `item` may act member by member on `h`, a layout container whose items a morph
    changed: the container draws nothing, so each item faded, moved or turned with the others
    is the same picture. A key pose sets the slots of the items it was made with."""
    return getattr(h, "LAYS_OUT", False) and not getattr(item, "_layout_calls", None)


def _bound(item, views):
    """`item` with the stand-ins of `views` (by the id of what each stands for) in place of what it names."""
    import copy

    local = copy.copy(item)
    replay = getattr(local, "_replay_views", None)
    if replay is not None:
        replay(views)
    vars(local)["mobjects"] = tuple(views.get(id(h), h) for h in item.mobjects)
    vars(local).update((k, views[id(v)]) for k, v in vars(item).items() if id(v) in views)
    return local


def members_needed(items) -> list:
    """What the items need the members of (`Item._members_needed`): of their own objects, and of what an item written
    before one puts in the place of an object that it acts on."""
    from .animation import Animation

    over, by, out = {}, {}, []  # `by`: the ids of what a line named since, as what stands for those changed again

    def later(h) -> list:
        its, named, stack = {}, set(), [id(h)]
        while stack:
            for i in {(k := stack.pop()), *by.get(k, ())} - named:
                named.add(i)
                stack += [id(t) for t in over.get(i, ()) if id(t) not in its]
                its.update((id(t), t) for t in over.get(i, ()))
        return list(its.values())

    for item in items:
        its = item._members_needed()
        out += its
        if over and isinstance(item, Animation):
            own = {id(h) for h in _comes(item)} - {id(h) for h in _adds(item)}
            out += [x for h in its if id(h) not in own for m in _family(h) for x in later(m)]
            out += [m for h in _operands(item) if id(h) not in own for x in later(h)
                    for m in _bound(item, {id(h): x})._members_needed()]
        for source, target in swaps(item):
            for x in later(source):
                by.setdefault(id(x), set()).add(id(source))
            over.setdefault(id(source), []).append(target)
        if grows := vars(item).get("_grows"):
            over.setdefault(id(grows[0]), []).extend(grows[1])
    return out


def prepare_items(items):
    """Every item's set-up at the hand-over, but that of an item whose object is or holds what another replaces, changes
    the shape of, or gives more parts: that one's is made where the timeline is known (`Lens.prepare`)."""
    from palladion.morph.morphing import Morphing

    from .animation import Animation

    by = {}
    for item in items:
        for source in (*(s for s, _ in swaps(item)), *(() if item._reshapes is None else (item._reshapes,))):
            for m in _family(source):
                by.setdefault(id(m), {})[id(item)] = None
        if grows := vars(item).get("_grows"):
            by.setdefault(id(grows[0]), {})[id(item)] = None
    takers = _Takers((m, t) for item in items for source, t in (*swaps(item), *(() if item._reshapes is None else (
        (item._reshapes, None),))) for m in _family(source))
    for item in items:
        item.__dict__.pop("_deferred", None)
        # A change of shape reads its objects as they are when it begins (`Shapes.tree`).
        if by and isinstance(item, Animation) and not isinstance(item, Morphing) and any(
                by.get(i, {}).keys() - {id(item)} for h in _operands(item) for m in _family(h) for x in
                (m, *vars(m).get("_stood", ())) for i in (id(x), *takers.by.get(id(x), ()))):
            item._deferred = True
            if _can_prepare(item):
                item.__dict__.pop("_prepared", None)
                item.__dict__.pop("_framed", None)
                continue
        item._prepare()

"""What stands for an object at a moment of the film, and who is in a group then.

From where `ReplacementTransform(a, b)` begins, `b` stands for `a`, until `a` is brought on again by name. A script's
names, its groups and what follows an object all ask that here, at the moment an action begins: the compile by the times
it has worked out (`lens.py`), the script by the plays before its line (`script_state.py`).

**A place in a group** that `b` took over is `b`'s from then on, on the screen or off. **A name**, and what is given to a
group after the replacement, means `b` while that is on the screen, and else `a`; and `a` itself for what brings it on or
takes it off as `scene.remove` does.

**Several at once** (`ReplacementTransform(VGroup(a, c), b)`): where the two sides have as many members each goes over to
its own. Else a group that holds all that went has `b` at the first one's place, and one that holds some of it keeps the
rest, and no action can say what it means there while `b` is on the screen. A group that has `b` already stays as it is.

**What joins an object drawn as one, or leaves it,** at a line after a play (`layer.add(y)`) is in it, or no more, from
there on.

**At one moment** each replacement finds what was there before it, so `R(a, b)` beside `R(b, c)` sends each on by one, and
all else that begins then finds what they brought. Two that take the place of one (`R(a, b)` beside `R(a, c)`) both stand
for it.
"""

from __future__ import annotations

import bisect
import contextlib
from dataclasses import dataclass, field, replace

from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject.membership import members_now


class WhichOne(DiagnosticError, NotImplementedError):
    """An action on what stands for two things at once (MANIM_FORM_UNSUPPORTED)."""


@dataclass(eq=False, slots=True)
class Change:
    """`target` takes the place of `source`, by `item`, which the script made at `line`; with no source it only comes on
    by its name. The rest is worked out from who stood where before it (`Members.take`)."""

    item: object
    source: object
    target: object
    line: int
    ends: bool = None  # whether at its end, else at its start; None: as what it puts in another's place (`Lens.late`)
    pairs: bool = True  # whether its members go over to the target's, where there are as many
    over: dict = None  # id of what goes -> what takes its place
    went: list = field(default_factory=list)  # the same as `(what goes, what takes its place)`
    several: tuple = ()  # (the ids of what goes and draws, the ids of that and of what holds it, what takes its place)
    came: frozenset = frozenset()  # the ids of what is on the screen by its own name from here on
    into: object = None  # the object drawn as one that `joins` are in from here on, before its part `before` (None: last),
    joins: tuple = ()  # and `leaves` no more
    before: object = None
    leaves: tuple = ()

    def instead(self, h):
        """What takes the place of `h`, alone or with more beside it; None where nothing does."""
        got = (self.over or {}).get(id(h))
        return got if got is not None else next((t for _, those, t in self.several if id(h) in those), None)


class Moment:
    """The changes that begin at one time."""

    def __init__(self):
        self.changes: list[Change] = []
        self.over: dict[int, Change] = {}  # id of what goes -> the change by which it goes
        self.came: frozenset = frozenset()


@dataclass(eq=False, slots=True)
class Place:
    """A place in a group: what stands there, the places it took over, by what change, and what that was until what had
    been there before it came back by its name. `given`: the names by which it was given once they meant another: it goes by
    all that ever stood for them. `still`: it stays what it is."""

    h: object
    was: tuple = ()
    by: Change = None
    beside: Place = None
    given: tuple = ()
    still: bool = False

    def ever(self):
        """What stood here."""
        stack = [self]
        while stack:
            p = stack.pop()
            yield p.h
            stack.extend(p.was)


def swaps(item) -> list[tuple]:
    """`(what goes, what takes its place)` of an animation after which another object stands for its own."""
    from palladion.morph.fade import FadeTransform
    from palladion.morph.matching import TransformMatchingShapes
    from palladion.morph.transform import ReplacementTransform

    if isinstance(item, (ReplacementTransform, FadeTransform, TransformMatchingShapes)):
        return [(item.mobject, item.target_mobject)]
    of: dict[int, tuple] = {}  # id of what goes -> it, and all that this item puts in its place
    for h, source in declared(item, "replaces"):
        of.setdefault(id(source), (source, []))[1].append(h)
    return [(source, those[0] if len(those) == 1 else _together(*those)) for source, those in of.values()]


def _definer(cls, name: str):
    return next((c for c in cls.__mro__ if name in vars(c)), None)


def by_the_author(item, name: str) -> bool:
    """Whether a class of the author's own defines the method `name` of `item`."""
    from palladion.animation.updaters import _author_class

    return _author_class(_definer(type(item), name))


def told_late(item, name: str) -> bool:
    """Whether what `item` says by its method `name` of who comes and who goes may go by what its class works out as it is
    set up or planned, so that it is only asked after that."""
    return by_the_author(item, name) and (by_the_author(item, "_plan") or by_the_author(item, "_prepare"))


def declared(item, name: str) -> list:
    """What `item` says by its method `name` of who comes and who goes, a group beside what those in it say. Nothing where
    that is `told_late` (`Lens.check_named`)."""
    from .animation import Animation
    from .composition import AnimationGroup

    if not isinstance(item, Animation):
        return []
    group = isinstance(item, AnimationGroup)
    if _definer(type(item), name).__module__ in ("palladion.timeline.animation", "palladion.timeline.composition") or told_late(item, name):
        return []

    def ids(x) -> tuple:
        return tuple(map(id, x)) if isinstance(x, tuple) else (id(x),)

    of_its = {ids(x) for a in item.animations if not told_late(a, name)
              for x in getattr(a, name)()} if group else ()
    return [x for x in getattr(item, name)() if ids(x) not in of_its]


def _pairs(item) -> bool:
    """Whether what goes and what comes are taken member by member, each to its own."""
    from palladion.morph.fade import FadeTransform, FadeTransformPieces
    from palladion.morph.matching import TransformMatchingShapes

    return isinstance(item, FadeTransformPieces) or not isinstance(item, (FadeTransform, TransformMatchingShapes))


class Members:
    """The changes of who stands for whom, in time. `when` is asked which of them have begun (`counts`) and whether an
    object is on the screen (`there`), and refuses what has no answer (`refuse`)."""

    def __init__(self):
        self.moments: list[Moment] = []
        self._of: dict[int, list[int]] = {}  # id of an object -> the moments at which it went or came
        self.named: set[int] = set()  # the ids of what ever went, and of what something joined or left
        self._grown: dict[int, list[int]] = {}  # id of what something joined or left -> the moments of that
        self.left: set[int] = set()  # the ids of what left an object that draws it still, as the last change has it
        self.within: dict[int, object] = {}  # id of what joined an object -> that one, as the last change has it

    def begin(self) -> None:
        """The changes taken from here on begin at a time of their own."""
        self.moments.append(Moment())

    def take(self, item, source, target, when, ends: bool | None = None) -> None:
        """`target` in the place of `source` (None: it only comes on), from where `item` begins, asked by `when`: what
        only comes on is taken after the replacements of its moment."""
        now = self.moments[-1]
        change = Change(item, source, target, vars(item).get("_made_seq") or 0, ends, _pairs(item))
        change.came = frozenset(_family(target, lambda x: self.members(x, when, itself=True)))
        ids = change.came
        if source is not None:
            change.over, several = {}, []

            def goes(s, t) -> None:
                if id(s) in change.came:
                    return  # it is in what comes
                change.over[id(s)] = t
                change.went.append((s, t))
                a, b = self.members(s, when), self.members(t, when, itself=True)
                if a and change.pairs and len(a) == len(b):
                    for x, y in zip(a, b):
                        goes(x, y)
                elif a:
                    those = _family(s, lambda x: self.members(x, when))
                    drawn = frozenset(_drawn(those)) - change.came
                    several.append((drawn, (frozenset(those) | self._around(those, drawn, when)) - {id(s)} - change.came, t))

            goes(self.name(source, when), target)
            change.several = tuple(several)
            went = change.over.keys() | {k for _, those, _ in several for k in those}
            for i in went:
                if (other := now.over.setdefault(i, change)) is change:
                    continue
                if i not in change.over or i not in other.over:
                    when.refuse(f"puts {which(target)} in the place of what {_said(other.item)} puts {which(other.target)} in "
                                "the place of, at the same time, one of them with more beside it, so it is not known what "
                                "goes where. Write `TransformFromCopy(a, b)` beside `ReplacementTransform(a, c)`, or start "
                                "one of them later")
                other.over[i] = change.over[i] = _together(other.over[i], change.over[i])
            self.named |= went
            ids = went | change.came
        now.changes.append(change)
        now.came |= change.came
        k = len(self.moments) - 1
        for i in ids:
            if k not in (at := self._of.setdefault(i, [])):
                at.append(k)

    def _around(self, those: dict, drawn: frozenset, when) -> set:
        """The ids of the groups beside `those` that hold nothing but some of what goes (`drawn`): they go with it."""
        out, stack = set(), list(those.values())
        while stack:
            for up in [ref() for ref in stack.pop()._parents.values()]:
                if up is None or up.node is not None or id(up) in out or id(up) in those:
                    continue
                with contextlib.suppress(WhichOne):  # what holds a part of something else that became one goes by itself
                    if _drawn(_family(up, lambda x: self.members(x, when))) < drawn:
                        out.add(id(up))
                        stack.append(up)
        return out

    def grow(self, item, into, joins=(), before=None, leaves=()) -> None:
        """`joins` are in `into`, an object drawn as one, from where `item` begins, and `leaves` are not."""
        self.moments[-1].changes.append(Change(item, None, None, vars(item).get("_made_seq") or 0, over={}, into=into,
                                               joins=tuple(joins), before=before, leaves=tuple(leaves)))
        self.named.add(id(into))
        if (k := len(self.moments) - 1) not in (at := self._grown.setdefault(id(into), [])):
            at.append(k)
        for h in leaves:
            self.within.pop(id(h), None)
        self.within.update((id(h), into) for h in joins)
        self.left = self.left - {i for h in joins for i in _family(h)} | {i for h in leaves for i in _family(h)}

    def grown(self, h) -> bool:
        """Whether something ever joined `h`, an object drawn as one, or left it."""
        return id(h) in self._grown

    def changed(self, h, when) -> tuple:
        """`(an item, what it did to it)` by which what stands in `h` isn't what stood there first."""
        return next(((p.by.item, "put another object in the place of a part of") for p in self.places(h, when)[0]
                     if p.by is not None), None) or (
            self.moments[self._grown[id(h)][-1]].changes[0].item, "gave another part to, or took one out of,")

    def given(self, h, when) -> list:
        """What `h`, an object drawn as one, was given: its parts, by whatever stands for them."""
        its = [Place(m) for m in members_now(h)]
        for k in self._grown.get(id(h), ()):
            if when.counts((now := self.moments[k]).changes[0]):
                its = _grown(its, now, h)
        return [p.h for p in its]

    def touches(self, h) -> bool:
        """Whether something that stands for `h`, or for what it holds, could be another object."""
        return bool(self.named) and any(k in self.named for k in _family(h))

    def ever(self, handles) -> dict:
        """`{id: object}` of `handles`, of all that ever stood for one of them, and of what these hold."""
        out, stack = {}, list(handles)
        while stack:
            if id(h := stack.pop()) in out:
                continue
            out[id(h)] = h
            stack += members_now(h)
            for k in self._grown.get(id(h), ()):
                stack += [x for c in self.moments[k].changes if c.into is h for x in c.joins]
            for k in self._of.get(id(h), ()) if id(h) in self.named else ():
                if (c := self.moments[k].over.get(id(h))) is not None:
                    stack += [c.over[id(h)]] if id(h) in c.over else [t for _, those, t in c.several if id(h) in those]
        return out

    def rename(self, old: dict) -> None:
        """What went or came so far of the groups that `old` names by their ids was what stands there for each: the author
        gives them other members from here on (`timeline.regroup`)."""
        def other(h):
            return old.get(id(h), h)

        def ids(those) -> frozenset:
            return frozenset(id(old[i]) if i in old else i for i in those)

        for moment in self.moments:
            for c in moment.changes:
                c.source, c.target = other(c.source), other(c.target)
                c.over = None if c.over is None else {id(old[i]) if i in old else i: other(t) for i, t in c.over.items()}
                c.went = [(other(s), other(t)) for s, t in c.went]
                c.several = tuple((ids(went), ids(those), other(t)) for went, those, t in c.several)
                c.came, c.joins, c.leaves = ids(c.came), tuple(map(other, c.joins)), tuple(map(other, c.leaves))
            moment.over = {id(old[i]) if i in old else i: c for i, c in moment.over.items()}
            moment.came = ids(moment.came)
        self._of = {id(old[i]) if i in old else i: at for i, at in self._of.items()}
        self.named = set(ids(self.named))

    # -- the question ----------------------------------------------------------------------------
    def name(self, h, when, *, itself: bool = False):
        """What the name `h` means then. `itself`: to what brings it on or takes it off."""
        if itself or id(h) not in self.named:
            return h
        places, lacks = self._after([Place(h, given=(h,))], when)
        self._refuse_part(h, lacks, when)
        now = places[0].h
        return now if now is h or when.there(now) else h

    def members(self, h, when, *, itself: bool = False) -> list:
        """What is in `h` then."""
        return [p.h for p in self.places(h, when, itself=itself)[0]]

    def changes(self, h, when) -> frozenset:
        """The changes, by their ids, that put into `h` what is in it then."""
        return frozenset(id(p.by) for p in self.places(h, when, names=False)[0] if p.by is not None or p.beside is not None)

    def places(self, h, when, *, itself: bool = False, names: bool = True) -> tuple[list[Place], list]:
        """The places in `h` then, and `(what it holds, what took the place of that and more)` for each it holds in part.
        `names`: with what each name given there means then."""
        its, grown = members_now(h), self._grown.get(id(h))
        if not self.named or grown is None and all(id(m) not in self.named for m in its):
            return [Place(m) for m in its], []
        line = vars(h).get("_made_turn")
        given = {id(m) for m in its if self._went(m, line)}  # names, each by what the others of them are too
        places, lacks = self._after([Place(m) if id(m) not in given else Place(m, given=(m,)) if names and not itself else Place(m, still=True)
                                     for m in its], when, of=h if grown else None)
        if given:  # such a name means itself where what stands for it is off the screen
            places = [q for p in places for q in ([p] if not p.given or p.h is p.given[0] or when.there(p.h) else [
                Place(m, given=(m,)) for m in p.given])]
        return places, lacks

    def _went(self, h, line: int | None) -> bool:
        """Whether the script had put another in the place of `h` by that line, so that `h`, given there, is a name."""
        return line is not None and any((c := self.moments[k].over.get(id(h))) is not None and c.line < line
                                        for k in self._of.get(id(h), ()))

    def acts(self, h, when) -> list:
        """What is in `h` for whatever goes by all of it, an action, a loop or an index: refused where that is not known."""
        return [m for _, m in self.stand(h, when)]

    def stand(self, h, when) -> list[tuple]:
        """`(a place in h, what stands there)` for each: where what gave a place away is back, that of the two that is there."""
        places, lacks = self.places(h, when)
        self._refuse_part(h, lacks, when)
        out, there = [], {id(p.h) for p in places}
        for p in places:
            now = p.h
            for other in (x for x in self.others(p, when) if id(x) not in there):
                if when.there(now):
                    when.refuse(f"reaches {which(h)}, which held {which(now)} until {which(other)} took its place. The first is "
                                "back, and the second is still there, so either could be meant. Name the two apart from "
                                "the group, or take one off first")
                now = other
            out.append((p, now))
        return out

    def others(self, place: Place, when, gone: bool = False) -> list:
        """What had `place`, or one that it came from, until one before that was back, or what stands for it; where that is
        there still (`gone`: or not)."""
        out, stack = {}, [(place, False)]
        while stack:
            p, had = stack.pop()
            stack += [(w, had) for w in p.was]
            if p.beside is not None:
                stack.append((p.beside, True))
            with contextlib.suppress(WhichOne):  # with others it became one: that is none of these
                if had and (x := self.name(p.h, when)) is not place.h and (gone or when.there(x) and not when.leaves(x)):
                    out[id(x)] = x
        return list(out.values())

    def replaced(self, h, when) -> list | None:
        """What stands for `h` then, where another object stands for every part of it; else None."""
        if (now := self.name(h, when)) is not h:
            return [now]
        out, its = [], {id(m) for m in members_now(h)}
        for p in self.places(h, when)[0] if its else ():
            now = [p.h] if p.was or id(p.h) not in its else self.replaced(p.h, when)
            if now is None:
                return None
            out += now
        return out or None

    # -- the walk --------------------------------------------------------------------------------
    def _family(self, h, when, end: int) -> dict:
        """`{id: object}` of `h` and what it holds at any depth, before the moment `end`."""
        def its(x) -> list:
            held = members_now(x)
            if id(x) not in self._grown and all(id(m) not in self.named for m in held):
                return held
            return [p.h for p in self._after([Place(m) for m in held], when, end=end, of=x)[0]]

        return _family(h, its)

    def _after(self, places: list[Place], when, *, end: int | None = None, of=None) -> tuple[list[Place], list]:
        """`places`, those of `of`, after the changes that have begun (`end`: of those before that moment), in turn: only what
        is named by a change is looked at."""
        lacks, k, grown, names = [], -1, self._grown.get(id(of), ()), [p for p in places if p.given]
        while (k := min((n for n in (*(self._next(h, k) for p in places if not p.still for h in p.ever()),
                                     next((n for n in grown if n > k), None)) if n is not None), default=None)) is not None:
            if end is not None and k >= end:
                break
            if when.counts(self.moments[k].changes[0]):
                places, lacks = self._go(places, lacks, self.moments[k], when, k)
                places = _grown(places, self.moments[k], of) if k in grown else places
                if names:  # one is there itself again, whatever stood for it
                    places = [next((n for n in names if n.h is p.h and any(n.h is g for g in p.given)), p) for p in places]
        return places, lacks

    def _next(self, h, k: int) -> int | None:
        at = self._of.get(id(h), ())
        i = bisect.bisect_right(at, k)
        return at[i] if i < len(at) else None

    def _go(self, places: list, lacks: list, now: Moment, when, k: int) -> tuple[list, list]:
        def has(target, but) -> bool:  # a group that holds it already, and keeps it
            return not all(p.given for p in but) and id(target) not in now.over and any(
                id(target) in self._family(p.h, when, k) for p in places if all(p is not q for q in but))

        for p in places:  # what had the place beside one that is back, and gives it to that one now
            while p.beside is not None and (c := now.over.get(id(p.beside.h))) is not None and c.over.get(id(p.beside.h)) is p.h:
                q = replace(p, beside=p.beside.beside)
                places = [q if x is p else x for x in places]
                p = q
        for p in places:
            # what a name meant may be gone, and the object itself go over to something else
            change, went = next(((c, h) for h in (p.ever() if p.given else [p.h]) if (c := now.over.get(id(h))) is not None),
                                (None, p.h))
            if p.still or change is None or (target := change.over.get(id(went))) is None or has(target, [p]):
                continue
            its = self._home(p, target) or (Place(target, (p,), change, given=p.given),)
            places = [x for q in places for x in (its if q is p else (q,))]
        for change in now.changes:
            for went, those, target in change.several:
                its = [p for p in places if id(p.h) in those and p.by not in now.changes and not p.still]
                if not its or has(target, its):
                    continue
                if went <= {i for p in its for i in _drawn(self._family(p.h, when, k))}:
                    one = Place(target, tuple(its), change, given=sum((p.given for p in its), ()) if all(p.given for p in its) else ())
                    places = [one if p is its[0] else p for p in places if p is its[0] or all(p is not q for q in its)]
                else:
                    lacks = [*lacks, ([p.h for p in its], target, change)]
        for p in (stack := list(places)):  # of several that are back in one place, the one that was there first
            if all(p is not q for q in places) or _back(p, now.came) is None:
                continue
            others = {i for o in places if o is not p and not p.given for i in self._family(o.h, when, k)}
            came = {i for c in now.changes if c is not p.by for i in c.came} - others
            if (back := _back(p, came)) is not None and others.isdisjoint(id(q.h) for q in back):
                its = [replace(q, beside=p) for q in back]
                places = [x for q in places for x in (its if q is p else [q])]
                stack += places  # what stood in the way of one may do so no more
        return places, [x for x in lacks if all(id(h) not in now.came for h in x[0])]

    @staticmethod
    def _home(place: Place, target) -> tuple:
        """The place or places that `place` took over by which `target` stood there before: there and back again. What had
        one of these until another before it was back is beside them still."""
        beside, those = place.beside, {id(target)}
        while place.was:
            if all(id(w.h) in those for w in place.was) or len(place.was) > 1 and all(
                    id(w.h) in {id(m) for m in members_now(target)} for w in place.was):
                return place.was if beside is None else tuple(replace(w, beside=beside) for w in place.was)
            if len(place.was) > 1:
                break
            place = place.was[0]
            beside = beside or place.beside
        return ()

    def _refuse_part(self, h, lacks: list, when) -> None:
        for its, target, change in lacks:
            now = self.name(target, when)
            if when.there(now):
                what = which(its[0]) if len(its) == 1 else f"{len(its)} objects"
                reach = f"reaches {what}" if h is its[0] else f"reaches {which(h)}, which holds {what}"
                when.refuse(f"{reach}, and {_said(change.item)} put {which(now)} in the place of that and of more, all at "
                            "once, so it is not known what is meant. Name what came, or give each its own in the "
                            "replacement: a group of as many as went")


def _grown(places: list, now: Moment, of) -> list:
    """`places`, those of `of`, after what joined it and left it at the moment `now`."""
    for change in (c for c in now.changes if c.into is of):
        places = [p for p in places if not any(x is m for x in p.ever() for m in change.leaves)]
        at = next((k for k, p in enumerate(places) if any(x is change.before for x in p.ever())), len(places))
        places = [*places[:at], *map(Place, change.joins), *places[at:]]
    return places


def _together(*those):
    """What stands for one thing in the place of which several come at once."""
    from palladion.mobject.collection import Group
    from palladion.mobject.handle import settling

    with settling():
        out = Group(*(x for h in those for x in each(h)))
        vars(out)["_together"] = True
    return out


def each(h) -> list:
    """`h`, or, where several stand for one thing together, each of them."""
    return list(h._submobjects) if vars(h).get("_together") else [h]


def _back(place: Place, came) -> tuple | None:
    """The places that `place` took over among which something came back by its name."""
    stack = [place.was]
    while stack:
        was = stack.pop()
        if any(id(p.h) in came for p in was):
            return was
        stack.extend(p.was for p in was)
    return None


def _family(h, its=members_now) -> dict:
    """`{id: object}` of `h` and what it holds at any depth, by `its(x)`, what is in an object."""
    out, stack = {}, [h]
    while stack:
        if id(x := stack.pop()) not in out:
            out[id(x)] = x
            stack.extend(its(x))
    return out


def _drawn(family: dict) -> set:
    """The ids of what draws among `family`: what holds nothing, and what draws something beside what it holds."""
    return {k for k, x in family.items() if not members_now(x) or x._has_own_points() and not x._owns_members()}


def which(h) -> str:
    """`h` as a message names it: what it is, and the line that made it."""
    site = vars(h).get("_made_at") if h.node is None else h.node.site
    return f"{h!r} (line {site[1]})" if site is not None and site[1] > 0 else repr(h)


def _said(item) -> str:
    from palladion.mobject.animate import AnimationBuilder

    path, line = item.site[:2]
    return f"{'`.animate`' if isinstance(item, AnimationBuilder) else type(item).__name__} at {path}:{line}"


__all__ = ["Change", "Members", "Moment", "Place", "WhichOne", "each", "swaps", "which"]

"""A property that one animation changes is taken over by a later one.

The colour of an object, its opacity, how much of a path shows, the value of a tracker: such a property is what one
animation at a time says it is. They are taken in the order they start, as moves are (`moves.py`), and those that start
on one frame in the order they are written. Each finds the property as it is on its first frame and goes on from there;
the one that had it stops there, and goes on with the rest of what it does.

- An accent (`Indicate`), which ends as it starts, stops nothing. It lies on what the others make of the property at each
  moment, and gives that back. What only adds to a value (`increment_value`) lies on it too, and what it adds stays.
- An object that comes in again while it is still leaving doesn't leave (`Returns`). The entrance goes from where the
  object is, not from its own start, and whatever else the leaving did goes back with it. One that is told twice to leave
  leaves with the later.

The engine takes one clip of a property at a time, so one that stops early gets a clip that ends there (`Properties`).
Clips that are written as they are (a spring, an updater's steps, a warp of points) take no part in this. Nor does a
change of shape, which leaves the paint to what changes it meanwhile (`shapes.py`), nor what fades from one object into
another: it says itself which of the two is there and what it looks like, so another change of either's paint meanwhile
is refused (`Properties.refuse`).
"""

from __future__ import annotations

import math
import warnings
from types import SimpleNamespace

import numpy as np

from palladion import expr as X
from palladion.core import timing as T
from palladion.core.nodes import Tracker
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject.values import fold
from palladion.paint.node import as_said
from palladion.rate import smooth

from .composition import AnimationGroup, Succession, _written
from .mapped import _Some, _apart, _components, _numbers
from .moves import _NEAR, _frames, _Held, _property

_ONE = 1. - 1e-12


class TakenOverWarning(UserWarning):
    """An animation never shows on a property, because one written after it starts on the same frame."""


# -- what comes in again while it leaves ----------------------------------------------------------
class Returns:
    """The objects that something takes away, and something later, before it is done, brings in again or takes away
    itself. Each is worked out as it is asked for, by the names of what begins before the first is over (`Lens.row`);
    `settle`, once all of them can be told, says of each animation whether it takes nothing off after all."""

    def __init__(self, compiler):
        self.compiler, self.times = compiler, {}
        for item in compiler.items:
            vars(item).pop("_called_off", None)  # of an earlier compile
        self._near: dict[int, list] = {}
        self._names: dict[tuple, dict] = {}  # (id of an animation, "removes" or "introduces") -> the nodes of that, by their ids
        self._by: dict[tuple, object] = {}  # (id of what takes a node off, the node's id) -> the first that has it meanwhile
        self.later = {}  # the same, of all that has one, with what it comes to in the end
        self.back = set()  # (id(an entrance), id(node)) where the node is still leaving
        self.parts = []

    def _all(self, flag: str) -> list:
        """The animations that take something off (`remover`), or bring something on (`introducer`), by a name."""
        return [x for x in self.compiler.items if getattr(x, flag, False) and not _rewrites(x) and not isinstance(x, AnimationGroup)]

    def _nodes(self, item, what: str) -> dict:
        if (got := self._names.get((id(item), what))) is None:
            got = self._names[id(item), what] = {id(n): n for h in getattr(item, what)() for n in self.compiler._nodes_at(item, h)}
        return got

    def _meantime(self, item) -> list:
        """What brings on or takes off something of what `item` takes off, and starts after it, before it is over."""
        if (got := self._near.get(id(item))) is None:
            got = self._near[id(item)] = [
                x for x in self.compiler.lens.beside(item) if (getattr(x, "remover", False) or getattr(x, "introducer", False))
                and not _rewrites(x) and not isinstance(x, AnimationGroup) and self._meanwhile(item, x)]
        return got

    def settle(self) -> None:
        goes = [x for x in self._all("remover") if self._meantime(x)]
        for item in goes:
            if found := [self.of(item, n) is not None for n in self._nodes(item, "removes").values()]:
                vars(item)["_called_off"] = all(found)
        if goes:
            self.parts = [(x, item, m) for x in self._all("introducer") for n in self._nodes(x, "introduces").values()
                          for item, m in self._wholes(x, n, goes)]

    def _wholes(self, item, node, goes):
        """What takes away the object that holds `node`, as one, while `item` brings `node` in."""
        while (node := node.parent) is not None:
            for x in goes:
                if id(node) in self._nodes(x, "removes") and self._meanwhile(x, item) and self.of(x, node) is None:
                    yield x, node

    def refuse(self) -> None:
        """Refuses the entrance of a part while the whole leaves, whose way out has all of its parts."""
        from .compile import _name

        for item, first, whole in self.parts:
            raise DiagnosticError(
                "PROPERTY_CONFLICT", f"{_written(item)} brings in a part of {_name(whole)} while {_written(first)} (line "
                f"{first.site[1]}) still takes the whole of it away: the part would go with the rest.", *item.site[:2],
                fix=self.compiler.put_in_order(first, item) + f", or let the {_written(first)} take the other parts alone.")

    def _first(self, item, node):
        """The first of the animations that have `node`, or what holds it, come or go while `item` takes it off."""
        if (key := (id(item), id(node))) not in self._by:
            above = [node]
            while above[-1].parent is not None:
                above.append(above[-1].parent)
            self._by[key] = min((x for x in self._meantime(item) if any(
                getattr(x, flag, False) and any(id(n) in self._nodes(x, what) for n in above)
                for flag, what in (("remover", "removes"), ("introducer", "introduces")))), key=self._turn, default=None)
        return self._by[key]

    def _meanwhile(self, first, x) -> bool:
        """Whether `x` starts after `first`, before that is over."""
        before = self.compiler.before
        if before(x, first) or before(first, x) or (mine := self.when(first)) is None or (its := self.when(x)) is None:
            return False
        return self._turn(first) < self._turn(x) and its.first < mine.last

    def _turn(self, item) -> tuple:
        return self.when(item).at, self.compiler.listed(item)

    def when(self, item):
        """The frames of the clip that `item` writes (`first`, `last`), and the first on which its own part of it runs
        (`at`); None where nothing says."""
        if id(item) not in self.times:
            c, window, x = self.compiler, (0., 1.), item
            while id(x) not in c.intervals:
                group = c.places[id(x)].parent
                if not isinstance(group, AnimationGroup) or isinstance(group, Succession):
                    self.times[id(item)] = None
                    return None
                k = next(i for i, a in enumerate(group._played()) if a is x)
                window, x = group._window(k, SimpleNamespace(window=window)), group
            frames = _frames(c, x, c.intervals[id(x)], c._frames(need=False))
            self.times[id(item)] = None if frames is None else _When(*frames, window)
        return self.times[id(item)]

    def after(self, leaf, item) -> bool:
        """Whether `leaf`, which writes a clip that `Properties` has, starts after `item` does."""
        if _rewrites(leaf) or (when := self.when(item)) is None:
            return False
        first = leaf.first if isinstance(leaf, _Stretch) else None if (its := self.when(leaf)) is None else its.at
        return first is not None and when.at < first

    def of(self, item, node):
        """The later animation that has `node` where `item` takes it, or what holds it, off; None where it goes."""
        if not getattr(item, "remover", False) or _rewrites(item) or isinstance(item, AnimationGroup) or not self._meantime(item):
            return None
        its = self._nodes(item, "removes")
        while node is not None and id(node) not in its:
            node = node.parent
        if node is None or (by := self._first(item, node)) is None:
            return None
        while getattr(by, "remover", False) and (then := self.of(by, node)) is not None:
            by = then  # one that a second leaving has goes by what becomes of that one
        self.later[id(item), id(node)] = by
        if not getattr(by, "remover", False):
            self.back.add((id(by), id(node)))
        return by

    def finds(self, item, node) -> bool:
        """Whether `item` brings in a `node` that is still there."""
        while self.back and node is not None:
            if (id(item), id(node)) in self.back:
                return True
            node = node.parent
        return False


class _When:
    def __init__(self, first, last, window=(0., 1.)):
        self.first, self.last, self.window = first, last, tuple(map(float, window))
        self.at = first + math.ceil(window[0] * (last - first) - 1e-9)


def _rewrites(item) -> bool:
    """Whether `item` changes one object into another."""
    return getattr(item, "target_mobject", None) is not None


# -- one property ---------------------------------------------------------------------------------
class _Part(_When):
    """What one animation makes of the property: `value(p, current)` of its clip's progress."""

    def __init__(self, item, change, interval, clip, release, frames, index):
        super().__init__(*frames, change.window if change is not None else (0., 1.))
        self.item, self.change, self.interval, self.clip, self.release = item, change, interval, clip, release
        self.index, self.record, self.rests = index, None, ()
        self.raw = None if change is None else _said(change)
        self.starts = change is not None and _alike(self.raw, change.window[0])  # from what it finds
        self.accent = self.starts and _alike(self.raw, 1.)
        self.adds = self.starts and not self.accent and change.finish is None and _adds(change, self.raw)
        self.stays = False  # a leaving that something later calls off
        self.until = None  # the frame a later leaving takes its object off, where this one goes back to what it was
        self.back = None  # a leaving of the property that this one, an entrance, undoes
        self.returns = False  # an entrance of an object that is still there

    @property
    def by(self) -> tuple:
        return (self.change.by if self.change is not None else ()) or (self.item,)

    def progress(self, p, a: int, b: int):
        """Its clip's progress at `p` of the frames from `a` to `b`."""
        if (self.first, self.last) == (a, b):
            return p
        n = self.last - self.first
        if not n:
            return X.where(p * ((b - a) * (1 + _NEAR)) >= self.first - a, 1., 0.)
        q = (p * ((b - a) * (1 + _NEAR)) + (a - self.first)) / n
        return q if a >= self.first and b < self.last else X.clip(q, 0., 1.)


class _Reign:
    """The frames over which one part has the property (`a` to `b`), with the accents and additions that lie on it, and
    what is done at once (`first`) before it goes on from there."""

    def __init__(self, lead, a, b, first=()):
        self.lead, self.a, self.b, self.over, self.first = lead, a, b, [], [*first]
        self.whole = b  # where it would have ended

    parts = property(lambda self: (*self.first, self.lead, *self.over))


class Properties:
    """The clips of every property but an object's place, as the compile writes them, and those of the ones that
    overlap."""

    def __init__(self):
        self.written = {}  # (id(node), property) -> [(item, change, interval, clip, release, its record)]
        self.rewritten = {}  # the same of what changes one object into another: [(item, change, interval, release)]
        self.unseen = {}  # two animations that start on one frame -> (them, {a property of the first's: a node})
        self.twice = []  # (an animation that changes a property twice at once, that property, the node)
        self.goes_on = set()  # (id(an animation), id(node), property) of what starts from what it finds, or never shows
        self.made = False  # whether the clips that overlap have been made one
        # Of a clip that is a change and the accents on it: id(the clip) -> ((it, its node), whose, the frame at which the change is over, what it
        # leaves, what the accents alone make of what they play on).
        self.over = {}
        self.known = {}  # what `as_one` gave: (id(node), property) -> (how many records there were, them)
        self.rests = {}  # id(the record of a clip) -> [(clip, record)] of what goes on after it (`rests`)

    def record(self, compiler, c, interval, clip, release, record) -> None:
        by = c.by or (compiler.current,)
        if any(getattr(x, "_changes_shape", False) for x in by) and (c.prop != "opacity" or self.made):
            return  # it sees itself to what else has the paint (`shapes._put`), but for the fades of what pairs with nothing
        if any(map(_rewrites, by)):
            self.rewritten.setdefault((id(c.node), c.prop), []).append((compiler.current, c, interval, release))
            return
        self.written.setdefault((id(c.node), c.prop), []).append((compiler.current, c, interval, clip, release, record))

    def goes_on_with(self, node, prop, clip, record) -> None:
        """Notes a clip of what is left of the last change written of `node`'s `prop`, after that: there is none where another takes over before."""
        self.rests.setdefault(id(self.written[id(node), prop][-1][-1]), []).append((clip, record))

    def refuse(self, compiler) -> None:
        """Refuses a change of paint while the object is changed into another. Asked last: what checks more closely says
        better what is wrong."""
        from .compile import _name

        for item, prop, node in self.twice:
            raise DiagnosticError(
                "PROPERTY_CONFLICT", f"{_written(item)} changes the {prop.replace('_', ' ')} of {_name(node)} twice at once: by "
                "itself, and with what holds it.", *item.site[:2], fix="Give it objects that are no part of one another (an "
                "arrow holds its tip).")
        rewritten, changed = {key: [*its] for key, its in self.rewritten.items()}, {}
        for key in self.written:
            changed.setdefault(key[0], []).append(key)
        for item in compiler.items:  # what comes on at its end is drawn as it was given till then, whatever changes it meanwhile
            if _rewrites(item) and not getattr(item, "_changes_shape", False):
                for n in (n for h, _ in compiler._declared(item, "introduces_at_end") for n in compiler._nodes_at(item, h)):
                    for key in changed.get(id(n), ()):
                        rewritten.setdefault(key, []).append((item, SimpleNamespace(by=(item,), node=n), compiler._timed(item), False))
        solved = compiler._frames(need=False) if rewritten else None
        for key, rewrites in rewritten.items():
            others = [(item, c, iv, release) for item, c, iv, _, release, _ in self.written.get(key, ())]
            for k, (item, c, interval, release) in enumerate(rewrites):
                for other, d, iv, released in (*rewrites[:k], *others):
                    a, b = (d.by or (other,))[0], (c.by or (item,))[0]
                    if release or released or iv is not interval and (compiler.before(other, item) or compiler.before(
                            item, other)):
                        continue
                    spans = [_frames(compiler, *x, solved) for x in ((other, iv), (item, interval))]
                    if None in spans or min(s[1] for s in spans) <= max(s[0] for s in spans):
                        continue
                    raise DiagnosticError(
                        "PROPERTY_CONFLICT", f"{_written(a)} changes the {key[1].replace('_', ' ')} of {_name(c.node)} while "
                        f"{_written(b)} (line {b.site[1]}) changes one object into another, and says what both look like "
                        "until it is over.", *a.site[:2], fix=compiler.put_in_order(b, a) + ".")

    def as_one(self, compiler, node, prop, records) -> list:
        """The `records` of the clips on `node`'s `prop` as they are once those that overlap are one: of all that is written
        so far, for what asks while the compile still writes."""
        key = id(node), prop
        if self.made or key not in self.written:
            return records
        if key not in self.known or self.known[key][0] != len(records):
            run = None if self._twice(self.written[key]) else self._run(compiler, node, prop)
            self.known[key] = len(records), records if run is None else run.records(records)
        return self.known[key][1]

    def _run(self, compiler, node, prop, begins: bool = True) -> _Run | None:
        """What is written of `node`'s `prop`, in time; None where nothing overlaps, or nothing says when it plays. `begins`:
        whether the node says already what it is before that."""
        writes, returns = self.written[id(node), prop], compiler.returns
        touched = returns.later and any(returns.finds(x, node) or returns.of(x, node) is not None
                                        for item, c, *_ in writes for x in c.by or (item,))
        if not touched and all(compiler.before(a[0], b[0]) for a, b in zip(writes, writes[1:])):
            return None
        parts = self._parts(compiler, node, writes)
        return None if parts is None else _Run(compiler, node, prop, parts, begins)

    @staticmethod
    def _twice(writes):
        """The animation that writes one property twice at once."""
        seen = set()
        for item, c, interval, *_ in writes:
            by = (c.by or (item,))[0]
            if (key := (id(by), id(interval), c.window)) in seen:
                return by
            seen.add(key)

    def make_one(self, compiler, but=None) -> None:
        """Ends the clips that another takes over from, and has the later start from what it finds. `but`: asked again, for what
        has been written on what a change of shape draws beside a leaf too (`shapes._shared`), the keys that are done. What
        such a node begins as is written after this, and what never shows was said of the leaf."""
        said = [*self.unseen.items()]
        for (nid, prop), writes in [*self.written.items()]:
            if but is not None and (nid, prop) in but:
                continue
            node = writes[0][1].node
            if (x := self._twice(writes)) is not None:
                self.twice.append((x, *as_said(node, prop)[::-1]))
            elif (run := self._run(compiler, node, prop, begins=but is None)) is not None:
                run.write()
                self.goes_on |= {(id(x), nid, prop) for p in [p for p, _ in run.never] + [
                    r.lead for k, r in enumerate(run.reigns) if run._anew(k, r.lead)] for x in p.by}
        self.made = True
        if but is not None:
            self.unseen = dict(said)
            return
        for first, later, props in self.unseen.values():
            from .compile import _name

            what = " and ".join(p.replace("_", " ") for p in props)
            warnings.warn_explicit(
                f"{_written(first)} never changes the {what} of {_name(next(iter(props.values())))}: {_written(later)} (line "
                f"{later.site[1]}) changes that too, starts on the same frame and is written after it. Give one of them an "
                ".at(...) or a .delay(...), or leave one out.", TakenOverWarning, *first.site[:2])

    @staticmethod
    def _parts(compiler, node, writes) -> list | None:
        """What each animation makes of one property; None where nothing says when one plays, or where some follow a
        value and give it back while others keep what they set."""
        returns, out, solved = compiler.returns, [], compiler._frames(need=False)
        if len({w[4] for w in writes}) > 1:
            return None
        for item, c, interval, clip, release, record in writes:
            frames = _frames(compiler, item, interval, solved)
            if frames is None:
                return None
            by = (c.by or (item,))[0]
            part = _Part(item, c, interval, clip, release, frames, compiler.listed(by))
            part.record, part.rests = record, compiler.properties.rests.get(id(record), ())
            part.returns = returns.finds(by, node)
            out.append(part)
        for part in [*out]:
            by = part.by[0]
            if (later := returns.of(by, node)) is None:
                continue
            part.stays = True
            its = next((p for p in out if p.by[0] is later), None)
            if its is not None:
                continue
            when = returns.when(later)
            if getattr(later, "remover", False):
                part.until = when.last
                continue
            its = _Part(later, None, compiler._timed(later), None, part.release, (when.first, when.last),
                        compiler.listed(later))
            its.window, its.at, its.back = when.window, when.at, part
            out.append(its)
        return out


class _Run:
    """The changes of one property of one node in time."""

    def __init__(self, compiler, node, prop, parts, begins=True):
        solved = None if compiler is None else compiler._frames(need=False)
        self.compiler, self.node, self.prop = compiler, node, prop
        self.n = getattr(type(node), prop).components
        self.held, self.ends, self.numbers, self.left = {}, {}, {}, {}
        base, mine = _components(node.base(prop)), {id(p.clip) for p in parts}
        others = [compiler._interval_frames(c.interval, solved) if solved is not None else None
                  for c in node.clips(prop) if id(c) not in mine]
        self.alone = -1 if None in others else min((first for first, _ in others), default=math.inf)  # up to that frame
        # what it is before all of them, where that is a number
        self.numbers[0] = None if not begins or any(isinstance(v, X.Expr) for v in base) or self.alone < min(
            p.first for p in parts) else tuple(map(float, base))
        self.never = []  # (a part that another starting on the same frame leaves nothing of, that one)
        self.places = {}  # id(part) -> which of the reigns it is in; for one of `never`, the one that is there instead
        self.reigns = []
        for p in sorted(parts, key=lambda p: (p.at, p.last > p.first, p.accent, p.index)):
            self.take(p)

    def take(self, p) -> None:
        """Puts `p` in time, after all that starts before it."""
        for known in (self.numbers, self.ends):
            for k in [k for k in known if k >= len(self.reigns) - (known is self.ends) and k > 0]:
                del known[k]  # what it leaves of the last says that anew
        now, first = self.reigns[-1] if self.reigns else None, []
        on = now is not None and (p.at < now.b or p.at == now.a)
        if p.accent and on and p.last == p.first:
            self.never.append((p, now.lead))
            return
        if on and (p.accent or p.adds):
            now.over.append(p)
            now.b = now.whole = max(now.b, p.last)
            self.places[id(p)] = len(self.reigns) - 1
            return
        if on and p.at <= now.a:
            was = self.reigns.pop()
            now = self.reigns[-1] if self.reigns else None
            first = [x for x in was.parts if x.first == x.last]
            self.never += [(x, p) for x in was.parts if x not in first]
        elif on:
            now.b = p.at
        started = now is None or p.first >= now.b  # else its clip begins before its own part of it does
        self.places.update((id(x), len(self.reigns)) for x in (*first, p))
        self.reigns.append(_Reign(p, p.first if started else p.at, p.until or p.last, first))

    def write(self) -> None:
        made, gone = self._made()
        for p in gone:
            if p.clip is not None:
                self.node.drop_clip(p.clip)
        for clip, _ in self._left():
            self.node.drop_clip(clip)
        spans = [self._clip(k, r) for k, r in made]
        for p, by in self.never:
            self._never_shows(p, by)
        for inputs in self.held.values():
            inputs.write()
            self.compiler.moves.trackers += [t for t, _ in inputs.reads[::2]]
        key = id(self.node), self.prop
        self.compiler.written[key] = self._with(self.compiler.written[key], made, gone, spans)

    def records(self, records) -> list:
        """The `records` of the compile as `write` will leave them; nothing is written."""
        made, gone = self._made()
        return self._with(records, made, gone, [self._spans(r, _Span) for _, r in made])

    def _made(self) -> tuple:
        """The reigns that get a clip of their own, and the parts whose clips go."""
        made = [(k, r) for k, r in enumerate(self.reigns) if not self._as_written(k, r)]
        return made, [p for _, r in made for p in r.parts] + [p for p, _ in self.never]

    def _left(self) -> list:
        """The clips of what would go on after those that another takes over from, with their records."""
        return [x for p in [*(p for k, r in enumerate(self.reigns) if r.b < r.whole for p in r.parts), *(p for p, _ in self.never)] for x in p.rests]

    def _with(self, records, made, gone, spans) -> list:
        """`records` (`Compiler._clip_written`) with those of the reigns `made`, over `spans`, for those of the parts `gone`."""
        gone = {id(p.record) for p in gone if p.record is not None} | {id(record) for _, record in self._left()}
        out = [x for x in records if id(x) not in gone]
        for (k, r), during in zip(made, spans, strict=True):
            final = None if r.lead.release else self._numbers_at(k + 1)
            out.append((_Stretch(self.compiler, r.lead.item, during, r.a), tuple(dict.fromkeys(b for x in r.parts for b in x.by)),
                        None if final is None else lambda cur, final=final: final, lambda cur: cur))
        return out

    def _cut(self, k) -> bool:
        """Whether the `k`th leaves the property on its way: something takes over before it is done, or it is a leaving that
        is called off."""
        return k >= 0 and (self.reigns[k].b < self.reigns[k].whole or self.reigns[k].lead.stays and not self.reigns[k].lead.until)

    def _as_written(self, k, r) -> bool:
        p = r.lead
        return len(r.parts) == 1 and (r.a, r.b) == (p.first, p.last) and not (p.back or p.until or self._anew(k, p)) and not (
            p.change.finish is not None and p.stays or self._cut(k - 1) and (p.release or p.change.finish is not None))

    def _clip(self, k, r):
        """Writes the clip of one reign; gives its interval."""
        p, c = r.lead, self.compiler
        end = self._end(k) if p.back is None and p.change.finish is not None or p.until or p.back is not None else None
        during = self._spans(r, self._between)

        def fn(q, *cur):
            now, cur = p.progress(q, r.a, r.b), self._begun(r, self.left.get(k, cur))
            out = self._value(p, now, cur, r)
            if p.until and r.b == r.whole or p.back is None and p.change.finish is not None and not p.stays:
                over = X.lift(q if p.until else now) >= 1.
                out = [X.where(over, e, v) for e, v in zip(end, out, strict=True)]
            elif p.release and r.b > p.last:
                live = _components(self.node.base(self.prop))
                out = [X.where(X.lift(now) >= 1., e, v) for e, v in zip(live, out, strict=True)]
            for x in r.over:
                out = self._value(x, x.progress(q, r.a, r.b), out, r)
            return tuple(out)

        clip = c._exprs(self.node.progress(self.prop, fn, during=during, release=p.release, site=p.item.site))
        clip.expr  # traced at once, for a single frame too: what it reads of another moment is written after it (`held`)
        if r.over and not p.accent and not p.release and p.back is None and not p.until and all(x.accent for x in r.over):
            alone = [X.param(i + 1) for i in range(self.n)]
            for x in r.over:
                alone = self._value(x, x.progress(X.param(), r.a, r.b), alone, r)
            c.properties.over[id(clip)] = (clip, self.node), p.item, p.last, self._numbers_at(k + 1), lambda q, cur, its=tuple(map(X.lift, alone)): (
                X.substitute(its, {0: q, **{i + 1: b for i, b in enumerate(cur)}}))
        if p.release and self._cut(k):  # nothing holds what it has come to but this
            self.left[k + 1] = self._numbers_at(k + 1) or self._kept(fn, during, p.item.site)
        return during

    def _kept(self, fn, during, site) -> tuple:
        """What `fn` makes of the property over `during`, as one that starts at its end finds it."""
        out, found = [], [self.node.read(self.prop, i, captured=True) for i in range(self.n)]
        for i in range(0, self.n, 2):
            t = Tracker()
            t.site = site
            self.compiler._exprs(t.progress("value", lambda q, *_, i=i: (*map(X.lift, fn(q, *found)[i:i + 2]), 0.)[:2],
                                            during=during, site=site))
            self.compiler.moves.trackers.append(t)
            out += [t.read("value", j, captured=True) for j in range(2)]
        return tuple(out[:self.n])

    # -- what a part makes of it
    def _begun(self, r, cur) -> tuple:
        """What reign `r` goes on from where it finds `cur`."""
        for x in r.first:
            cur = self._value(x, 1., cur, r)
        return tuple(cur)

    def _value(self, p, progress, cur, r) -> list:
        """What `p` makes of the property at `progress` of its clip, where it finds it at `cur`."""
        if p.back is not None:
            lo, hi = p.window
            share = progress if (lo, hi) == (0., 1.) else X.clip((progress - lo) / max(hi - lo, 1e-9), 0., 1.)
            return [x + (e - x) * smooth(share) for x, e in zip(cur, self._end(self.places[id(p.back)] - 1), strict=True)]
        raw = self._from_found(p) if self._anew(self.places[id(p)], p) else p.raw
        stays = p.first == r.a and (p.last >= r.b or p.accent)

        def leaf(e):
            if e.op == X.Op.Param:
                return progress if e.index == 0 else cur[e.index - 1]
            if e.op == X.Op.Time and not stays or e.op == X.Op.Read and (
                    p.first != r.a if e.owner.captured else not stays):
                return self._over(p).read(e)
            return None

        return [fold(v) for v in X.replace_leaves(raw, leaf)]

    def _anew(self, k, p) -> bool:
        """Whether `p`, which has a start of its own, goes from what it finds instead: it takes over from what still
        runs, or holds its start before its turn comes, or it brings in what is still there."""
        return p.change is not None and (p.returns or p is self.reigns[k].lead and (
            self._cut(k - 1) or k > 0 and p.first < self.reigns[k].a)) and not p.starts

    def _from_found(self, p) -> list:
        """What `p` says, with what it finds in the place of its own start: as far along at each moment as it is. What it
        reads of the property is not what another on its way has made of it for the moment, but what that one leaves."""
        own = self._end(self.places[id(p)] - 1)
        raw = [fold(v) for v in X.replace_leaves(p.raw, lambda e: own[e.index - 1] if e.op == X.Op.Param and e.index else None)]

        def at(q):
            return [fold(v) for v in X.replace_leaves(raw, lambda e: q if e.op == X.Op.Param and e.index == 0 else None)]

        starts, ends = at(0.), at(1.)
        lo, hi = p.window
        share = smooth(X.clip((X.param() - lo) / max(hi - lo, 1e-9), 0., 1.))
        for a, b, v in zip(starts, ends, raw, strict=True):
            if not isinstance(a, X.Expr) and not isinstance(b, X.Expr) and abs(b - a) > 1e-9:
                share = (v - a) / (b - a)
                break
        out = []
        for i, (a, b, v) in enumerate(zip(starts, ends, raw, strict=True)):
            own = not isinstance(a, X.Expr) and not isinstance(b, X.Expr) and abs(b - a) > 1e-9
            found = X.param(i + 1)
            out.append(found + (b - found) * ((v - a) / (b - a) if own else share))
        return out

    def _over(self, p) -> _Held:
        if id(p) not in self.held:
            self.held[id(p)] = _Held(self.compiler, p.interval, p.item.site)
        return self.held[id(p)]

    # -- what it is at a moment
    def _end(self, k) -> tuple:
        """What the property is once the first `k + 1` have had it, each to its end: what one that takes the object away
        leaves it at."""
        todo = [k]
        while todo:
            before = self._goes_by(todo[-1])
            if before is not None and before not in self.ends:
                todo.append(before)
            else:
                self.ends[todo[-1]] = self._ended(todo[-1])
                todo.pop()
        return self.ends[k]

    def _goes_by(self, k) -> int | None:
        """The one before whose end says what the `k`th leaves."""
        p = self.reigns[k].lead if k >= 0 and k not in self.ends else None
        if p is None or p.release:
            return None
        if p.back is not None:
            return self.places[id(p.back)] - 1
        return k - 1 if p.accent or p.stays or p.change.finish is not None or self._anew(k, p) else None

    def _ended(self, k) -> tuple:
        if k in self.ends:
            return self.ends[k]
        if k < 0:
            return self._found(0)
        p = self.reigns[k].lead
        if p.release:
            return _components(self.node.base(self.prop))
        if p.accent or p.stays or p.back is not None:
            return self._end(self.places[id(p.back)] - 1) if p.back is not None else self._begun(self.reigns[k], self._end(
                k - 1))
        if p.change.finish is not None:
            return _tuple(p.change.finish(self._begun(self.reigns[k], self._end(k - 1))))
        out = tuple(X.param(i + 1) for i in range(self.n))
        for x in (p, *(x for x in self.reigns[k].over if x.adds)):
            out = [fold(v) for v in X.replace_leaves(x.raw, lambda e, cur=out: None if e.op != X.Op.Param else cur[
                e.index - 1] if e.index else 1.)]
        found = self._begun(self.reigns[k], self._end(k - 1) if self._anew(k, p) else self._found(k)) if any(
            isinstance(v, X.Expr) and v.has_param for v in out) else ()
        return tuple(fold(v) for v in X.replace_leaves(out, lambda e: found[e.index - 1] if e.op == X.Op.Param else
                                                      self._over(p).read(e) if e.op in (X.Op.Read, X.Op.Time) else None))

    def _found(self, k) -> tuple:
        """What the property is where the `k`th begins: a number where that is known, else a read of it there."""
        got = self._numbers_at(k)
        if got is not None:
            return got
        r = self.reigns[k]
        return tuple(self._over(r.lead).read(self.node.read(self.prop, i, captured=True)) for i in range(self.n))

    def _numbers_at(self, k) -> tuple | None:
        """What the property is where the `k`th begins, or once the last is over; None where that is no number."""
        first = k
        while first not in self.numbers and not self._over_and_done(first - 1):
            first -= 1
        for i in range(first, k + 1):
            if i not in self.numbers:
                self.numbers[i] = self._numbers_after(i - 1)
        return self.numbers[k]

    def number(self, frame) -> tuple | None:
        """What the property is as `frame` begins, before what starts there; None where that is no number."""
        k = sum(r.a < frame for r in self.reigns) - 1
        return self._numbers_at(k + 1) if k < 0 or frame >= self.reigns[k].b else self._numbers_after(k, frame)

    def _over_and_done(self, k) -> bool:
        """Whether what the `k`th leaves says itself what it is."""
        p = self.reigns[k].lead
        return not self._cut(k) and (p.release or p.until or p.change is not None and p.change.finish is not None)

    def _numbers_after(self, k, frame=None) -> tuple | None:
        """Those as the `k`th leaves it, or as `frame` begins, amid it."""
        if frame is None and self._over_and_done(k):
            return _floats(self._end(k))
        r, cur = self.reigns[k], self._numbers_at(k)
        frame = r.b if frame is None else frame
        if cur is None or self.alone < frame:
            return None
        cur = self._begun(r, cur)
        out = self._value(r.lead, _share(r.lead, frame), cur, r)
        for x in r.over:
            out = self._value(x, _share(x, frame), out, r)
        return _floats(out)

    # -- its interval
    def _spans(self, r, made):
        """The interval of a reign: its lead's, or one `made` of the frames that it has."""
        p = r.lead
        if (r.a, r.b) == (p.first, p.last):
            return p.interval
        iv = made(p, r.a, r.b)
        self.compiler.__dict__.setdefault("_span_frames", {})[id(iv)] = (r.a, r.b)
        return iv

    def _between(self, p, a: int, b: int):
        """An interval of the frames from `a` to `b`, which go by where `p` starts."""
        core = self.compiler.core
        iv = core.beat(0, min=0, max=T.Flicks(T.INT64_MAX), weight=0, label="until another takes over", site=p.item.site)
        for frame, edge in ((a, iv.start), (b, iv.end)):
            n = T.Flicks((frame - p.first) * core.frame)
            core.constrain(p.interval.start, edge, lo=n, hi=n, label="until another takes over", site=p.item.site)
        return iv

    def _never_shows(self, p, by) -> None:
        """Notes that `p` never shows, where what it goes to is not what `by` goes to."""
        if p.accent or p.change is None:
            return
        some = tuple(map(_Some(1), range(self.n)))
        mine, its = (None if x.change is None else _floats(_tuple(x.change.value(1., some))) for x in (p, by))
        if mine is None or its is None or _apart(np.array(mine), np.array(its)).any():
            node, prop = as_said(self.node, self.prop)
            self.compiler.properties.unseen.setdefault((id(p.by[0]), id(by.by[0])), (p.by[0], by.by[0], {}))[2].setdefault(prop, node)


class _Span:
    """In the place of an interval that is not yet written (`_Run.records`)."""

    def __init__(self, *_):
        pass


class _Stretch:
    """What `Compiler.written` names as the writer of a clip that another ends: in the animation's place, for as long as
    the clip lasts. `first` is the frame it starts on."""

    def __init__(self, compiler, item, interval, first):
        self.item, self.site, self.first = item, item.site, first
        compiler.places[id(self)] = compiler.places[id(item)]
        compiler.intervals[id(self)] = interval
        compiler.__dict__.setdefault("_stretches", []).append(self)


def _share(p, frame: int) -> float:
    return 1. if frame >= p.last else max(0., (frame - p.first) / (p.last - p.first))


def _tuple(v) -> tuple:
    return tuple(v) if isinstance(v, (tuple, list)) else (v,)


def _floats(values) -> tuple | None:
    values = [fold(v) for v in values]
    return None if any(isinstance(v, X.Expr) for v in values) else tuple(map(float, values))


def _said(c) -> list:
    """What the change `c` makes of the property, of its progress (parameter 0) and of what it finds (the rest), which is
    also what it reads of the property where it starts."""
    n = getattr(type(c.node), c.prop).components

    def leaf(e):
        r = e.owner if e.op == X.Op.Read else None
        own = r is not None and r.captured and r.node is c.node and _property(r) == c.prop
        return X.param(r.component + 1) if own else None

    return [fold(v) for v in X.replace_leaves([X.lift(v) for v in _tuple(c.value(X.param(), tuple(
        X.param(i + 1) for i in range(n))))], leaf)]


def _at(raw, p: float, cur) -> np.ndarray:
    """Numbers for what a change says (`_said`) at progress `p` where it finds `cur`."""
    some = _Some(3)
    return _numbers(raw, lambda e: some.leaf(e) if e.op != X.Op.Param else cur[e.index - 1] if e.index else p)


def _alike(raw, p: float) -> bool:
    """Whether at progress `p` it gives what it finds, whatever that is."""
    some = _Some(1)
    cur = [some(i) for i in range(len(raw))]
    return not _apart(_at(raw, p, cur), cur).any()


def _adds(c, raw) -> bool:
    """Whether the change `c`, which says `raw`, adds something to what it finds, whatever that is. A component that it
    writes as it always is (a plain value has no second one) says nothing."""
    base = [fold(v) for v in _components(c.node.base(c.prop))]
    away = np.array([[some(i) for i in range(len(base))] for some in (_Some(1), _Some(2))])
    ends = np.array([_at(raw, 1., cur) for cur in away])
    still = np.array([not isinstance(b, X.Expr) and all(ends[:, i] == b) for i, b in enumerate(base)])
    if still.all() or _apart(*(ends - away))[~still].any():
        return False
    away[:, still] = [b for b, s in zip(base, still) if s]
    return not _apart(_at(raw, c.window[0], away[0]), away[0]).any() and not any(
        _apart(*(_at(raw, p, cur) - cur for cur in away)).any() for p in (.2, .5, .7, 1.))


__all__ = ["Properties", "Returns", "TakenOverWarning"]

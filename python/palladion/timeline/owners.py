"""What Manim's owners hold over the timeline, and the refusal of a later use of one that
Manim's clean-up wrote into (C3 V3; owner V3).

After `ReplacementTransform(p, t)` Manim's clean-up (`Scene.replace`) writes `t` into the
first slot where the scene's search finds `p`, so a group `g = VGroup(p, r)` on the scene
holds `t` from then on: a later `FadeOut(g)` takes `t` off. Here a Python handle's
members are what was authored, always: `g` still holds `p`. A scene that names such an
owner after the replacement would draw a picture other than Manim's, so it is refused,
naming the replacement and the form that draws Manim's picture: the owner's members as
Manim holds them, written out (`VGroup(t, g[1])`).

**The table** (`table`, once per compile, and only where an item can write into a list,
`scenelist.may_replace`). The timeline as authored is played through the port of Manim's
scene lists (`scenelist.py`) from Manim's list as the scene's `add` and `remove` left it
(`Scene._manim_list`: Manim dissolves an owner the SDK keeps whole). `Owners` keeps, per timeline item (the compile's: a wrapper's stand-in), an
entry per member that Manim's replace has changed by the moment Manim begins the item:
in owner `g`, the member authored at slot `i`, source → target (`Owners.entries`; `at`
gathers them per owner, as `Held`). A later `Sequential` leaf, or a `Succession`'s later
member, reads after the clean-ups the tree orders before it; the members of one
animation group begin together, at the group's start; and a `Succession`'s members are
cleaned up only at its end, as Manim's are (`AnimationGroup.clean_up_from_scene`; its
`next_animation` only finishes a member). The same is kept before a clean-up of the
item that takes its subject off (a remover's, a replacement's, `FadeTransform`'s), which
a write earlier in the same play reaches. Only handles the author can name are owners
here (the groups Manim makes are not). Members are read as they stand without declaring
anything (`membership.members_now`), and no handle is changed. A write in another branch
of a `Parallel` that the tree does not order against an item is kept too
(`Owners.unordered`): which of the two comes first is the solve's.

**The refusal** (`refuse`) is the table's one consumer, asked once, at the start of the
compile: an item whose subject, an argument or any handle it names (`Item._handles`, and
what an animation group's own constructor names, `_operands`) reaches, through its
authored family at any depth, an owner whose members Manim had changed by its start is
refused, and so is one whose clean-up takes off such an owner (its subjects, not what it
only reads). A plain fade that also names what Manim's owner holds that was not authored
there (`FadeOut(g, t)`) takes off what Manim's does and is not refused (`_covered`). An
author's read through such an owner (`.live`, `at_start`, `.always`) is judged where the
scene holds the expression it gave (`_Holds`, `animate.traced`): in an item's values, at
that item's start; in a node's base, for the whole scene, or until a remover takes that
node off (`_Holds.removed_by`: a whole-scene read's remedy swaps in a copy that reads
Manim's members from the replacement on). A read the scene does not hold (made and dropped, or another
scene's) is never its. An owner Manim did not write into is never refused, nor one whose
members a later replacement put back as authored. Where the model stops early (Manim
raises, or a play reaches what the model does not port) the items after it are not
judged. `OrderRefused` from the model is the compile's refusal, unchanged.

Names in a message are what the author can write, read from the source lines of the
timeline's items (`_Names`): the text an item's call gave the handle (`t` from
`ReplacementTransform(a, t)`, `g` from `FadeOut(Group(a, g))`) where it still names it at
the remedy's line (bound once, in one scope: `_stable`), else the replacement's
`rt.target_mobject`; an authored member as its owner's text indexed (`g[1]`, counting an
owner that draws itself first); otherwise the remedy asks for a name. A remedy writes
every owner Manim changed in what the item names; where one draws itself beside its
members no group stands for it, and a fade names the targets beside it instead.
"""

from __future__ import annotations

import ast
import bisect
import inspect
import linecache
from dataclasses import dataclass

from . import scenelist as SL


class OwnerRefused(ValueError):
    """A later use of an owner Manim's clean-up wrote into. `item` is the refused item
    (None for a live read), `site` its line, `named` the text the author gave the handle
    that reaches the owner (None where not found), `replacement` the text to write in its
    place, `rewritten` the item's call (or the live read's line) with it in place (None
    where the source is not at hand), `owner` the owner, `members` Manim's members of it."""

    def __init__(self, message: str, *, item, site, owner, members, named=None, replacement=None, rewritten=None,
                 swap=None):
        super().__init__(message)
        self.item, self.site, self.owner, self.members = item, site, owner, tuple(members)
        self.named, self.replacement, self.rewritten = named, replacement, rewritten
        self.swap = swap  # a read for the whole scene: the play that swaps `rewritten`'s copy in


@dataclass(frozen=True, eq=False)
class Edge:
    """One edit of Manim's `Scene.replace` of `owner`'s members: `target` took `source`'s
    place at `index` of the members as they then stood, or (`index` None) `target` was
    taken out of them, which Manim's replace does to each list it searches. `item` is the
    replacing SDK item, `event` the index of its event in the order the model applied."""

    owner: object
    index: int | None
    source: object
    target: object
    item: object
    event: int


@dataclass(frozen=True, eq=False)
class Entry:
    """One entry of the table: in `owner`, the member authored at `slot` (`source`) is
    `target` in Manim (None: taken out), after `edges`, its edits in order."""

    owner: object
    slot: int
    source: object
    target: object | None
    edges: tuple


@dataclass(frozen=True, eq=False)
class Held:
    """What `owner` holds in Manim at a point of the timeline: `members`, after `edges`
    (every edit of it so far, in order); `authored` is what the handle holds."""

    owner: object
    members: tuple
    authored: tuple
    edges: tuple
    slots: tuple = ()  # (authored slot, member) of each member as Manim holds it

    @property
    def changed(self) -> bool:
        return len(self.members) != len(self.authored) or any(a is not b for a, b in zip(self.members, self.authored))


def _members_now(h) -> tuple:
    if isinstance(h, SL.Made):
        return h.members
    from palladion.mobject.membership import members_now

    return tuple(members_now(h))


def _is_owner(x) -> bool:
    return x is not None and not isinstance(x, (str, SL.Made))


class Owners:
    """The per-item table (the module's docstring): its entries are per member
    (`entries`: in owner `g`, the member authored at slot `i`, source → target), and
    `at` gathers them per owner. Each edited owner keeps its versions, one per edit, so
    an item's point reads each owner it reaches by a search, not by replaying the edits."""

    def __init__(self, scene_list: SL.SceneList | None = None, marks: dict | None = None,
                 stopped: Exception | None = None):
        self.scene_list, self.marks, self.stopped = scene_list, marks or {}, stopped
        self.edges: list[Edge] = []
        # id(owner) -> ([edge count after each version], [(Held, {slot: Entry})]), in order
        self._versions: dict[int, tuple[list, list]] = {}
        self._upto = [0]  # writes -> the edges they made
        if scene_list is None:
            return
        for w, ev in zip(scene_list.writes, scene_list.write_events, strict=True):
            item = getattr(w.animation, "item", None)
            for x in w.removed_from:
                if _is_owner(x):
                    self._edit(Edge(x, None, w.source, w.target, item, ev))
            if _is_owner(w.owner):
                self._edit(Edge(w.owner, w.index, w.source, w.target, item, ev))
            self._upto.append(len(self.edges))
        order = scene_list.applied
        self._concurrent = order is not None and order.concurrent

    def _edit(self, e: Edge) -> None:
        self.edges.append(e)
        counts, versions = self._versions.setdefault(id(e.owner), ([], []))
        authored = self._authored(e.owner)
        if versions:
            held, entries = versions[-1]
            cur = list(held.slots)
        else:
            cur, entries = list(enumerate(authored)), {}
        if e.index is None:
            k = next(k for k, (_, m) in enumerate(cur) if m is e.target)
            slot = cur.pop(k)[0]
        else:
            slot = cur[e.index][0]
            cur[e.index] = (slot, e.target)
        entries = dict(entries)
        now = dict(cur)
        before = entries.get(slot)
        edits = (*(before.edges if before is not None else ()), e)
        if now.get(slot) is authored[slot]:
            entries.pop(slot, None)
        else:
            entries[slot] = Entry(e.owner, slot, authored[slot], now.get(slot), edits)
        held = Held(e.owner, tuple(m for _, m in cur), authored,
                    (*(versions[-1][0].edges if versions else ()), e), tuple(cur))
        counts.append(len(self.edges))
        versions.append((held, entries))

    def __bool__(self) -> bool:
        """Whether Manim's replace edits any owner the author can name."""
        return bool(self.edges)

    def _authored(self, owner) -> tuple:
        got = self.scene_list._authored.get(id(owner))
        return tuple(got) if got is not None else _members_now(owner)

    def _version(self, key: int, n: int):
        """`(Held, entries)` of the owner `key` after the first `n` writes, else None."""
        got = self._versions.get(key)
        if got is None:
            return None
        k = bisect.bisect_right(got[0], self._upto[n]) - 1
        return got[1][k] if k >= 0 else None

    def _mark(self, item, kind: str):
        return self.marks.get((id(item), kind)) if self else None

    def held(self, item, owner, kind: str = "start") -> Held | None:
        """What Manim's `owner` holds at `item`'s start (or clean-up), where Manim's replace
        has edited it by then, else None."""
        mark = self._mark(item, kind)
        got = self._version(id(owner), mark[0]) if mark is not None else None
        return got[0] if got is not None else None

    def shown_until(self, item, owner) -> Held | None:
        """What `owner` holds on the last frame before zero-length `item` starts: as at its
        start, but for the clean-up of the play that ends just as it starts (in a
        Sequential, the event right before its begin), whose frames come before it."""
        mark = self._mark(item, "start")
        if mark is None:
            return None
        n, ev = mark
        events = self.scene_list.write_events
        while n > 0 and events[n - 1] == ev - 1:
            n -= 1
        got = self._version(id(owner), n)
        return got[0] if got is not None else None

    def entries(self, item, kind: str = "start") -> dict:
        """The table's entries for `item`: every member of an owner that Manim's replace
        has changed by the moment Manim begins `item` (`kind` "start"), or by a clean-up of
        it that takes its subject off ("cleanup"), by `(id(owner), slot)`. Empty where none
        has changed or the model did not reach `item`."""
        mark = self._mark(item, kind)
        out: dict = {}
        if mark is None:
            return out
        for key in self._versions:
            got = self._version(key, mark[0])
            if got is not None:
                out.update(((key, slot), e) for slot, e in got[1].items())
        return out

    def at(self, item, kind: str = "start") -> dict | None:
        """The same gathered per owner, by its id (`Held`: what Manim's owner holds then);
        None where the model has no such point of `item` (no clean-up that takes it off)."""
        mark = self._mark(item, kind)
        if mark is None:
            return {} if kind == "start" else None
        out = {}
        for key in self._versions:
            got = self._version(key, mark[0])
            if got is not None:
                out[key] = got[0]
        return out

    def unordered(self, item, owner, kind: str = "start") -> Edge | None:
        """An edit of `owner` whose order against `item`'s start (or clean-up) the tree
        leaves to the solve (in another branch of a `Parallel`, neither before nor after
        it), else None."""
        mark = self._mark(item, kind)
        got = self._versions.get(id(owner))
        if mark is None or got is None or not self._concurrent:
            return None
        order, i = self.scene_list.applied, mark[1]
        tied = order.anc[i] | order.desc[i]
        return next((e for e in got[1][-1][0].edges if e.event != i and not tied >> e.event & 1), None)

    def after(self, edge: Edge, owner) -> Held | None:
        """What `owner` holds just after the play of `edge` cleans up (its writes, none
        after them): where a Sequential that orders a use after that play has it."""
        got = self._versions.get(id(owner))
        out = None
        for held, _ in got[1] if got is not None else ():
            if held.edges[-1].event > edge.event:
                break
            out = held
        return out

    def final(self) -> dict:
        """What every edited owner holds at the timeline's end, by its id."""
        return {key: v[1][-1][0] for key, v in self._versions.items()}

    def changed_ever(self) -> dict:
        """Every owner whose members Manim's replace changed at some point, by id: its
        state after the last edit that left it changed."""
        out: dict = {}
        for key, (_, versions) in self._versions.items():
            last = next((h for h, _ in reversed(versions) if h.changed), None)
            if last is not None:
                out[key] = last
        return out


def table(compiler) -> Owners:
    """The compile's per-item table: the timeline as authored played through Manim's scene
    lists, from the scene's lists as `Scene.add` left them. `OrderRefused` raises; where
    Manim raises or the model meets what it does not port, the table stops there."""
    scene = compiler.s
    root = compiler.root_item
    if root is None or not any(SL.may_replace(it) for it in compiler.items):  # nothing writes into a list
        return Owners()
    plays = SL.from_timeline(root)
    if plays is None:
        return Owners()
    sl = SL.SceneList(list(scene._manim_list), list(scene._foreground), members=_members_now)
    marks: dict = {}
    stopped = None
    try:
        SL.run(sl, plays, fps=float(scene.frame_rate), marks=marks)
    except (SL.ManimRaises, SL.Unmodelled) as e:
        stopped = e
    return Owners(sl, marks, stopped)


# -- the refusal ---------------------------------------------------------------------------
def refuse(compiler) -> None:
    """The refusal (the module's docstring), raising `OwnerRefused` at the first item, in
    authored order, that uses an owner Manim wrote into, then at a live read of one."""
    owners: Owners = compiler.owners
    if not owners:
        return
    from .composition import AnimationGroup

    edited = set(owners._versions)
    names = None
    for item in compiler.items:
        named = _named(item, AnimationGroup)
        if not named:
            continue
        for kind in ("start", "cleanup"):
            if owners._mark(item, kind) is None:
                continue
            # what a clean-up takes off is its subjects; what the item only reads (a fade's
            # `target_position`) it reads at its start
            operands = named if kind == "start" else [(h, r) for h, r in named if r != "its argument"]
            if not operands:
                continue

            def hits(h, kind=kind):
                if id(h) not in edited:
                    return False
                if owners.unordered(item, h, kind) is not None:
                    return True
                held = owners.held(item, h, kind)
                return held is not None and held.changed and not _covered(item, operands, h, held)

            hit = _reach(operands, hits)
            if hit is None:
                continue
            names = names or _Names(compiler)
            root, role, path, owner = hit = names.rebase(item, hit)
            loose = owners.unordered(item, owner, kind)
            if loose is not None:
                raise _unordered(names, item, root, role, path, owner, loose,
                                 lambda h: owners.after(loose, h) if h is owner else owners.held(item, h, kind))
            held, before = owners.held(item, owner, kind), owners.held(item, owner)
            held_of = lambda h, kind=kind: owners.held(item, h, kind)  # noqa: E731
            if kind == "cleanup" and not (before is not None and before.changed):
                raise _in_play(names, item, root, role, path, held, before, held_of)
            raise _later(names, item, root, role, path, held, held_of)
    ever = owners.changed_ever()
    if not ever:
        return
    holds = _Holds(compiler)
    for item in compiler.items:  # a read an item's values hold: read while it plays, judged at its start
        for handle, site, what, role in holds.item_reads(item):
            _judge_at(compiler, owners, edited, item, handle, site, what, role, None)
    for handle, site, what, role, holder in holds.scene_reads():  # a node's base: read for the whole scene
        until = holds.removed_by(holder)  # ... until what holds it is taken off
        if until is not None:
            at_once = getattr(until, "length", None) == ("fixed", 0.0)  # its last frame is the one before
            kind = "start" if at_once or owners._mark(until, "cleanup") is None else "cleanup"
            _judge_at(compiler, owners, edited, until, handle, site, what, role, holder, kind, at_once)
            continue
        hit = _reach([(handle, role)], lambda h: id(h) in ever)
        if hit is not None:
            raise _live(_Names(compiler), handle, site, what, hit, ever[id(hit[3])], holder=holder, owners=owners)


def _judge_at(compiler, owners: Owners, edited: set, item, handle, site, what, role, holder,
              kind: str = "start", at_once: bool = False) -> None:
    """Refuses a read through an owner whose members Manim had changed by `item`'s start
    (or its clean-up; or, `at_once`, by the last frame before it starts), or changes in
    a branch the tree does not order against it."""
    if owners._mark(item, kind) is None:
        return

    def changed(h):
        if id(h) not in edited:
            return False
        held = owners.shown_until(item, h) if at_once else owners.held(item, h, kind)
        return (held is not None and held.changed) or owners.unordered(item, h, kind) is not None

    hit = _reach([(handle, role)], changed)
    if hit is None:
        return
    owner = hit[3]
    loose = owners.unordered(item, owner, kind)
    held = (owners.shown_until(item, owner) if at_once else owners.held(item, owner, kind)) if loose is None \
        else owners.after(loose, owner)
    raise _live(_Names(compiler), handle, site, what, hit, held, item=item, loose=loose,
                holder=holder, owners=owners)


class _Holds:
    """The author's reads (`animate.traced`) that the compiling scene holds (`refuse`): in
    an item's values (`.animate`'s recorded calls, an animation's arguments), read while
    it plays; and in the expressions the nodes of its trees state (`Compiler.outside`),
    read for the whole scene, with the `.always` methods whose subject is on it. A read is
    found by the expression it gave, so one the scene does not hold (made and dropped, or
    another scene's) is never this scene's."""

    def __init__(self, compiler):
        from palladion.mobject.membership import reachable

        trees = getattr(compiler, "trees", None)
        if trees is None:
            compiler.outside()
            trees = compiler.trees
        self.c, self.trees = compiler, trees
        self.by_node = {id(h.node): h for h in reversed(reachable(list(compiler.s._handles) + [
            m for it in compiler.items for m in it._handles()])) if getattr(h, "node", None) is not None}

    def item_reads(self, item) -> list:
        """The reads `item`'s values hold, the one written nearest its line first (two
        items written alike hold one expression)."""
        exprs: list = []
        _exprs_in(list(vars(item).values()), exprs)
        site = item.site
        return sorted((r for r, _ in _traced_in(exprs, set())),
                      key=lambda r: (r[1][0] != site[0], abs(r[1][1] - site[1])))

    def scene_reads(self) -> list:
        """`(handle, site, what, role, holder)`: each read a node's stated expressions hold
        (`holder` the handle of that node), then each `.always` method's subject on the scene."""
        from palladion.expr import Expr
        from palladion.mobject.animate import subject_reads

        from .presence import _stated_exprs, _subtree

        out, seen, nodes = [], set(), set()
        for tree in self.trees:
            for n in _subtree(tree):
                nodes.add(id(n))
                exprs = list(_stated_exprs(n))
                for c in n.clips():
                    for v in (c.start, c.end, c.expr, c.rate, c.spring):
                        exprs.extend(x for x in (v if isinstance(v, tuple) else (v,)) if isinstance(x, Expr))
                out.extend((*r, self.by_node.get(id(n))) for r, _ in _traced_in(exprs, seen)
                           if r[2][0] != "at_start")  # a captured read outside a clip is refused elsewhere
        for subject, site, what, role in subject_reads():
            if not nodes.isdisjoint(_family_nodes(subject)):
                out.append((subject, site, what, role, subject))
        return out

    def removed_by(self, holder):
        """The first item that takes `holder` off (a remover whose subjects hold it): a
        base's read is shown until its clean-up. None where nothing does."""
        from .composition import AnimationGroup

        if holder is None:
            return None
        best, owners = None, self.c.owners
        for item in self.c.items:
            if not getattr(item, "remover", False):
                continue
            if not any(r != "its argument" and _reaches(h, lambda x: x is holder)
                       for h, r in _named(item, AnimationGroup)):
                continue
            mark = owners._mark(item, "start")
            if mark is not None and (best is None or mark < best[0]):
                best = (mark, item)
        return best[1] if best is not None else None


def _family_nodes(h) -> set:
    """The ids of the nodes of `h`'s authored family, and of what they draw."""
    from .presence import _subtree

    got, stack, seen = set(), [h], set()
    while stack:
        x = stack.pop()
        if id(x) in seen:
            continue
        seen.add(id(x))
        n = getattr(x, "node", None)
        if n is not None:
            got.update(id(m) for m in _subtree(n))
        stack.extend(_members_now(x))
    return got


def _traced_in(exprs, seen: set) -> list:
    """`((handle, site, what, role), expression)` of each author's read among `exprs` and
    what they hold, each expression walked once. A bare read of a node is the read of the
    handle that node is (a group of one member reads that member's node: not the group)."""
    from palladion.ir.schema_fb import ExprOp
    from palladion.mobject.animate import traced

    out, keys, stack = [], set(), list(exprs)
    while stack:
        e = stack.pop()
        if id(e) in seen:
            continue
        seen.add(id(e))
        for r in traced(e):
            if e.op == ExprOp.Read and getattr(r[0], "node", None) is not e.owner.node:
                continue
            key = (id(r[0]), r[1], r[2])
            if key not in keys:
                keys.add(key)
                out.append((r, e))
        stack.extend(e.args)
    return out


def _exprs_in(value, out: list, depth: int = 0) -> None:
    """The expressions in `value`, through lists, tuples, sets, dicts and arrays of objects
    (an item's values: its arguments, `.animate`'s recorded calls)."""
    import numpy as np

    from palladion.expr import Expr

    if isinstance(value, Expr):
        out.append(value)
        return
    if depth > 6:
        return
    if isinstance(value, np.ndarray):
        if value.dtype == object:
            for v in value.ravel():
                _exprs_in(v, out, depth + 1)
    elif isinstance(value, (list, tuple, set, frozenset)):
        for v in value:
            _exprs_in(v, out, depth + 1)
    elif isinstance(value, dict):
        for v in value.values():
            _exprs_in(v, out, depth + 1)


def _real(h):
    """A view's handle (`.animate`'s, `.live`'s), else `h`."""
    return h.__dict__.get("_real", h)


def _covered(item, operands, owner, held: Held) -> bool:
    """A plain fade that names, beside `owner`, every member Manim's `owner` holds that was
    not authored there (`FadeOut(g, t)`): it takes off what Manim's does, the members
    replaced being off already. Not where an edit took a member out (Manim's `owner` no
    longer holds what the fade takes off with it)."""
    if not _plain_fade(item) or any(e.index is None for e in held.edges):
        return False
    added = [m for m in held.members if not any(m is a for a in held.authored)]
    reach, stack = set(), [h for h, _ in operands]
    while stack:
        x = stack.pop()
        if x is owner or id(x) in reach:
            continue
        reach.add(id(x))
        stack.extend(_members_now(x))
    return all(id(m) in reach for m in added)


def _named(item, group_cls) -> list:
    """`(handle, role)` of each handle `item` names: its subjects, then its arguments; a
    lagged group's only the group given to it (its members are items of their own)."""
    from palladion.mobject.handle import Mobject

    if isinstance(item, group_cls):
        g = getattr(item, "group", None)
        out = [(_real(g), "its group")] if isinstance(g, Mobject) else []
        return out + [(h, "its subject") for h in _operands(item) if all(h is not x for x, _ in out)]
    out, seen = [], set()
    subjects = {id(_real(m)) for m in getattr(item, "mobjects", ()) if isinstance(m, Mobject)}
    for h in item._handles():
        if not isinstance(h, Mobject):
            continue
        h = _real(h)
        if id(h) not in seen:
            seen.add(id(h))
            out.append((h, "its subject" if id(h) in subjects else "its argument"))
    return out


def _operands(item) -> list:
    """The handles an animation group's own constructor names beside its members' (the
    object a `Flash` or `Circumscribe` plays on, what a `LaggedStartMap` maps over): its
    members name theirs as items of their own."""
    from palladion.mobject.handle import Mobject

    inner = {id(_real(m)) for a in getattr(item, "animations", ()) for m in a._handles() if isinstance(m, Mobject)}
    group = getattr(item, "group", None)
    out = [_real(m) for m in item._handles() if isinstance(m, Mobject) and id(_real(m)) not in inner
           and m is not group]
    out += [_real(m) for m in getattr(item, "_authored_args", {}).values() if isinstance(m, Mobject)]
    seen: set = set()
    return [h for h in out if not (id(h) in seen or seen.add(id(h)))]


def _reach(named, hits):
    """The first of `named`'s handles whose authored family reaches a handle `hits`
    answers, depth first: `(root, role, path of member indices, that handle)`, else None."""
    for root, role in named:
        stack, seen = [(root, ())], set()
        while stack:
            h, path = stack.pop()
            if hits(h):
                return root, role, path, h
            if id(h) in seen:
                continue
            seen.add(id(h))
            members = _members_now(h)
            stack.extend((m, (*path, i)) for i, m in reversed(list(enumerate(members))))
    return None


# -- messages ------------------------------------------------------------------------------
def _site(x) -> str:
    site = x if isinstance(x, tuple) else getattr(x, "site", None)
    return f"{site[0]}:{site[1]}" if site is not None and site[1] > 0 else "an unknown line"


def _cls(item) -> str:
    return type(item).__name__ if not hasattr(item, "_calls") else "`.animate`"


def _what_edges(names: _Names, owner, edges, owner_text: str) -> str:
    """The edits of `owner`, in words: runs of writes into one slot as a chain."""
    parts, k = [], 0
    edges = list(edges)
    while k < len(edges):
        e = edges[k]
        if e.index is None:
            parts.append(f"the {_cls(e.item)} at {_site(e.item)} took `{names.of(e.target)}` out of it "
                         "(Manim's `Scene.replace` takes its target out of each list it searches)")
            k += 1
            continue
        run = [e]
        while k + len(run) < len(edges) and edges[k + len(run)].index == e.index \
                and edges[k + len(run)].source is run[-1].target:
            run.append(edges[k + len(run)])
        k += len(run)
        if len(run) == 1:
            parts.append(f"the {_cls(e.item)} at {_site(e.item)} wrote `{names.of(e.target)}` into its slot "
                         f"{e.index}, where `{names.source_text(owner, e.source, owner_text)}` was")
        else:
            first = names.source_text(owner, run[0].source, owner_text)
            chain = " → ".join([f"`{first}`"] + [f"`{names.of(x.target)}`" for x in run])
            sites = ", ".join(_site(x.item) for x in run)
            parts.append(f"the replacements at {sites} wrote into its slot {e.index} in turn: {chain}")
    return "; ".join(parts)


def _lead(names: _Names, item, root, role, path, named_text: str) -> str:
    """"FadeOut at f:L names its subject `g`," (with which member of it is the owner)."""
    head = f"{_cls(item)} at {_site(item)} names {role} `{named_text}`"
    if not path:
        return head + ","
    inner = names.path_text(root, named_text, path)
    owner_text = names.owner_text(root, named_text, path)
    return head + (f", whose member `{inner}` is `{owner_text}`," if owner_text != inner else
                   f", through its member `{inner}`,")


def _form(rewritten, replacement, named_text) -> str:
    return f"`{rewritten}`" if rewritten else f"`{replacement}` in place of `{named_text}`"


def _later(names: _Names, item, root, role, path, held: Held, held_of) -> OwnerRefused:
    named_text, replacement, rewritten = names.remedy(item, root, held_of)
    owner_text = names.owner_text(root, named_text, path)
    msg = (f"{_lead(names, item, root, role, path, named_text)} a {type(held.owner).__name__} whose members Manim's "
           f"clean-up changed before it starts: {_what_edges(names, held.owner, held.edges, owner_text)}. From there Manim's "
           f"`{owner_text}` holds {names.listing(held.owner, held.members, owner_text)}, while here it holds what "
           f"was authored (a handle's members never change), so this {_cls(item)} would draw a picture other than "
           f"Manim's. {_remedy_text(names, item, rewritten, replacement, named_text, 'Name its members as they are')}")
    return OwnerRefused(msg, item=item, site=item.site, owner=held.owner, members=held.members, named=named_text,
                        replacement=replacement, rewritten=rewritten)


def _in_play(names: _Names, item, root, role, path, held: Held, before: Held | None, held_of) -> OwnerRefused:
    named_text, replacement, rewritten = names.remedy(item, root, held_of)
    owner_text = names.owner_text(root, named_text, path)
    done = len(before.edges) if before is not None else 0
    msg = (f"{_lead(names, item, root, role, path, named_text)} which its clean-up takes off at the end of its "
           f"play; before that clean-up, in the same play, {_what_edges(names, held.owner, held.edges[done:], owner_text)}. "
           f"So Manim's clean-up takes off what `{owner_text}` holds by then, "
           f"{names.listing(held.owner, held.members, owner_text)}, while here it takes off what was authored. "
           f"Play it after that replacement, in a Sequential. "
           f"{_remedy_text(names, item, rewritten, replacement, named_text, 'Name its members as they are')}")
    return OwnerRefused(msg, item=item, site=item.site, owner=held.owner, members=held.members, named=named_text,
                        replacement=replacement, rewritten=rewritten)


def _unordered(names: _Names, item, root, role, path, owner, edge: Edge, held_of) -> OwnerRefused:
    named_text, replacement, rewritten = names.remedy(item, root, held_of)
    owner_text = names.owner_text(root, named_text, path)
    after = held_of(owner)
    members = after.members if after is not None else ()
    msg = (f"{_lead(names, item, root, role, path, named_text)} whose members Manim's clean-up of the "
           f"{_cls(edge.item)} at {_site(edge.item)} changes, in another branch of a Parallel: the tree leaves "
           f"their order to the solve, and Manim's `{owner_text}` holds other members after that replacement than "
           f"before it. Order the two with a Sequential, and after the replacement (where Manim's `{owner_text}` "
           f"holds {names.listing(owner, members, owner_text)}) "
           + _remedy_text(names, item, rewritten, replacement, named_text, "name its members as they are"))
    return OwnerRefused(msg, item=item, site=item.site, owner=owner, members=members, named=named_text,
                        replacement=replacement, rewritten=rewritten)


def _remedy_text(names: _Names, item, rewritten, replacement, named_text, lead: str) -> str:
    """The remedy, as the message words it."""
    if replacement is None:  # an owner that draws itself, in what a fade of it and its targets does not write
        return (f"No group of members stands for `{named_text}` here, as it draws itself beside its members: "
                f"write its own drawing as a member of a group (`VGroup(Square(), p, r)` in place of "
                f"`Square().add(p, r)`), so that its members as Manim holds them can be named")
    if "<" in replacement:
        return (f"{lead}: write `{replacement}` in place of `{named_text}`, binding each target named `<...>` to a "
                "name at its replacement and writing that name")
    if rewritten is not None and names.drawn:
        return f"Fade the targets with it, as Manim's `{named_text}` holds them: write `{rewritten}`"
    return f"{lead}: write {_form(rewritten, replacement, named_text)}"


def _said(what) -> str:
    kind, name, index = what
    if kind == "live":
        return "`.live`"
    if kind == "at_start":
        return "`at_start`, read as the item starts"
    which = "its subject" if index is None else f"its argument `{index}`" if isinstance(index, str) else \
        f"its argument {index}"
    return f"`.always.{name}`, {which}"


def _live(names: _Names, handle, site, what, hit, held: Held | None, item=None, loose: Edge | None = None,
          holder=None, owners: Owners | None = None) -> OwnerRefused:
    """A read through an owner Manim's clean-ups change: one an item holds, read while it
    plays (`item`), which starts after the change or is not ordered against it (`loose`);
    or one a node's base holds (`holder` its handle), read for the whole scene, or until
    the `.animate` that places it (`item`)."""
    root, role, path, owner = hit
    node, text, _ = _live_node(site, what)
    named_text = ast.get_source_segment(text, node) if node is not None else names.of(handle)
    owner_text = names.owner_text(root, named_text, path)
    inner = names.path_text(root, named_text, path)
    which = "" if not path else f", whose member `{inner}` is `{owner_text}`," if owner_text != inner else \
        f", through its member `{inner}`,"
    head = f"`{named_text}`{which} is read {'live ' if what[0] != 'at_start' else ''}at {_site(site)} ({_said(what)})"
    if holder is not None:  # Manim's reads change mid-read: follow until the replacement, then place it there
        first = held.edges[0] if held is not None and held.edges else (loose if loose is not None else None)
        after = owners.after(first, owner) if first is not None else held
        names.use, names.drawn = site, False
        replacement = names.rewrite(root, named_text, node, text if node is not None else None,
                                    lambda h: owners.after(first, h) if first is not None else None)
        swap = _swap(site, what, node, replacement) if node is not None and _writes(names, replacement) else None
        edge_text = names.call_text(first.item) if first is not None else None
        at = f"the {_cls(first.item)} at {_site(first.item)}" if first is not None else "the replacement"
        span = (f"until the {_cls(item)} at {_site(item)} takes it off, which ends after" if item is not None and
                loose is None else "for the whole scene, while")
        msg = (f"{head}, which holds {span} Manim's clean-ups change what `{owner_text}` holds: "
               f"{_what_edges(names, owner, (held or after).edges, owner_text)}. Manim's reads of `{owner_text}` "
               f"follow what was authored until {at} and {names.listing(owner, after.members, owner_text)} from "
               f"there, and no one read follows both.")
        if swap is not None:
            setup, change = swap
            msg += (f" Keep this read until {at} ends, and read Manim's members from then on with a copy that takes "
                    f"its place: write `{setup}` before the timeline, and play `{change}` right after {at}, in a "
                    f"Sequential with it" + (f" (`Sequential({edge_text}, {change})`)" if edge_text else ""))
            return OwnerRefused(msg, item=item, site=site, owner=owner, members=after.members, named=named_text,
                                replacement=replacement, rewritten=setup, swap=change)
        rewritten = names.live_rewritten(site, what, replacement) if node is not None else None
        if not _writes(names, replacement):
            return OwnerRefused(msg + " " + _remedy_text(names, item, None, None if names.drawn else replacement,
                                                         named_text, "Read its members as they are"),
                                item=item, site=site, owner=owner, members=after.members, named=named_text)
        msg += (" Read its members as they are after it, which is Manim's picture from there (before it, this "
                f"follows them where Manim's follows what was authored): write "
                f"{_live_form(what, rewritten, replacement, named_text)}")
        return OwnerRefused(msg, item=item, site=site, owner=owner, members=after.members, named=named_text,
                            replacement=replacement, rewritten=rewritten)
    members = held.members if held is not None else ()
    replacement = rewritten = None
    if held is not None:
        names.use, names.drawn = site, False
        replacement = names.rewrite(root, named_text, node, text if node is not None else None,
                                    lambda h: owners.after(loose, h) if loose is not None else owners.held(item, h))
        rewritten = names.live_rewritten(site, what, replacement) if _writes(names, replacement) else None
    write = "" if held is None else _live_form(what, rewritten, replacement, named_text) if rewritten or \
        not names.drawn else _remedy_text(names, item, None, None, named_text, "")
    if loose is not None:
        msg = (f"{head}, in the {_cls(item)} at {_site(item)}, whose order against Manim's clean-up of the "
               f"{_cls(loose.item)} at {_site(loose.item)}, in another branch of a Parallel, the tree leaves to the "
               f"solve, and Manim's reads of `{owner_text}` follow other members after that replacement than before "
               f"it. Order the two with a Sequential, and after the replacement read its members as they are"
               + (f": write {write}" if held is not None else ""))
    else:
        msg = (f"{head}, in the {_cls(item)} at {_site(item)}, which starts after Manim's clean-ups changed what "
               f"`{owner_text}` holds: {_what_edges(names, owner, held.edges, owner_text)}. From there Manim's reads "
               f"of `{owner_text}` follow {names.listing(owner, members, owner_text)}, while this read follows what "
               f"was authored. Read its members as they are: write {write}")
    return OwnerRefused(msg, item=item, site=site, owner=owner, members=members, named=named_text,
                        replacement=replacement, rewritten=rewritten)


def _writes(names: _Names, replacement: str) -> bool:
    """Whether `replacement` can be written as it is: no owner in it draws itself, and
    every name in it is the author's."""
    return not names.drawn and "<" not in replacement


def _live_form(what, rewritten, replacement, named_text) -> str:
    if what[0] in ("live", "at_start") and rewritten:
        return f"`{rewritten}` in place of `{named_text}{'.live' if what[0] == 'live' else ''}`"
    return _form(rewritten, replacement, named_text)


def _swap(site, what, node, replacement: str) -> tuple | None:
    """For a base read (`d.always.next_to(g, UP)`, `d.move_to(g.live.get_center())`): the
    statements that make a copy of its subject reading `replacement` in its place, and the
    play that swaps the copy in at once; None where the statement is not one call of a
    method of a handle bound to a name, or the read is its subject's own."""
    text, tree = _source(site[0])
    if tree is None:
        return None
    if what[0] == "always":
        call = next((n for n in ast.walk(tree) if isinstance(n, ast.Call) and isinstance(n.func, ast.Attribute)
                     and isinstance(n.func.value, ast.Attribute) and n.func.value.attr == "always"
                     and n.func.attr == what[1] and n.lineno <= site[1] <= (n.end_lineno or n.lineno)
                     and any(x is node for x in ast.walk(n))), None)
        subject = call.func.value.value if call is not None else None
    else:
        call = _enclosing(tree, site[1], node)
        subject = call.func.value if isinstance(call, ast.Call) and isinstance(call.func, ast.Attribute) else None
    if not isinstance(subject, ast.Name) or subject is node:
        return None
    body = _replaced(text, call, node, replacement)
    if not body.startswith(subject.id + "."):
        return None
    copy = f"{subject.id}_after"
    return (f"{copy} = {subject.id}.copy(); {copy}{body[len(subject.id):]}",
            f"Parallel(FadeOut({subject.id}, run_time=0), Add({copy}))")


# -- names the author can write -----------------------------------------------------------
_SOURCES: dict[str, tuple] = {}  # file -> (text, tree or None)


def _source(file: str):
    lines = linecache.getlines(file)
    text = "".join(lines)
    got = _SOURCES.get(file)
    if got is None or got[0] != text:
        try:
            tree = ast.parse(text) if text else None
        except SyntaxError:
            tree = None
        got = _SOURCES[file] = (text, tree)
    return got


def _terminal(func) -> str | None:
    if isinstance(func, ast.Name):
        return func.id
    if isinstance(func, ast.Attribute):
        return func.attr
    return None


_GROUPS = ("Group", "VGroup")


def _writable(node) -> bool:
    """Whether the text of `node` names the same handle wherever it is written: names,
    attributes, indices by constants or names, and groups of those."""
    if isinstance(node, ast.Name):
        return True
    if isinstance(node, ast.Attribute):
        return _writable(node.value)
    if isinstance(node, ast.Subscript):
        sl = node.slice
        return _writable(node.value) and (isinstance(sl, ast.Constant) or (isinstance(sl, ast.UnaryOp) and isinstance(
            sl.operand, ast.Constant)) or isinstance(sl, ast.Name))
    if isinstance(node, ast.Call):
        return _terminal(node.func) in _GROUPS and not node.keywords and all(
            _writable(a) for a in node.args) and _writable_func(node.func)
    return False


def _writable_func(func) -> bool:
    return isinstance(func, ast.Name) or (isinstance(func, ast.Attribute) and isinstance(func.value, ast.Name))


class _Names:
    """Names the author can write for the handles of a refusal (the module's docstring)."""

    def __init__(self, compiler):
        self.c = compiler
        self.texts: dict[int, str] = {}  # id(handle) -> a writable text the author gave it
        self.calls: dict[int, tuple] = {}  # id(item) -> (text, call node, {id(handle): arg node})
        self.prefix = ""  # how the file names the SDK's classes (`P.` in `P.FadeOut`)
        self.learned: dict[int, tuple] = {}  # id(handle) -> (its text's node, the site of the call it is in)
        self.drawn = False  # a remedy just written groups the members of an owner that draws itself
        self.use = None  # the site a remedy is written at: a name is used only where it still names the handle
        self.edge_of = {id(e.target): e for e in reversed(compiler.owners.edges)} if compiler.owners else {}
        stood = {id(s) for s in compiler.stood.values()}
        groups: dict[tuple, list] = {}
        for it in compiler.items:
            if id(it) in stood or it.site[1] <= 0:
                continue
            groups.setdefault((it.site, _cls(it)), []).append(it)
        for (_, _), items in groups.items():
            for k, it in enumerate(items):
                self._read_call(it, k, len(items))

    def _read_call(self, item, k: int, count: int) -> None:
        text, tree = _source(item.site[0])
        if tree is None:
            return
        line = item.site[1]
        builder = hasattr(item, "_calls")
        want = item._calls[-1][0] if builder and item._calls else type(item).__name__
        found = [n for n in ast.walk(tree) if isinstance(n, ast.Call) and n.lineno <= line <= (n.end_lineno or n.lineno)
                 and _terminal(n.func) == want and (not builder or _animate_of(n) is not None)]
        found.sort(key=lambda n: (n.lineno, n.col_offset))
        if len(found) == 1:
            call = found[0]
        elif len(found) == count:
            call = found[k]
        else:
            return
        args = _builder_args(item, call) if builder else _args(item, call)
        self.calls[id(item)] = (text, call, args)
        if not self.prefix and not builder and isinstance(call.func, ast.Attribute) \
                and isinstance(call.func.value, ast.Name):
            self.prefix = call.func.value.id + "."
        for key, (_, node) in args.items():
            self._learn(key, node, text, item.site)

    def _learn(self, key: int, node, text: str, site=None) -> None:
        if _writable(node) and key not in self.texts:
            self.texts[key] = ast.get_source_segment(text, node)
            self.learned[key] = (node, site)

    def _text(self, h) -> str | None:
        """The text an item's call gave `h`, where it still names `h` at the remedy's site
        (`use`): every name in it bound once, in the scope of both lines."""
        got = self.texts.get(id(h))
        if got is None or self.use is None:
            return got
        node, site = self.learned.get(id(h), (None, None))
        if node is None or site is None or _stable(node, site, self.use):
            return got
        return None

    def rebase(self, item, hit):
        """`hit` from the authored operand that reaches the owner, where `item` packs its
        operands into a group of them (`FadeOut(g, d)`) that the author did not write."""
        root, role, path, owner = hit
        got = self.calls.get(id(item))
        while got is not None and path and id(root) not in got[2]:
            m = _members_now(root)[path[0]]
            if id(m) not in got[2]:
                break
            root, path = m, path[1:]
        return root, role, path, owner

    def named(self, item, root) -> str:
        got = self.calls.get(id(item))
        if got is not None and id(root) in got[2]:
            return ast.get_source_segment(got[0], got[2][id(root)][1])
        return self.of(root)

    def of(self, h) -> str:
        """A text for `h`: one an item's call gave it, else the target of the replacement
        that brought it (`rt.target_mobject`, `rt` bound once), else its class and where
        it was made (not writable: the remedy says to bind it)."""
        got = self._text(h)
        if got is not None:
            return got
        edge = self.edge_of.get(id(h))
        if edge is not None:
            bound = self._bound(edge.item)
            if bound is not None:
                return f"{bound}.target_mobject"
            return f"<the target of the {_cls(edge.item)} at {_site(edge.item)}>"
        node = getattr(h, "node", None)
        site = getattr(node, "site", None)
        if site is not None and site[1] > 0:
            return f"<the {type(h).__name__} made at {site[0]}:{site[1]}>"
        return f"<a {type(h).__name__} of {len(_members_now(h))} members>"

    def path_text(self, root, root_text: str, path) -> str:
        return root_text + "".join(f"[{i}]" for i in path)

    def owner_text(self, root, root_text: str, path) -> str:
        """The owner at `path` under `root`: its own text where an item gave it one, else the path."""
        h = root
        for i in path:
            h = _members_now(h)[i]
        if not path:
            return root_text
        return self.texts.get(id(h), self.path_text(root, root_text, path))

    def listing(self, owner, members, owner_text: str) -> str:
        return "[" + ", ".join(self._member_text(owner, m, owner_text) for m in members) + "]"

    def source_text(self, owner, m, owner_text: str) -> str:
        """A replaced member: the text an item gave it, else as its owner's member."""
        return self._text(m) or self._member_text(owner, m, owner_text)

    def _member_text(self, owner, m, owner_text: str) -> str:
        """An authored member as its owner's text indexed (as the owner indexes it: one
        that draws itself counts itself first), else its own text."""
        if any(x is m for x in _members_now(owner)):
            i = _index_of(owner, m)
            if i is not None:
                return f"{owner_text}[{i}]"
        return self.of(m)

    def group_name(self, h, members) -> str:
        name = type(h).__name__
        vector = all(getattr(m, "_VECTOR", False) for m in members)
        if name not in _GROUPS or (name == "VGroup" and not vector):  # a VGroup takes vector members only
            name = "VGroup" if vector else "Group"
        return self.prefix + name

    def rewrite(self, h, text: str, node, src: str | None, held_of) -> str:
        """The text that names what Manim's `h` (written `text`, or `node` in the source)
        holds: every owner in its family whose members Manim changed (`held_of`, its
        `Held` then) written as a group of its members as Manim holds them, each authored
        member as its owner's text indexed, each other as its own text. `self.drawn` is
        set where an owner so written draws itself (a group of its members leaves its own
        drawing out)."""
        held = held_of(h)
        if held is not None and held.changed:
            self.drawn = self.drawn or _draws_itself(h)
            parts = [self.rewrite(m, self._member_text(h, m, text), None, None, held_of) for m in held.members]
            return self.group_name(h, held.members) + "(" + ", ".join(parts) + ")"
        if not _reaches(h, lambda x: (got := held_of(x)) is not None and got.changed):
            return text
        self.drawn = self.drawn or _draws_itself(h)
        members = list(_members_now(h))
        args = node.args if src is not None and node is not None and _group_call(node, h) else None
        parts = []
        for k, m in enumerate(members):
            sub = ast.get_source_segment(src, args[k]) if args is not None else self._member_text(h, m, text)
            parts.append(self.rewrite(m, sub, args[k] if args is not None else None, src if args is not None else None,
                                      held_of))
        func = ast.get_source_segment(src, node.func) if args is not None else self.group_name(h, members)
        return f"{func}({', '.join(parts)})"

    def remedy(self, item, root, held_of):
        """`(named, replacement, rewritten)`: the text the author gave `root` in `item`'s
        call, the text to write in its place, and the call with it in place. Where an owner
        it writes draws itself (`drawn`), a fade names the targets beside it instead
        (`FadeOut(g, t)`: what Manim's `g` holds that was not authored there)."""
        self.use, self.drawn = item.site, False
        got = self.calls.get(id(item))
        node = got[2][id(root)][1] if got is not None and id(root) in got[2] else None
        named = ast.get_source_segment(got[0], node) if node is not None else self.of(root)
        replacement = self.rewrite(root, named, node, got[0] if node is not None else None, held_of)
        if self.drawn:
            added = _added(root, held_of)
            if _plain_fade(item) and node is not None and added is not None:
                extra = ", ".join(self.of(m) for m in added)
                return named, f"{named}, {extra}", _replaced(got[0], got[1], node, f"{named}, {extra}")
            return named, None, None
        if node is None or "<" in replacement:
            return named, replacement, None
        return named, replacement, _replaced(got[0], got[1], node, replacement)

    def _bound(self, item) -> str | None:
        """The name `item` is bound to where it is made (`rt = ReplacementTransform(...)`),
        where that name still names it at `use`."""
        got = self.calls.get(id(item))
        if got is None:
            return None
        text, tree = _source(item.site[0])
        stmt = _enclosing(tree, item.site[1], got[1]) if tree is not None else None
        if not (isinstance(stmt, ast.Assign) and len(stmt.targets) == 1 and isinstance(stmt.targets[0], ast.Name)
                and stmt.value is got[1]):
            return None
        name = stmt.targets[0]
        return name.id if self.use is None or _stable(name, item.site, self.use) else None

    def call_text(self, item) -> str | None:
        """The text of `item`'s call, where its source is at hand."""
        got = self.calls.get(id(item))
        return ast.get_source_segment(got[0], got[1]) if got is not None else None

    def live_rewritten(self, site, what, replacement: str) -> str | None:
        """The live read's statement with `replacement` in place (`.always`), or
        `replacement.live` (a `.live` read, written inside whatever expression holds it)."""
        node, text, tree = _live_node(site, what)
        if node is None:
            return None
        if what[0] == "live":
            return f"{replacement}.live"
        if what[0] == "at_start":
            return replacement
        stmt = _enclosing(tree, site[1], node)
        return _replaced(text, stmt, node, replacement) if stmt is not None else None


def _draws_itself(h) -> bool:
    """Whether `h` draws something of its own beside its members (`Square().add(p, r)`),
    which it indexes first (`split`)."""
    try:
        return bool(h._has_own_points() and not h._owns_members())
    except (AttributeError, TypeError):
        return False


def _index_of(owner, m) -> int | None:
    """`m`'s index as `owner[...]` reads it (`split`: itself first where it draws itself)."""
    i = next((i for i, x in enumerate(_members_now(owner)) if x is m), None)
    return None if i is None else i + (1 if _draws_itself(owner) else 0)


def _reaches(h, hits) -> bool:
    """Whether `h`'s authored family holds a handle `hits` answers."""
    stack, seen = [h], set()
    while stack:
        x = stack.pop()
        if id(x) in seen:
            continue
        seen.add(id(x))
        if hits(x):
            return True
        stack.extend(_members_now(x))
    return False


def _added(root, held_of) -> list | None:
    """What the owners Manim changed under `root` hold that was not authored there (the
    targets written into them), in order; None where an edit took a member out."""
    out, stack, seen = [], [root], set()
    while stack:
        x = stack.pop()
        if id(x) in seen:
            continue
        seen.add(id(x))
        held = held_of(x)
        if held is not None and held.changed:
            if any(e.index is None for e in held.edges):
                return None
            out.extend(m for m in held.members if not any(m is a for a in held.authored))
        stack.extend(reversed(_members_now(x)))
    return out


def _plain_fade(item) -> bool:
    """A `FadeOut` that fades each of its operands in place: what it takes off is their
    families, wherever they are drawn."""
    return type(item).__name__ == "FadeOut" and getattr(item, "target_position", None) is None \
        and getattr(item, "scale_factor", 1) == 1


def _stable(name_node, def_site, use_site) -> bool:
    """Whether every name in `name_node` (written at `def_site`) names the same object at
    `use_site`: each resolves, from both lines, to one scope that binds it once (not by a
    loop); a name no scope binds is the module's import or a builtin."""
    if def_site[0] != use_site[0]:
        return False
    _, tree = _source(def_site[0])
    if tree is None:
        return False
    callees = {id(n.func) for n in ast.walk(name_node) if isinstance(n, ast.Call)}  # `VGroup` in `VGroup(t, u)`
    for n in ast.walk(name_node):
        if isinstance(n, ast.Name) and id(n) not in callees:
            last = max(def_site[1], use_site[1])
            a, b = _resolve(tree, def_site[1], n.id, last), _resolve(tree, use_site[1], n.id, last)
            if a[0] is not b[0] or a[1] > 1:
                return False
    return True


def _resolve(tree, line: int, name: str, upto: int) -> tuple:
    """`(scope, bindings)`: the innermost scope holding `line` that binds `name`, and how
    many times it does up to line `upto` (a later one does not reach it, a loop's does);
    `(None, 0)` where none does."""
    scopes = [n for n in ast.walk(tree) if isinstance(n, (ast.FunctionDef, ast.AsyncFunctionDef, ast.Lambda))
              and n.lineno <= line <= (n.end_lineno or n.lineno)]
    scopes.sort(key=lambda n: (n.lineno, n.col_offset), reverse=True)
    for scope in (*scopes, tree):
        if _bindings(scope, name, None):
            return scope, _bindings(scope, name, upto)
    return None, 0


def _bindings(scope, name: str, upto: int | None) -> int:
    """How many times `scope` binds `name` (a loop's binding counts as many), on lines up
    to `upto` where given."""
    count, stack = 0, list(ast.iter_child_nodes(scope))
    if isinstance(scope, (ast.FunctionDef, ast.AsyncFunctionDef, ast.Lambda)):
        count += sum(a.arg == name for a in (*scope.args.posonlyargs, *scope.args.args, *scope.args.kwonlyargs))
        stack = list(scope.body) if not isinstance(scope, ast.Lambda) else [scope.body]
    while stack:
        n = stack.pop()
        if isinstance(n, (ast.FunctionDef, ast.AsyncFunctionDef, ast.ClassDef, ast.Lambda)):
            if getattr(n, "name", None) == name and (upto is None or n.lineno <= upto):
                count += 1
            continue
        if isinstance(n, (ast.For, ast.AsyncFor, ast.comprehension)) and any(
                isinstance(x, ast.Name) and x.id == name for x in ast.walk(n.target)):
            return 2
        if isinstance(n, ast.Name) and n.id == name and isinstance(n.ctx, ast.Store) and (
                upto is None or n.lineno <= upto):
            count += 1
        stack.extend(ast.iter_child_nodes(n))
    return count


def _replaced(text: str, outer, inner, replacement: str) -> str:
    """`outer`'s source with `inner`'s replaced by `replacement`."""
    raw = text.encode()
    starts = [0]
    for line in raw.splitlines(keepends=True):
        starts.append(starts[-1] + len(line))

    def at(lineno, col):
        return starts[lineno - 1] + col

    a, b = at(outer.lineno, outer.col_offset), at(outer.end_lineno, outer.end_col_offset)
    i, j = at(inner.lineno, inner.col_offset), at(inner.end_lineno, inner.end_col_offset)
    return (raw[a:i] + replacement.encode() + raw[j:b]).decode()


def _args(item, call) -> dict:
    """`{id(handle): node}` for each argument of `item`'s call that is a handle: positional
    ones bound to the constructor's parameters, read back from the item (`mobjects`, or an
    attribute of the parameter's name), and keywords read the same way."""
    from palladion.mobject.handle import Mobject

    out: dict = {}
    try:
        params = [p for p in inspect.signature(type(item).__init__).parameters.values()][1:]
    except (TypeError, ValueError):
        return out
    mobjects = tuple(getattr(item, "mobjects", ()))

    authored = getattr(item, "_authored_args", {})
    operands = _operands(item) if hasattr(item, "animations") else []

    def value(name: str, k: int, first: bool):
        got = item.__dict__.get(name, authored.get(name))
        if not isinstance(got, Mobject) and first and len(operands) == 1 and not authored:
            got = operands[0]  # `Flash(g)`: kept under a name of its own
        if got is None and first and k < len(mobjects):
            got = mobjects[k]
        return got

    plain = [a for a in call.args if not isinstance(a, ast.Starred)]
    if params and params[0].kind == inspect.Parameter.VAR_POSITIONAL and len(plain) == len(call.args) > 1 \
            and len(mobjects) == 1 and len(_members_now(mobjects[0])) == len(plain):
        # `FadeOut(g, d)`: the animation packs its arguments into one group of them
        for m, arg in zip(_members_now(mobjects[0]), plain, strict=True):
            if isinstance(m, Mobject):
                out.setdefault(id(_real(m)), (_real(m), arg))
        _members_of_groups(out)
        return out
    k = 0
    for n, arg in enumerate(call.args):
        if isinstance(arg, ast.Starred):
            break
        if n >= len(params):
            break
        p = params[min(n, len(params) - 1)]
        if p.kind == inspect.Parameter.VAR_POSITIONAL:
            got = mobjects[n] if n < len(mobjects) else None
        elif p.kind in (inspect.Parameter.POSITIONAL_ONLY, inspect.Parameter.POSITIONAL_OR_KEYWORD):
            got = value(p.name, k, n == 0)
        else:
            break
        k += 1
        if isinstance(got, Mobject):
            out.setdefault(id(_real(got)), (_real(got), arg))
        if p.kind == inspect.Parameter.VAR_POSITIONAL:
            params.insert(n + 1, p)
    for kw in call.keywords:
        got = item.__dict__.get(kw.arg) if kw.arg is not None else None
        if isinstance(got, Mobject):
            out.setdefault(id(_real(got)), (_real(got), kw.value))
    _members_of_groups(out)
    return out


def _animate_of(call):
    """The node under `.animate` of a chain ending in `call`, else None."""
    node = call.func
    while True:
        if isinstance(node, ast.Attribute):
            if node.attr == "animate":
                return node.value
            node = node.value
        elif isinstance(node, ast.Call):
            node = node.func
        else:
            return None


def _builder_args(item, call) -> dict:
    """`{id(handle): node}` for a `.animate` chain: its subject, and each handle among the
    recorded calls' arguments, matched call by call."""
    from palladion.mobject.handle import Mobject

    calls, node = [], call
    while isinstance(node, ast.Call) and isinstance(node.func, ast.Attribute) and node.func.attr != "animate":
        calls.append(node)
        node = node.func.value
    calls.reverse()
    out: dict = {}
    subject = _animate_of(call)
    if subject is not None:
        out[id(_real(item.mobjects[0]))] = (_real(item.mobjects[0]), subject)
    if len(calls) != len(item._calls):
        return out
    for (name, args, kwargs), c in zip(item._calls, calls, strict=True):
        if c.func.attr != name:
            return out
        for a, n in zip(args, c.args, strict=False):
            if isinstance(a, Mobject):
                out.setdefault(id(_real(a)), (_real(a), n))
        for kw in c.keywords:
            a = kwargs.get(kw.arg)
            if isinstance(a, Mobject):
                out.setdefault(id(_real(a)), (_real(a), kw.value))
    _members_of_groups(out)
    return out


def _members_of_groups(out: dict) -> None:
    """The members of a group written in the call as `Group(a, g)`: each its argument."""
    pending = list(out.values())
    while pending:
        h, node = pending.pop()
        if not _group_call(node, h):
            continue
        for m, a in zip(_members_now(h), node.args, strict=True):
            if id(m) not in out:
                out[id(m)] = (m, a)
                pending.append((m, a))


def _group_call(node, h) -> bool:
    """Whether `node` writes `h` as `Group(...)` or `VGroup(...)` of its members, one argument each."""
    return isinstance(node, ast.Call) and _terminal(node.func) in _GROUPS and not node.keywords \
        and not any(isinstance(a, ast.Starred) for a in node.args) and len(node.args) == len(_members_now(h))


def _live_node(site, what):
    """The node of the live read at `site`: the argument (or subject) of an
    `.always.<method>(...)` call, or the value under `.live`."""
    text, tree = _source(site[0])
    if tree is None:
        return None, text, None
    kind, name, index = what
    line = site[1]
    found = []
    for n in ast.walk(tree):
        if not (getattr(n, "lineno", None) and n.lineno <= line <= (n.end_lineno or n.lineno)):
            continue
        if kind == "live" and isinstance(n, ast.Attribute) and n.attr == "live":
            found.append(n.value)
        elif kind == "at_start" and isinstance(n, ast.Call) and _terminal(n.func) == "at_start" and n.args:
            found.append(n.args[0])
        elif kind == "always" and isinstance(n, ast.Call) and isinstance(n.func, ast.Attribute) \
                and n.func.attr == name and isinstance(n.func.value, ast.Attribute) and n.func.value.attr == "always":
            if index is None:
                found.append(n.func.value.value)
            elif isinstance(index, int) and index < len(n.args):
                found.append(n.args[index])
            elif isinstance(index, str):
                found.extend(kw.value for kw in n.keywords if kw.arg == index)
    return (found[0] if len(found) == 1 else None), text, tree


def _enclosing(tree, line: int, node):
    """The outermost statement on `line` that holds `node` (an expression statement's value)."""
    best = None
    for n in ast.walk(tree):
        if isinstance(n, (ast.Expr, ast.Assign, ast.AnnAssign, ast.AugAssign)) and n.lineno <= line <= (
                n.end_lineno or n.lineno) and any(x is node for x in ast.walk(n)):
            return n.value if isinstance(n, ast.Expr) else n
    return best

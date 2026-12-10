"""What Manim's owners hold over the timeline, and the refusal of a later use of one that
Manim's clean-up wrote into (C3 V3; owner V3).

After `ReplacementTransform(p, t)` Manim's clean-up (`Scene.replace`) writes `t` into the
first slot where the scene's search finds `p`, so a group `g = VGroup(p, r)` on the scene
holds `t` from then on: a later `FadeOut(g)` takes `t` off. Here a Python handle's
members are what was authored, always: `g` still holds `p`. A scene that names such an
owner after the replacement would draw a picture other than Manim's, so it is refused,
naming the replacement and the form that draws Manim's picture: the owner's members as
Manim holds them, written out (`VGroup(t, g[1])`).

**The table** (`table`, once per compile). The timeline as authored is played through
the port of Manim's scene lists (`scenelist.py`) from the scene's lists as `Scene.add`
left them. `Owners` keeps, per timeline item (the compile's: a wrapper's stand-in), an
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
compile: an item whose subject, an argument or any handle it names (`Item._handles`)
reaches, through its authored family at any depth, an owner whose members Manim had
changed by its start (or by a clean-up of it that takes it off) is refused, and so is a
live read through such an owner that this scene holds (`_Holds`): an `.always` method's,
whose subject's base holds it for the whole scene, and a `.live` read, held while the item
it is written in plays (judged at that item's start, as what the item names) or, written
outside any item, for the whole scene. A live read another scene holds is never this
one's. An owner Manim did not write into is never refused, nor
one whose members a later replacement put back as authored. Where the model stops early
(Manim raises, or a play reaches what the model does not port) the items after it are
not judged. `OrderRefused` from the model is the compile's refusal, unchanged.

Names in a message are what the author can write, read from the source lines of the
timeline's items (`_Names`): the text an item's call gave the handle (`t` from
`ReplacementTransform(a, t)`, `g` from `FadeOut(Group(a, g))`), an authored member as its
owner's text indexed (`g[1]`), and otherwise the class and the line that made it.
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

    def __init__(self, message: str, *, item, site, owner, members, named=None, replacement=None, rewritten=None):
        super().__init__(message)
        self.item, self.site, self.owner, self.members = item, site, owner, tuple(members)
        self.named, self.replacement, self.rewritten = named, replacement, rewritten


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
    if root is None:
        return Owners()
    plays = SL.from_timeline(root)
    if plays is None:
        return Owners()
    sl = SL.SceneList(list(scene._handles), list(scene._foreground), members=_members_now)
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

            def hits(h, kind=kind):
                if id(h) not in edited:
                    return False
                held = owners.held(item, h, kind)
                return (held is not None and held.changed) or owners.unordered(item, h, kind) is not None

            hit = _reach(named, hits)
            if hit is None:
                continue
            names = names or _Names(compiler)
            root, role, path, owner = hit
            loose = owners.unordered(item, owner, kind)
            if loose is not None:
                raise _unordered(names, item, root, role, path, owner, loose, owners.final().get(id(owner)))
            held, before = owners.held(item, owner, kind), owners.held(item, owner)
            if kind == "cleanup" and not (before is not None and before.changed):
                raise _in_play(names, item, root, role, path, held, before)
            raise _later(names, item, root, role, path, held)
    ever = owners.changed_ever()
    if not ever:
        return
    from palladion.mobject.animate import live_reads

    reads = live_reads()
    holds = _Holds(compiler) if reads else None
    for handle, site, what, role, subject in reads:
        item = None
        if subject is not None:  # `.always`: its subject's base holds the read, for the whole scene
            if not holds.on_scene(subject):
                continue
        else:  # `.live`: held while an item plays, if written in one whose values hold it; else for the scene
            item = holds.item_of(site, handle)
            if item is None and not holds.anywhere(handle):
                continue
        if item is None:
            hit = _reach([(handle, role)], lambda h: id(h) in ever)
            if hit is not None:
                names = names or _Names(compiler)
                raise _live(names, handle, site, what, hit, ever[id(hit[3])])
            continue
        if owners._mark(item, "start") is None:
            continue

        def changed(h, item=item):
            if id(h) not in edited:
                return False
            held = owners.held(item, h)
            return (held is not None and held.changed) or owners.unordered(item, h) is not None

        hit = _reach([(handle, role)], changed)
        if hit is not None:
            names = names or _Names(compiler)
            owner = hit[3]
            loose = owners.unordered(item, owner)
            held = owners.held(item, owner) if loose is None else owners.final().get(id(owner))
            raise _live(names, handle, site, what, hit, held, item=item, loose=loose)


class _Holds:
    """What the compiling scene holds that a live read written for it reaches (`refuse`):
    the nodes of its trees (`Compiler.outside`), those that the expressions they state (and
    the clips written on them) read live, and per item, those its values read live. A
    read another scene holds is not this one's: a live read is judged only where it is
    held (an `.always` method's subject on this scene; a `.live` read's value in an item
    or a node of this scene, by the nodes it reads)."""

    def __init__(self, compiler):
        from palladion.expr import Expr

        from .presence import _stated_exprs, _subtree

        trees = getattr(compiler, "trees", None)
        if trees is None:
            compiler.outside()
            trees = compiler.trees
        self.items = compiler.items
        self.nodes, exprs = set(), []
        for tree in trees:
            for n in _subtree(tree):
                self.nodes.add(id(n))
                exprs.extend(_stated_exprs(n))
                for c in n.clips():
                    for v in (c.start, c.end, c.expr, c.rate, c.spring):
                        exprs.extend(x for x in (v if isinstance(v, tuple) else (v,)) if isinstance(x, Expr))
        self.based = _live_nodes(exprs)
        self._reads: dict[int, set] = {}
        self._families: dict[int, set] = {}
        self._anywhere: set | None = None

    def family(self, h) -> set:
        """The ids of the nodes of `h`'s authored family, and of what they draw."""
        from .presence import _subtree

        got = self._families.get(id(h))
        if got is None:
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
            self._families[id(h)] = got
        return got

    def reads(self, item) -> set:
        """The ids of the nodes `item`'s values read live."""
        got = self._reads.get(id(item))
        if got is None:
            exprs: list = []
            _exprs_in(list(vars(item).values()), exprs)
            got = self._reads[id(item)] = _live_nodes(exprs)
        return got

    def on_scene(self, h) -> bool:
        return not self.nodes.isdisjoint(self.family(h))

    def item_of(self, site, h):
        """The item the read at `site` was written in: one whose statement holds that line
        and whose values read `h`'s family live."""
        for item in self.items:
            at = getattr(item, "site", None)
            if at is None or at[0] != site[0]:
                continue
            span = _statement(at)
            if span is not None and span[0] <= site[1] <= span[1] and not self.reads(item).isdisjoint(self.family(h)):
                return item
        return None

    def anywhere(self, h) -> bool:
        """Whether a node or an item of the scene reads `h`'s family live."""
        if self._anywhere is None:
            self._anywhere = set(self.based)
            for item in self.items:
                self._anywhere |= self.reads(item)
        return not self._anywhere.isdisjoint(self.family(h))


def _live_nodes(exprs) -> set:
    from .presence import _read_targets

    return {id(r.node) for r in _read_targets(exprs) if not r.captured}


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


_STATEMENTS: dict[tuple, tuple | None] = {}


def _statement(site) -> tuple | None:
    """The first and last lines of the innermost simple statement holding `site`'s line."""
    key = (site[0], site[1])
    if key in _STATEMENTS:
        return _STATEMENTS[key]
    text, tree = _source(site[0])
    best = None
    for n in ast.walk(tree) if tree is not None else ():
        if isinstance(n, ast.stmt) and not hasattr(n, "body") and n.lineno <= site[1] <= (n.end_lineno or n.lineno):
            span = (n.lineno, n.end_lineno or n.lineno)
            if best is None or span[1] - span[0] < best[1] - best[0]:
                best = span
    _STATEMENTS[key] = best
    return best


def _real(h):
    """A view's handle (`.animate`'s, `.live`'s), else `h`."""
    return h.__dict__.get("_real", h)


def _named(item, group_cls) -> list:
    """`(handle, role)` of each handle `item` names: its subjects, then its arguments; a
    lagged group's only the group given to it (its members are items of their own)."""
    from palladion.mobject.handle import Mobject

    if isinstance(item, group_cls):
        g = getattr(item, "group", None)
        return [(_real(g), "its group")] if isinstance(g, Mobject) else []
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
                   f", whose member `{inner}` is")


def _form(rewritten, replacement, named_text) -> str:
    return f"`{rewritten}`" if rewritten else f"`{replacement}` in place of `{named_text}`"


def _later(names: _Names, item, root, role, path, held: Held) -> OwnerRefused:
    named_text, replacement, rewritten = names.remedy(item, root, path, held)
    owner_text = names.owner_text(root, named_text, path)
    msg = (f"{_lead(names, item, root, role, path, named_text)} a {type(held.owner).__name__} whose members Manim's "
           f"clean-up changed before it starts: {_what_edges(names, held.owner, held.edges, owner_text)}. From there Manim's "
           f"`{owner_text}` holds {names.listing(held.owner, held.members, owner_text)}, while here it holds what "
           f"was authored (a handle's members never change), so this {_cls(item)} would draw a picture other than "
           f"Manim's. Name its members as they are: write {_form(rewritten, replacement, named_text)}")
    return OwnerRefused(msg, item=item, site=item.site, owner=held.owner, members=held.members, named=named_text,
                        replacement=replacement, rewritten=rewritten)


def _in_play(names: _Names, item, root, role, path, held: Held, before: Held | None) -> OwnerRefused:
    named_text, replacement, rewritten = names.remedy(item, root, path, held)
    owner_text = names.owner_text(root, named_text, path)
    done = len(before.edges) if before is not None else 0
    msg = (f"{_lead(names, item, root, role, path, named_text)} which its clean-up takes off at the end of its "
           f"play; before that clean-up, in the same play, {_what_edges(names, held.owner, held.edges[done:], owner_text)}. "
           f"So Manim's clean-up takes off what `{owner_text}` holds by then, "
           f"{names.listing(held.owner, held.members, owner_text)}, while here it takes off what was authored. "
           f"Play it after that replacement, in a Sequential, naming the members as they are: "
           f"{_form(rewritten, replacement, named_text)}")
    return OwnerRefused(msg, item=item, site=item.site, owner=held.owner, members=held.members, named=named_text,
                        replacement=replacement, rewritten=rewritten)


def _unordered(names: _Names, item, root, role, path, owner, edge: Edge, final: Held | None) -> OwnerRefused:
    named_text = names.named(item, root)
    owner_text = names.owner_text(root, named_text, path)
    members = final.members if final is not None else ()
    msg = (f"{_lead(names, item, root, role, path, named_text)} whose members Manim's clean-up of the "
           f"{_cls(edge.item)} at {_site(edge.item)} changes, in another branch of a Parallel: the tree leaves "
           f"their order to the solve, and Manim's `{owner_text}` holds other members after that replacement than "
           f"before it. Order the two with a Sequential, and after the replacement name its members as they are"
           + (f": {names.listing(owner, members, owner_text)}" if final is not None else ""))
    return OwnerRefused(msg, item=item, site=item.site, owner=owner, members=members, named=named_text)


def _said(what) -> str:
    kind, name, index = what
    if kind == "live":
        return "`.live`"
    which = "its subject" if index is None else f"its argument `{index}`" if isinstance(index, str) else \
        f"its argument {index}"
    return f"`.always.{name}`, {which}"


def _live(names: _Names, handle, site, what, hit, held: Held | None, item=None, loose: Edge | None = None
          ) -> OwnerRefused:
    """A live read through an owner Manim's clean-ups change: held for the whole scene
    (`item` None), or while `item` plays, which starts after the change or is not ordered
    against it (`loose`)."""
    root, role, path, owner = hit
    node, text, _ = _live_node(site, what)
    named_text = ast.get_source_segment(text, node) if node is not None else names.of(handle)
    owner_text = names.owner_text(root, named_text, path)
    members = held.members if held is not None else ()
    replacement = rewritten = None
    if held is not None:
        replacement = names.rewrite(root, named_text, path, held, node, text if node is not None else None)
        rewritten = names.live_rewritten(site, what, replacement)
    inner = names.path_text(root, named_text, path)
    which = "" if not path else f", whose member `{inner}` is `{owner_text}`," if owner_text != inner else \
        f", whose member `{inner}` is,"
    head = f"`{named_text}`{which} is read live at {_site(site)} ({_said(what)})"
    write = ("" if held is None else f"`{rewritten}` in place of `{named_text}.live`" if what[0] == "live" and rewritten
             else _form(rewritten, replacement, named_text))
    if loose is not None:
        msg = (f"{head}, in the {_cls(item)} at {_site(item)}, whose order against Manim's clean-up of the "
               f"{_cls(loose.item)} at {_site(loose.item)}, in another branch of a Parallel, the tree leaves to the "
               f"solve, and Manim's reads of `{owner_text}` follow other members after that replacement than before "
               f"it. Order the two with a Sequential, and after the replacement read its members as they are"
               + (f": write {write}" if held is not None else ""))
    elif item is not None:
        msg = (f"{head}, in the {_cls(item)} at {_site(item)}, which starts after Manim's clean-ups changed what "
               f"`{owner_text}` holds: {_what_edges(names, owner, held.edges, owner_text)}. From there Manim's reads "
               f"of `{owner_text}` follow {names.listing(owner, members, owner_text)}, while this read follows what "
               f"was authored. Read its members as they are: write {write}")
    else:
        msg = (f"{head}, and Manim's clean-ups change what `{owner_text}` holds: "
               f"{_what_edges(names, owner, held.edges, owner_text)}. From there Manim's reads of `{owner_text}` "
               f"follow {names.listing(owner, members, owner_text)}, while this read follows what was authored for "
               f"the whole scene. Read its members as they are: write {write}")
    return OwnerRefused(msg, item=item, site=site, owner=owner, members=members, named=named_text,
                        replacement=replacement, rewritten=rewritten)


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
            self._learn(key, node, text)

    def _learn(self, key: int, node, text: str) -> None:
        if _writable(node):
            self.texts.setdefault(key, ast.get_source_segment(text, node))

    def named(self, item, root) -> str:
        got = self.calls.get(id(item))
        if got is not None and id(root) in got[2]:
            return ast.get_source_segment(got[0], got[2][id(root)][1])
        return self.of(root)

    def of(self, h) -> str:
        """A text for `h`: one an item's call gave it, else its class and where it was made."""
        got = self.texts.get(id(h))
        if got is not None:
            return got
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
        return self.texts.get(id(m)) or self._member_text(owner, m, owner_text)

    def _member_text(self, owner, m, owner_text: str) -> str:
        authored = _members_now(owner)
        i = next((i for i, x in enumerate(authored) if x is m), None)
        return f"{owner_text}[{i}]" if i is not None else self.of(m)

    def group_name(self, h, members) -> str:
        name = type(h).__name__
        if name not in _GROUPS:
            name = "VGroup" if all(getattr(m, "_VECTOR", False) for m in members) else "Group"
        return self.prefix + name

    def rewrite(self, h, text: str, path, held: Held, node, src: str | None) -> str:
        """The text that names what Manim's `h` (written `text`, or `node` in the source)
        holds: the owner at `path` written as a group of its members as Manim holds them,
        each authored member as its owner's text indexed, each other as its own text."""
        if not path:
            return self.group_name(held.owner, held.members) + "(" + ", ".join(
                self._member_text(held.owner, m, text) for m in held.members) + ")"
        members = list(_members_now(h))
        i = path[0]
        args = node.args if src is not None and _group_call(node, h) else None
        parts = []
        for k, m in enumerate(members):
            sub = ast.get_source_segment(src, args[k]) if args is not None else f"{text}[{k}]"
            if k == i:
                sub = self.rewrite(m, sub, path[1:], held, args[k] if args is not None else None, src)
            parts.append(sub)
        func = ast.get_source_segment(src, node.func) if args is not None else self.group_name(h, members)
        return f"{func}({', '.join(parts)})"

    def remedy(self, item, root, path, held: Held):
        """`(named, replacement, rewritten)`: the text the author gave `root` in `item`'s
        call, the text to write in its place, and the call with it in place."""
        got = self.calls.get(id(item))
        node = got[2][id(root)][1] if got is not None and id(root) in got[2] else None
        named = ast.get_source_segment(got[0], node) if node is not None else self.of(root)
        replacement = self.rewrite(root, named, path, held, node, got[0] if node is not None else None)
        if node is None:
            return named, replacement, None
        return named, replacement, _replaced(got[0], got[1], node, replacement)

    def live_rewritten(self, site, what, replacement: str) -> str | None:
        """The live read's statement with `replacement` in place (`.always`), or
        `replacement.live` (a `.live` read, written inside whatever expression holds it)."""
        node, text, tree = _live_node(site, what)
        if node is None:
            return None
        if what[0] == "live":
            return f"{replacement}.live"
        stmt = _enclosing(tree, site[1], node)
        return _replaced(text, stmt, node, replacement) if stmt is not None else None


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

    def value(name: str, k: int, first: bool):
        got = item.__dict__.get(name)
        if got is None and first and k < len(mobjects):
            got = mobjects[k]
        return got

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

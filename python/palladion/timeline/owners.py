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
(`Scene._manim`: Manim's own lists, and the members its replace edited before the
timeline; Manim dissolves an owner the SDK keeps whole). `Owners` keeps, per timeline item (the compile's: a wrapper's stand-in), an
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
there (`FadeOut(g, t)`) takes off what Manim's does and is not refused (`_covered`),
unless an item that names one of the owner's replaced members (and so may bring it back
on) may fall between the replacement and the fade's clean-up. An owner Manim did not write into is never refused, nor one whose members a
later replacement put back as authored. Where Manim raises, the items the tree proves after
the raise are not judged (no picture of Manim's exists past it); every other item is. A
scene the model stops in, or may stop in (a play takes TransformMatchingShapes' internal
groups apart, which it does not port), is refused (`ModelStopped`, `_stopped`).
`OrderRefused` from the model is the compile's refusal, unchanged. An author's live read
of such an owner (`.live`, `at_start`, `.always`) is not judged here: it reads the
authored members, as before this table (AD14: the lens head's).

Names in a message are what the author can write, read from the source lines of the
timeline's items (`_Names`): the text an item's call gave the handle (`t` from
`ReplacementTransform(a, t)`, `g` from `FadeOut(Group(a, g))`) where it still names it at
the remedy's line (a bare name bound once, in one scope: `_stable`); an authored member
as its owner's text indexed (`g[1]`, counting an owner that draws itself first: Python's
members of a handle are always the authored ones); otherwise the message asks the author
to bind the target to a name and gives no remedy as written (`rewritten` None). A remedy writes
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
    """A later use of an owner Manim's clean-up wrote into. `item` is the refused item,
    `site` its line, `named` the text the author gave the handle
    that reaches the owner (None where not found), `replacement` the text to write in its
    place, `rewritten` the item's call with it in place (None where the source is not at
    hand, or a target has no name that provably still names it), `owner` the owner, `members` Manim's members of it."""

    def __init__(self, message: str, *, item, site, owner, members, named=None, replacement=None, rewritten=None):
        super().__init__(message)
        self.item, self.site, self.owner, self.members = item, site, owner, tuple(members)
        self.named, self.replacement, self.rewritten = named, replacement, rewritten


class ModelStopped(OwnerRefused):
    """The model stopped at what it does not port (`scenelist.Unmodelled`:
    TransformMatchingShapes' internal groups, taken apart by a step while its play runs),
    so whether Manim's replace writes into a group the scene names after it is not known
    (`_stopped`). `kind` is the cause: "neighbour" (another item's step; `remedy` the
    Sequential that plays the construct's branch first, `unpinned` the anchors it takes
    off), "foreground" (a member of its source in the foreground list; `rewritten` the
    call that takes the entry holding it out), or "internal" (neither: the SDK's defect)."""

    def __init__(self, message: str, *, item, site, kind: str, rewritten=None, remedy=None, unpinned=()):
        super().__init__(message, item=item, site=site, owner=None, members=(), rewritten=rewritten)
        self.kind, self.remedy, self.unpinned = kind, remedy, list(unpinned)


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
    (every edit of it so far, in order); `authored` is what the SDK's handle holds (which
    may differ from Manim's members as the timeline began: the slots of `slots` index
    those)."""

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
        self.unfollowed: list = []  # owners whose members Manim keeps apart and the author edited unfollowably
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
        # `changed` is judged against what the SDK's handle holds (which the scene draws), which
        # differs from Manim's members before the timeline where its replace did (`_ManimLists`)
        held = Held(e.owner, tuple(m for _, m in cur), _members_now(e.owner),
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
    plays = SL.from_timeline(root, compiler.core.frame)
    if plays is None:
        return Owners()
    manim = scene._manim  # Manim's own lists, and the members its replace edited before the timeline
    for key in list(manim.members):  # follow the author's later edits of them (`_ManimLists.of`)
        manim.of(manim.members[key][0])
    if manim.unfollowed:
        out = Owners()
        out.unfollowed = list(manim.unfollowed.values())
        return out

    def members(h) -> tuple:
        return tuple(manim.of(h)) if id(h) in manim.members else _members_now(h)

    sl = SL.SceneList(list(manim.mobjects), list(manim.foreground), members=members)
    marks: dict = {}
    stopped = None
    names: list = []

    def name(h) -> str:  # the text an `OrderRefused` names a handle by, read only when it refuses
        if not names:
            names.append(_Names(compiler))
        return names[0].called(h)

    try:
        SL.run(sl, plays, fps=float(scene.frame_rate), marks=marks, name=name)
    except (SL.ManimRaises, SL.Unmodelled) as e:
        stopped = e
    return Owners(sl, marks, stopped)


# -- the refusal ---------------------------------------------------------------------------
def refuse(compiler) -> None:
    """The refusal (the module's docstring), raising `OwnerRefused` at the first item, in
    authored order, that uses an owner Manim wrote into."""
    owners: Owners = compiler.owners
    if owners.unfollowed:
        raise _unfollowed(compiler, owners.unfollowed[0])
    if isinstance(owners.stopped, SL.Unmodelled):
        raise _stopped(compiler, owners.stopped)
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
                return held is not None and held.changed and not _covered(compiler, item, operands, h, held)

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


def _unfollowed(compiler, owner) -> OwnerRefused:
    """An owner whose members Manim keeps apart from the SDK's (its replace, or the SDK's,
    edited them before the timeline), edited after by the author in a way the model cannot
    follow: Manim makes the edit on its own members, and which edit it was is not known."""
    names = _Names(compiler)
    text = names.called(owner)
    return OwnerRefused(
        f"The members of `{text}` were edited after a scene call before the timeline left Manim's `{text}` holding "
        f"other members than the SDK's (Manim's replace writes into its own lists), and the model cannot follow "
        f"that edit: Manim makes it on its own members, and an edit through the members list or by any method "
        f"but `add`, `add_to_back`, `insert` and `remove` does not say which edit it is. Write the edit with "
        f"one of those four methods, which make the same edit on Manim's members.",
        item=None, site=("", 0), owner=owner, members=())


def _stopped(compiler, e: SL.Unmodelled) -> ModelStopped:
    """The refusal of a scene the model stops in: closed by default, as nothing after the
    stop is judged. It names the construct, the step that takes its groups apart, and the
    one remedy for that kind of cause.

    The causes are closed. A TransformMatchingShapes' internal groups are on Manim's list
    only while its play runs (its clean-up takes them off before anything else can), and
    Manim takes an entry of its list apart only where a step restructures the list around
    an object in the entry's family (an add, a remove) or a replace takes an object out of
    it. While the play runs, such a step is either another item's (a neighbour: an
    animation of the same play, or of a play the solve runs beside it), or the construct's
    own add, which (as every add) puts the foreground list back on top: that takes its
    groups apart only through a member of its source the foreground holds. So the two
    kinds are: a neighbour, whose remedy plays the construct's branch first in a
    Sequential (the order refusal's remedy, `scenelist._sequential`); and a foreground
    member, whose remedy takes the foreground entry holding it out before the timeline.
    A step of neither kind (or of both at once) is refused as the SDK's defect."""
    construct = getattr(e, "construct", None)
    item = getattr(construct, "item", None)
    ev = getattr(e, "event", None)
    at = getattr(getattr(ev, "play", None), "item", None)
    site = item.site if item is not None else at.site if at is not None else ("", 0)
    what = f"the {type(item).__name__} at {_site(item)}" if item is not None else "a TransformMatchingShapes"
    doing, phase = getattr(e, "cause", (None, ""))
    own = doing is not None and (doing is construct or any(a is construct for a in SL._all_animations([doing])))
    if doing is None:
        cause = "a step of the play"
    elif own:
        cause = f"its own {phase}"
    elif getattr(doing, "item", None) is not None:
        cause = f"the {phase} of the {type(doing.item).__name__} at {_site(doing.item)}"
    else:
        cause = f"the {phase} of a play beside it"
    names = _Names(compiler)
    fg = list(getattr(e, "foreground", ()))
    meet = getattr(e, "meet", None)
    other = None if meet is None else meet - getattr(e, "fg_ids", set())
    lead = f"Manim's internal groups of {what} depend on shape matching, which the model of Manim's scene lists does " \
           "not port, and "
    stop = ("So the model stops there, and whether Manim's replace writes into a group this scene names after it is "
            "not known: the scene is refused rather than drawn unjudged.")
    kind = "internal"
    if fg and not other:
        kind = "foreground"
    elif not fg and doing is not None and not own:
        kind = "neighbour"
    if kind == "foreground":
        listed = ", ".join(f"`{names.called(m)}`" for m in fg)
        entry = e.entries[0] if getattr(e, "entries", None) else fg[0]
        entry_text, scene_text = _foreground_entry(compiler, entry)
        through = f" (through the entry `{entry_text}` that holds it)" if entry_text and entry is not fg[0] else ""
        call = f"{scene_text}.remove_foreground_mobjects({entry_text})" if entry_text and scene_text else None
        written = f"`{call}`" if call else f"a `remove_foreground_mobjects` of `{names.called(entry)}`"
        return ModelStopped(
            f"{lead}{cause} takes them apart, where {listed} of its source {'is' if len(fg) == 1 else 'are'} in the "
            f"foreground list{through} (Manim puts the foreground back on top at every add, taking it out of the "
            f"groups that hold it). {stop} To build it, write {written} as the scene's last call before its "
            f"timeline: from there `{entry_text or names.called(entry)}` is no longer kept above what is added "
            "later, for the whole scene.",
            item=item, site=site, kind=kind, rewritten=call)
    if kind == "neighbour":
        got = _neighbours(compiler, construct, doing, ev)
        if got is not None:
            remedy, unpin, pinned = got
            takes = "may take them apart, in an order the solve decides" if getattr(e, "possible", False) \
                else "takes them apart"
            return ModelStopped(
                f"{lead}{cause} {takes}. {stop} To build it, play them one after the other: {remedy} plays "
                f"the branch of the {type(item).__name__} before the other's, in place of those two branches of "
                f"the Parallel{unpin}.",
                item=item, site=site, kind=kind, remedy=remedy, unpinned=pinned)
    return ModelStopped(
        f"internal: {lead}{cause} takes them apart, a step that is neither another item's beside it nor an add "
        "through a member of its source the foreground holds, the two this refusal knows a remedy for. The scene is "
        "refused; this is a defect of the SDK: report it with this scene.",
        item=item, site=site, kind="internal")


def _neighbours(compiler, construct, doing, ev):
    """The neighbour remedy's `(text, anchors clause, anchors)`: a Sequential of the
    construct's branch and then `doing`'s, else None where they share no Parallel."""
    order = compiler.owners.scene_list.applied if compiler.owners.scene_list is not None else None
    if order is None or ev is None:
        return None

    def holds(anim, x):
        return any(a is x for a in SL._all_animations([anim]))

    own = next((x for x in order.events if any(holds(a, construct) for a in x.play.animations)), None)
    if own is None:
        return None
    if own.play is ev.play:
        ta = next(a for a in ev.play.animations if holds(a, construct))
        tb = next((a for a in ev.play.animations if holds(a, doing)), None)
        if tb is None or ta is tb or ta.item is None or tb.item is None:
            return None
        return SL._sequential(order, ta.item, tb.item)
    common, bx, by = SL._branches(order, own.node, ev.node)
    if common is None:
        return None
    return SL._sequential(order, bx, by)


def _foreground_entry(compiler, entry) -> tuple:
    """`(the text of `entry` in the `add_foreground_mobjects` call that put it there, the
    text of the scene that call is on)`, else Nones where that call is not at hand."""
    got = compiler.s.__dict__.get("_foreground_sites", {}).get(id(entry))
    if got is None:
        return None, None
    (file, line), k = got
    text, tree = _source(file)
    if tree is None:
        return None, None
    for n in ast.walk(tree):
        if isinstance(n, ast.Call) and isinstance(n.func, ast.Attribute) and n.func.attr in (
                "add_foreground_mobjects", "add_foreground_mobject") and n.lineno <= line <= (n.end_lineno or n.lineno):
            if k < len(n.args) and _writable(n.args[k]) and _writable(n.func.value):
                return ast.get_source_segment(text, n.args[k]), ast.get_source_segment(text, n.func.value)
    return None, None


def _real(h):
    """A view's handle (`.animate`'s, `.live`'s), else `h`."""
    return h.__dict__.get("_real", h)


def _covered(compiler, item, operands, owner, held: Held) -> bool:
    """A plain fade that names, beside `owner`, every member Manim's `owner` holds that was
    not authored there (`FadeOut(g, t)`): it takes off what Manim's does, the members
    replaced being off already (the replacement took them off, and no item but one the
    tree orders before that replacement brings one on). Not where an edit took a member
    out (Manim's `owner` no longer holds what the fade takes off with it)."""
    if not _plain_fade(item) or any(e.index is None for e in held.edges) or _reintroduced(compiler, item, held):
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


def _reintroduced(compiler, item, held: Held) -> bool:
    """Whether a source `held`'s edges replaced, or an object of its family, may be back on
    the scene when `item` (a fade of the owner and its targets) cleans up: then it takes
    that off, where Manim's fade of the owner leaves it. Any other item that brings on a
    handle whose family meets the source's (`_brings`: a play adds its subjects and an
    animation group's own group at its start; a replacement's or `FadeTransform`'s
    clean-up puts its target on at its play's end) counts, unless the tree orders that
    bringing wholly before the replacement, or the item wholly after the fade's clean-up."""
    owners = compiler.owners
    order = owners.scene_list.applied
    ends: dict[int, int] = {}
    for ev in order.events:
        if ev.kind == "end":
            ends[id(ev.play)] = ev.index

    def span(x):
        """(its first event, the end of its play), else None where the model did not reach it."""
        mark = owners._mark(x, "start")
        return None if mark is None else (mark[1], ends.get(id(order.events[mark[1]].play), mark[1]))

    own = span(item)
    cleanup = owners._mark(item, "cleanup")
    fade_end = cleanup[1] if cleanup is not None else own[1] if own is not None else None
    for e in held.edges:
        fam = _family_ids(e.source)
        for other in compiler.items:
            if other is item or other is e.item:
                continue
            when = [w for h, w in _brings(other) if _reaches(h, lambda x, f=fam: id(x) in f)]
            if not when:
                continue
            got = span(other)
            if got is not None and all(order.anc[e.event] >> (got[0] if w == "start" else got[1]) & 1 for w in when):
                continue  # it brings them on before the replacement takes the source off
            if got is not None and fade_end is not None and order.desc[fade_end] >> got[0] & 1:
                continue  # it starts after the fade's clean-up
            return True
    return False


def _family_ids(h) -> set:
    out, stack = set(), [h]
    while stack:
        x = stack.pop()
        if id(x) not in out:
            out.add(id(x))
            stack.extend(_members_now(x))
    return out


def _brings(item) -> list:
    """`(handle, when)` for each handle `item` may put on the scene: its subjects and an
    animation group's own group (a play adds those not on it, at its start: "start"), and
    a transform's target (a replacement's clean-up writes it in, `FadeTransform`'s adds
    it: "end"); not what it only reads (a fade's `target_position`, a placement's
    argument)."""
    from palladion.mobject.handle import Mobject

    out = [(h, "start") for h, r in _named(item, type(None)) if r == "its subject"]
    group = getattr(item, "group", None)
    if isinstance(group, Mobject):
        out.append((_real(group), "start"))
    target = getattr(item, "target_mobject", None)
    return out + ([(_real(target), "end")] if isinstance(target, Mobject) else [])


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
    if names.template is not None:
        return (f"{lead}: write `{names.template}`, binding each target named `<...>` to a name at its replacement "
                "and writing that name")
    if "<" in replacement:
        return (f"{lead}: write `{replacement}` in place of `{named_text}`, binding each target named `<...>` to a "
                "name at its replacement and writing that name")
    if rewritten is not None and names.drawn:
        return f"Fade the targets with it, as Manim's `{named_text}` holds them: write `{rewritten}`"
    return f"{lead}: write {_form(rewritten, replacement, named_text)}"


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
        self.template = None  # a remedy just written whose targets need names: the call as it would read
        self.use = None  # the site a remedy is written at: a name is used only where it still names the handle
        owners = getattr(compiler, "owners", None)  # None while the table is made (an `OrderRefused`'s names)
        self.edge_of = {id(e.target): e for e in reversed(owners.edges)} if owners else {}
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
        """The text an item's call gave `h`, where it provably still names `h` at the
        remedy's site (`use`, `_stable`); at no site, any text it was given (a message's
        account of the edges)."""
        got = self.texts.get(id(h))
        if got is None or self.use is None:
            return got
        node, site = self.learned.get(id(h), (None, None))
        return got if node is not None and site is not None and _stable(node, site, self.use) else None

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
        """A text for `h`: one an item's call gave it, where it provably still names it
        (`_text`), else, not writable (the remedy asks for a name), the target of the
        replacement that brought it, or its class and where it was made."""
        got = self._text(h)
        if got is not None:
            return got
        edge = self.edge_of.get(id(h))
        if edge is not None:
            return f"<the target of the {_cls(edge.item)} at {_site(edge.item)}>"
        node = getattr(h, "node", None)
        site = getattr(node, "site", None)
        if site is not None and site[1] > 0:
            return f"<the {type(h).__name__} made at {site[0]}:{site[1]}>"
        return f"<a {type(h).__name__} of {len(_members_now(h))} members>"

    def called(self, h, depth: int = 0) -> str:
        """A text for `h` in a message's account (never written as code): one an item's
        call gave it, else the name its making line assigns it to (`b` in `s, b = Square(),
        Circle()`), else, for a group (which keeps no making line), its class over its
        members' texts (`VGroup(s, b)`), else `of`."""
        got = self.texts.get(id(h))
        if got is not None:
            return got
        site = getattr(getattr(h, "node", None), "site", None)
        tree = _source(site[0])[1] if site is not None and site[1] > 0 else None
        for n in ast.walk(tree) if tree is not None else ():
            if not (isinstance(n, ast.Assign) and n.lineno <= site[1] <= (n.end_lineno or n.lineno)
                    and len(n.targets) == 1):
                continue
            target, value = n.targets[0], n.value
            if isinstance(target, ast.Name) and not isinstance(value, ast.Tuple):
                return target.id
            if isinstance(target, ast.Tuple) and isinstance(value, ast.Tuple) and len(target.elts) == len(value.elts):
                hits = [k for k, v in enumerate(value.elts)
                        if isinstance(v, ast.Call) and _terminal(v.func) == type(h).__name__]
                if len(hits) == 1 and isinstance(target.elts[hits[0]], ast.Name):
                    return target.elts[hits[0]].id
        members = _members_now(h)
        if site is None and members and depth < 3:
            return f"{type(h).__name__}({', '.join(self.called(m, depth + 1) for m in members)})"
        return self.of(h)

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
        call, the text to write in its place, and the call with it in place, every other
        operand that reaches an owner Manim changed rewritten too (`FadeOut(g, h)`, which
        packs its operands into a group of them), and every argument that does, as Manim's
        is at the item's start (`FadeOut(g, target_position=h)`). Where an owner it writes draws itself
        (`drawn`), a fade names the targets beside it instead (`FadeOut(g, t)`: what
        Manim's `g` holds that was not authored there)."""
        self.use, self.drawn, self.template = item.site, False, None
        got = self.calls.get(id(item))
        node = got[2][id(root)][1] if got is not None and id(root) in got[2] else None
        named = ast.get_source_segment(got[0], node) if node is not None else self.of(root)
        edits, replacement = [], None
        owners = self.c.owners
        read = (lambda x: owners.held(item, x, "start")) if owners else held_of  # an argument is read at the start
        packed = [m for m in self._packed(item) if m is not root]
        args = [h for h, r in _named(item, type(None)) if r == "its argument" and h is not root
                and got is not None and id(h) in got[2] and all(h is not m for m in packed)]
        unnamed = False
        for h, of in [(root, held_of), *((m, held_of) for m in packed), *((a, read) for a in args)]:
            if h is not root and not _reaches(h, lambda x, of=of: (held := of(x)) is not None and held.changed):
                continue
            nodes = (getattr(got[2], "all", {}).get(id(h)) or [got[2][id(h)][1]]) \
                if got is not None and id(h) in got[2] else [None]
            for at in nodes:  # every place the call writes it (`FadeOut(g, target_position=g)`)
                text = ast.get_source_segment(got[0], at) if at is not None else self.of(h)
                drawn, self.drawn = self.drawn, False
                new = self.rewrite(h, text, at, got[0] if at is not None else None, of)
                if self.drawn:
                    added = _added(h, held_of)
                    if not (_plain_fade(item) and at is not None and added is not None) or \
                            self._reintroduced(item, h, held_of):
                        return named, None, None
                    new = f"{text}, " + ", ".join(self.of(m) for m in added)
                self.drawn = self.drawn or drawn
                if h is root and replacement is None:
                    replacement = new
                if at is None:
                    return named, replacement, None
                unnamed = unnamed or "<" in new
                edits.append((at, new))
        whole = _replaced_all(got[0], got[1], edits)
        if unnamed:  # a target with no name: the call as it would read, its names to bind
            self.template = whole
            return named, replacement, None
        return named, replacement, whole

    def _reintroduced(self, item, root, held_of) -> bool:
        """Whether a source replaced in an owner under `root` may be brought back on
        (`_reintroduced`), so a fade naming the targets beside the owner is not Manim's."""
        out, stack, seen = False, [root], set()
        while stack and not out:
            x = stack.pop()
            if id(x) in seen:
                continue
            seen.add(id(x))
            held = held_of(x)
            out = held is not None and held.changed and _reintroduced(self.c, item, held)
            stack.extend(_members_now(x))
        return out

    def _packed(self, item) -> list:
        """The operands `item`'s call wrote, where it packs them into one group of them."""
        got = self.calls.get(id(item))
        mobjects = tuple(getattr(item, "mobjects", ()))
        if got is None or len(mobjects) != 1 or id(_real(mobjects[0])) in got[2]:
            return []
        members = _members_now(mobjects[0])
        return list(members) if all(id(m) in got[2] for m in members) else []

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
    """Whether `name_node` (written at `def_site`) provably names the same object at
    `use_site`: a bare name that resolves, from both lines, to one scope that binds it
    once up to the later line (not by a loop), or a group call of such names
    (`VGroup(t, u)`, written again: a group of the same members, which is what a later
    item draws or moves of it). An attribute or an index is not proof."""
    def plain(n) -> bool:
        if isinstance(n, ast.Name):
            return True
        return (isinstance(n, ast.Call) and isinstance(n.func, ast.Name) and not n.keywords and bool(n.args)
                and all(plain(a) for a in n.args))

    if not plain(name_node) or def_site[0] != use_site[0]:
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


def _replaced_all(text: str, outer, edits: list) -> str:
    """`outer`'s source with each `(inner, replacement)` of `edits` in place."""
    raw = text.encode()
    starts = [0]
    for line in raw.splitlines(keepends=True):
        starts.append(starts[-1] + len(line))

    def at(lineno, col):
        return starts[lineno - 1] + col

    a, b = at(outer.lineno, outer.col_offset), at(outer.end_lineno, outer.end_col_offset)
    out = raw[a:b]
    for inner, replacement in sorted(edits, key=lambda e: (e[0].lineno, e[0].col_offset), reverse=True):
        i, j = at(inner.lineno, inner.col_offset) - a, at(inner.end_lineno, inner.end_col_offset) - a
        out = out[:i] + replacement.encode() + out[j:]
    return out.decode()


def _replaced(text: str, outer, inner, replacement: str) -> str:
    """`outer`'s source with `inner`'s replaced by `replacement`."""
    return _replaced_all(text, outer, [(inner, replacement)])


def _args(item, call) -> dict:
    """`{id(handle): node}` for each argument of `item`'s call that is a handle: positional
    ones bound to the constructor's parameters, read back from the item (`mobjects`, or an
    attribute of the parameter's name), and keywords read the same way."""
    from palladion.mobject.handle import Mobject

    out = _Args()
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

    group = hasattr(item, "animations")  # its positional arguments are animations, not handles
    plain = [a for a in call.args if not isinstance(a, ast.Starred)]
    if not group and params and params[0].kind == inspect.Parameter.VAR_POSITIONAL \
            and len(plain) == len(call.args) > 1 \
            and len(mobjects) == 1 and len(_members_now(mobjects[0])) == len(plain):
        # `FadeOut(g, d)`: the animation packs its arguments into one group of them
        for m, arg in zip(_members_now(mobjects[0]), plain, strict=True):
            if isinstance(m, Mobject):
                out.put(_real(m), arg)
        _keywords(item, call, out)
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
            got = mobjects[n] if n < len(mobjects) and not group else None
        elif p.kind in (inspect.Parameter.POSITIONAL_ONLY, inspect.Parameter.POSITIONAL_OR_KEYWORD):
            got = value(p.name, k, n == 0)
        else:
            break
        k += 1
        if isinstance(got, Mobject):
            out.put(_real(got), arg)
        if p.kind == inspect.Parameter.VAR_POSITIONAL:
            params.insert(n + 1, p)
    _keywords(item, call, out)
    _members_of_groups(out)
    return out


class _Args(dict):
    """`{id(handle): (handle, its first node)}`, and `all`: every node that writes it, in order."""

    def __init__(self):
        super().__init__()
        self.all: dict[int, list] = {}

    def put(self, h, node) -> None:
        self.setdefault(id(h), (h, node))
        self.all.setdefault(id(h), []).append(node)


def _keywords(item, call, out: _Args) -> None:
    from palladion.mobject.handle import Mobject

    for kw in call.keywords:
        got = item.__dict__.get(kw.arg) if kw.arg is not None else None
        if isinstance(got, Mobject):
            out.put(_real(got), kw.value)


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

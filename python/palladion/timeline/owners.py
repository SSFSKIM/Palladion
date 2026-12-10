"""What Manim's owners hold over the timeline, and the refusal of a later use of one that
Manim's clean-up wrote into (C3 V3; owner V3).

After `ReplacementTransform(p, t)` Manim's clean-up (`Scene.replace`) writes `t` into the
first slot where the scene's search finds `p`, so a group `g = VGroup(p, r)` on the scene
holds `t` from then on: a later `FadeOut(g)` takes `t` off. Here a Python handle's
members are what was authored, always: `g` still holds `p`. A scene that names such an
owner after the replacement would draw a picture other than Manim's, so it is refused,
with the facts (the owner, Manim's members of it at the item's start and the replacement
that wrote each, and each node of that structure that draws itself beside its members).
Every refusal here closes on one sentence: a condition, in the author's terms, that is
false whenever the refusal is raised and under which, by the detection's own
definition, it is not; it is no rewrite and no promise of what builds. The author writes
the code.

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
only reads); a fade that also names the targets beside the owner (`FadeOut(g, t)`) is
refused as any other use. An owner Manim did not write into is never refused, nor one
whose members a later replacement put back as authored. Where Manim raises, the items the tree proves after
the raise are not judged (no picture of Manim's exists past it); every other item is. A
scene the model stops in, or may stop in (a play takes TransformMatchingShapes' internal
groups apart, which it does not port), is refused (`ModelStopped`, `_stopped`).
`OrderRefused` from the model is the compile's refusal, unchanged. An author's live read
of such an owner (`.live`, `at_start`, `.always`) is not judged here: it reads the
authored members, as before this table (AD14: the lens head's).

A message names a handle by its class and the line that made it (`_desc`), and an item
by its class and line (a copy by the line that copied it): never by source text the SDK
read or a construct it computed (a name, an argument's text, an index path, a rewritten
call).
"""

from __future__ import annotations

import bisect
from dataclasses import dataclass

from . import scenelist as SL


class OwnerRefused(ValueError):
    """A later use of an owner Manim's clean-up wrote into. `item` is the refused item,
    `site` its line, `owner` the owner, `members` Manim's members of it at the item's
    start; `kind` is "ordered" (`structure`: Manim's members as the message lists them,
    per member `(member, the edges that wrote it, its own structure or None)`),
    "restructure" (the same, where a node on the way to the owner or in Manim's structure
    of it draws itself beside its members: `drawn`), "in_play", "unordered" (`edge`: the
    first replacement in another branch; `edges`: each) or "unfollowed"; `closing` is
    the message's closing sentence (the module's docstring); `root` and `path` are what
    the item names and the member indices from it to the owner."""

    def __init__(self, message: str, *, item, site, owner, members, kind: str = "", closing=None, root=None,
                 path=(), structure=(), drawn=(), edge=None, edges=()):
        super().__init__(message)
        self.item, self.site, self.owner, self.members = item, site, owner, tuple(members)
        self.kind, self.closing, self.root, self.path = kind, closing, root, tuple(path)
        self.edges = list(edges)
        self.structure, self.drawn, self.edge = list(structure), list(drawn), edge


class ModelStopped(OwnerRefused):
    """The model stopped at what it does not port (`scenelist.Unmodelled`:
    TransformMatchingShapes' internal groups, taken apart by a step while its play runs),
    so whether Manim's replace writes into a group the scene names after it is not known
    (`_stopped`). `kind` is the cause: "neighbour" (another item's step, `taker`; `play`
    the item whose play holds the construct), "foreground" (a member of its source in
    the foreground list; `entries` the foreground entries before the timeline it comes
    from), or "internal" (neither: the SDK's defect, with no closing condition)."""

    def __init__(self, message: str, *, item, site, kind: str, closing=None, entries=(), taker=None, play=None):
        super().__init__(message, item=item, site=site, owner=None, members=(), kind=kind, closing=closing)
        self.entries, self.taker, self.play = list(entries), taker, play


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
        self.kept_at: dict = {}  # id(owner) -> the line of the scene call that kept its members apart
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

    def unordered_all(self, item, owner) -> list:
        """Every edit of `owner` the tree leaves unordered against `item`'s start or its
        clean-up, in order."""
        got = self._versions.get(id(owner))
        if got is None or not self._concurrent:
            return []
        order, out = self.scene_list.applied, []
        for kind in ("start", "cleanup"):
            mark = self._mark(item, kind)
            if mark is None:
                continue
            tied = order.anc[mark[1]] | order.desc[mark[1]]
            out += [e for e in got[1][-1][0].edges if e.event != mark[1] and not tied >> e.event & 1
                    and all(e is not x for x in out)]
        return out

    def play_item(self, edge: Edge):
        """The item whose play cleans up with `edge`'s write: the play's own, or the
        replacement's where the play groups Parallel leaves of one length (which end
        together)."""
        play = self.scene_list.applied.events[edge.event].play
        return play.item if play.item is not None else edge.item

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
        out.kept_at = dict(manim.kept_at)
        return out

    def members(h) -> tuple:
        return tuple(manim.of(h)) if id(h) in manim.members else _members_now(h)

    sl = SL.SceneList(list(manim.mobjects), list(manim.foreground), members=members)
    marks: dict = {}
    stopped = None
    try:
        SL.run(sl, plays, fps=float(scene.frame_rate), marks=marks, name=_desc)
    except (SL.ManimRaises, SL.Unmodelled) as e:
        stopped = e
    return Owners(sl, marks, stopped)


# -- the refusal ---------------------------------------------------------------------------
def refuse(compiler) -> None:
    """The refusal (the module's docstring), raising `OwnerRefused` at the first item, in
    authored order, that uses an owner Manim wrote into."""
    owners: Owners = compiler.owners
    if owners.unfollowed:
        raise _unfollowed(owners.unfollowed[0], owners.kept_at.get(id(owners.unfollowed[0])))
    if isinstance(owners.stopped, SL.Unmodelled):
        raise _stopped(compiler, owners.stopped)
    if not owners:
        return
    from .composition import AnimationGroup

    edited = set(owners._versions)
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
                return held is not None and held.changed

            hit = _reach(operands, hits)
            if hit is None:
                continue
            root, role, path, owner = hit
            if owners.unordered(item, owner, kind) is not None:
                raise _unordered(item, root, role, path, owner, owners.unordered_all(item, owner))
            held, before = owners.held(item, owner, kind), owners.held(item, owner)
            held_of = lambda h, kind=kind: owners.held(item, h, kind)  # noqa: E731
            if kind == "cleanup" and not (before is not None and before.changed):
                raise _in_play(item, root, role, path, held, before, owners.play_item)
            raise _later(item, root, role, path, held, held_of)


def _unfollowed(owner, kept_at) -> OwnerRefused:
    """An owner whose members Manim keeps apart from the SDK's (its replace, or the SDK's,
    edited them before the timeline), edited after by the author in a way the model cannot
    follow: Manim makes the edit on its own members, and which edit it was is not known.
    The detection: an edit of its members logged as none of Manim's four member edits
    (`scene._ManimLists.of`)."""
    text, call = _desc(owner), (f"the scene call at {_site(kept_at)}" if kept_at else "a scene call")
    closing = (f"Every edit of the members of {text} after {call} is made by one of those four methods.")
    return OwnerRefused(
        f"{call[0].upper() + call[1:]} left {text}, in Manim, holding other members than the SDK's (Manim's replace "
        f"writes into its own lists), and its members were edited after that call in a way the model cannot follow. "
        f"Manim makes an edit on its own members, and the model follows one made by add, add_to_back, insert and "
        f"remove, each of which says which edit it is; this one was made another way (through the members list, or "
        f"by another method), which does not. {closing}",
        item=None, site=("", 0), owner=owner, members=(), kind="unfollowed", closing=closing)


def _stopped(compiler, e: SL.Unmodelled) -> ModelStopped:
    """The refusal of a scene the model stops in: closed by default, as nothing after the
    stop is judged. It names the construct and the step that takes its groups apart, and
    closes on the condition under which that step is not met.

    The causes are closed. A TransformMatchingShapes' internal groups are on Manim's list
    only while its play runs (its clean-up takes them off before anything else can, and a
    Succession's members are cleaned up only at its end), and Manim takes an entry of its
    list apart only where a step restructures the list around an object in the entry's
    family (an add, a remove) or a replace takes an object out of it. While the play
    runs, such a step is either another item's (a neighbour: an animation of the same
    play, a member of the same animation group, or of a play the tree leaves unordered
    against it or runs beside it), or the construct's own add, which (as every add) puts
    the foreground list back on top: that takes its groups apart only through a member of
    its source the foreground holds. So: a neighbour, whose step no longer falls in the
    construct's play where the tree orders the two (`SL.structure_orders`: the
    neighbour's events then all come before that play begins or after it ends); and a
    foreground member, which no add meets where no foreground entry before the timeline
    holds (then or at the stop, through Manim's replacements) a member of the source, as
    the foreground list gains nothing during the timeline but what its entries hold or a
    replacement writes in place of it (`SL._origins`). A step of neither kind (or of both
    at once) is refused as the SDK's defect."""
    construct = getattr(e, "construct", None)
    item = getattr(construct, "item", None)
    ev = getattr(e, "event", None)
    at = getattr(getattr(ev, "play", None), "item", None)
    site = item.site if item is not None else at.site if at is not None else ("", 0)
    what = f"the {_cls(item)} at {_site(item)}" if item is not None else "a TransformMatchingShapes"
    doing, phase = getattr(e, "cause", (None, ""))
    own = doing is not None and (doing is construct or any(a is construct for a in SL._all_animations([doing]))
                                 or any(a is doing for a in SL._all_animations([construct])))
    taker = getattr(doing, "item", None) if doing is not None and not own else None
    if doing is None:
        cause = "a step of the play"
    elif own:
        cause = f"its own {phase}"
    elif taker is not None:
        cause = f"the {phase} of the {_cls(taker)} at {_site(taker)}"
    else:
        cause = f"the {phase} of a play beside it"
    fg = list(getattr(e, "foreground", ()))
    meet = getattr(e, "meet", None)
    other = None if meet is None else meet - getattr(e, "fg_ids", set())
    lead = f"Manim's internal groups of {what} depend on shape matching, which the model of Manim's scene lists does " \
           "not port, and "
    stop = "So the model stops there, and whether Manim's replace writes into a group this scene names after it is " \
           "not known."
    origins = list(getattr(e, "origins", None) or ())
    if fg and not other and origins:
        listed = _and([_desc(m) for m in fg])
        named = _and([_desc(x) for x in origins])
        one = len(origins) == 1
        closing = (f"{named[0].upper() + named[1:]} is not in the scene's foreground list when its timeline begins."
                   if one else f"None of {named} is in the scene's foreground list when its timeline begins.")
        return ModelStopped(
            f"{lead}{cause} takes them apart, where {listed} of its source {'is' if len(fg) == 1 else 'are'} in the "
            f"foreground list (Manim puts the foreground back on top at every add, taking it out of the groups that "
            f"hold it). Before the timeline the foreground list holds {named}, whose "
            f"{'family holds' if one else 'families hold'}, then or at that add, a member of the source or what "
            f"Manim's replacements put one in place of. {stop} {closing}",
            item=item, site=site, kind="foreground", closing=closing, entries=origins)
    play = getattr(e, "play", None)
    holder = getattr(play, "item", None) or item
    if not fg and taker is not None and item is not None and holder is not None:
        takes = "may take them apart, in an order the solve decides" if getattr(e, "possible", False) \
            else "takes them apart"
        inside = "" if holder is item else f" (its play is the {_cls(holder)} at {_site(holder)})"
        closing = SL.structure_orders(f"the {_cls(taker)} at {_site(taker)}", f"the {_cls(holder)} at {_site(holder)}")
        return ModelStopped(f"{lead}{cause} {takes}, while the play of {what} runs{inside}: its groups are on "
                            f"Manim's list until that play's clean-up. {stop} {closing}",
                            item=item, site=site, kind="neighbour", closing=closing, taker=taker, play=holder)
    return ModelStopped(
        f"internal: {lead}{cause} takes them apart, a step that is neither another item's beside it nor an add "
        "through a member of its source the foreground holds, the two kinds this refusal states a condition for. "
        "The scene is refused; this is a defect of the SDK: report it with this scene.",
        item=item, site=site, kind="internal")


def _and(parts: list) -> str:
    return parts[0] if len(parts) == 1 else ", ".join(parts[:-1]) + " and " + parts[-1]


def _real(h):
    """A view's handle (`.animate`'s, `.live`'s), else `h`."""
    return h.__dict__.get("_real", h)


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


# -- messages: a handle by its class and the line that made it, an item by its class and line
def _site(x) -> str:
    site = x if isinstance(x, tuple) else getattr(x, "site", None)
    return f"{site[0]}:{site[1]}" if site is not None and site[1] > 0 else "an unknown line"


def _cls(item) -> str:
    return type(item).__name__ if not hasattr(item, "_calls") else ".animate"


def made_at(h):
    """The line that made handle `h` (its node's, a group's own, or a selection's), else None."""
    node = getattr(h, "node", None)
    site = getattr(node, "site", None) if node is not None else h.__dict__.get("_made_at", h.__dict__.get("_site"))
    return site if site is not None and site[1] > 0 else None


def _desc(h) -> str:
    """`h` as a message names it: its class and the line that made it."""
    if isinstance(h, SL.Made):
        return SL._made_text(h) or f"a {h.kind} Manim makes"
    site = made_at(h)
    if site is not None:
        return f"the {type(h).__name__} made at {site[0]}:{site[1]}"
    return f"a {type(h).__name__} made at an unknown line"


def _chain(owner, m, edges) -> list:
    """The edges that wrote `m` into its slot of `owner`, first to last."""
    run, want = [], m
    for e in reversed(edges):
        if e.owner is owner and e.index is not None and e.target is want:
            run.append(e)
            want = e.source
    return list(reversed(run))


def _structure(held: Held, held_of, depth: int = 0) -> tuple[str, list, list]:
    """Manim's members of `held.owner` as the message lists them, as data (per member
    `(member, the edges that wrote it, its own structure where Manim wrote into it too)`),
    and the members of that structure, at any depth, that Manim wrote into and that draw
    themselves beside their members."""
    parts, data, drawn = [], [], []
    for m in held.members:
        text, run = _desc(m), _chain(held.owner, m, held.edges)
        if len(run) == 1:
            text += f" (which the {_cls(run[0].item)} at {_site(run[0].item)} wrote in place of {_desc(run[0].source)})"
        elif run:
            sites = ", ".join(_site(e.item) for e in run)
            text += f" (which the replacements at {sites} wrote in turn in place of {_desc(run[0].source)})"
        inner = held_of(m) if depth < 8 else None
        sub = None
        if inner is not None and inner.changed:
            sub_text, sub, inside = _structure(inner, held_of, depth + 1)
            itself = _draws_itself(m)
            if itself:
                drawn.append(m)
            drawn += inside
            text += (f", which Manim's clean-up changed too, which {'draws itself beside its members and ' if itself else ''}"
                     f"holds {sub_text}")
        elif _draws_itself(m) and _members_now(m):
            text += ", which draws itself beside its members"
        parts.append(text)
        data.append((m, tuple(run), sub))
    return "[" + "; ".join(parts) + "]", data, drawn


def _taken(held: Held) -> str:
    out = [f" (the {_cls(e.item)} at {_site(e.item)} took {_desc(e.target)} out of it, as Manim's replace takes its "
           "target out of each list it searches)" for e in held.edges if e.index is None]
    return "".join(out)


def _lead(item, root, role, path, owner) -> str:
    """"FadeOut at f:L names, as its subject, the VGroup made at f:L," (or within what)."""
    head = f"The {_cls(item)} at {_site(item)} names"
    if not path:
        return f"{head}, as {role}, {_desc(owner)}"
    return f"{head}, within {role} ({_desc(root)}), {_desc(owner)}"


def _path(root, path) -> list:
    out, h = [root], root
    for i in path:
        h = _members_now(h)[i]
        out.append(h)
    return out


def _names_closing(item, owner) -> str:
    """The closing sentence of an owner refusal raised because `item` reaches `owner`:
    the detection (`_reach`) walks what the item names and, at any depth, the members
    the SDK's handles hold, so where neither reaches the owner it is not met."""
    return (f"The {_cls(item)} at {_site(item)} names neither {_desc(owner)} nor any handle that holds it among its "
            "members, at any depth.")


def _later(item, root, role, path, held: Held, held_of) -> OwnerRefused:
    owner = held.owner
    listed, data, inside = _structure(held, held_of)
    on_path = [h for h in _path(root, path) if _draws_itself(h)]
    drawn = on_path + [h for h in inside if all(h is not x for x in on_path)]
    msg = (f"{_lead(item, root, role, path, owner)}, whose members Manim's clean-up changed before it starts"
           f"{_taken(held)}. At its start, in Manim, {_desc(owner)} holds {listed}, while the SDK's holds what was "
           "authored (a handle's members never change).")
    if drawn:
        which = _and([_desc(h) for h in drawn])
        one = len(drawn) == 1
        msg += (f" {which[0].upper() + which[1:]} {'draws itself' if one else 'each draw themselves'} beside "
                f"{'its' if one else 'their'} members, which Manim changed, so no group of members stands for "
                f"{'it' if one else 'any of them'}.")
    closing = _names_closing(item, owner)
    return OwnerRefused(f"{msg} {closing}", item=item, site=item.site, owner=owner, members=held.members,
                        kind="restructure" if drawn else "ordered", closing=closing, root=root, path=path,
                        structure=data, drawn=drawn)


def _in_play(item, root, role, path, held: Held, before: Held | None, play_item) -> OwnerRefused:
    """The detection: the owner is as authored at the item's start and changed by its
    clean-up, so a write the tree puts after its start (an unordered one is `_unordered`'s)
    comes from a play's clean-up before the item's; where the item begins after each such
    play ends, the owner is changed by its start instead."""
    owner = held.owner
    done = len(before.edges) if before is not None else 0
    edges = list(held.edges[done:])
    by = _and([f"the {_cls(e.item)} at {_site(e.item)}" for e in edges])
    plays: list = []
    for e in edges:
        p = play_item(e)
        if all(p is not x for x in plays):
            plays.append(p)
    named = _and([f"the {_cls(p)} at {_site(p)}" for p in plays])
    closing = f"The {_cls(item)} at {_site(item)} begins after {named} {'ends' if len(plays) == 1 else 'end'}."
    msg = (f"{_lead(item, root, role, path, owner)}, which its clean-up takes off at the end of its play. Before "
           f"that clean-up, the clean-up of {named} writes into it ({by} changing its members: Manim's replacements "
           f"write when the play holding them cleans up), so Manim's clean-up of this {_cls(item)} takes off what "
           f"{_desc(owner)} holds by then, while here it takes off what was authored. {closing}")
    return OwnerRefused(msg, item=item, site=item.site, owner=owner, members=held.members, kind="in_play",
                        closing=closing, root=root, path=path)


def _unordered(item, root, role, path, owner, edges: list) -> OwnerRefused:
    """The detection: an edit of the owner the tree leaves unordered against the item's
    start or clean-up (`Owners.unordered`); where the tree orders the item against every
    replacement that makes one (`SL.structure_orders`), each is tied to both."""
    reps: list = []
    for e in edges:
        if all(e.item is not x for x in reps):
            reps.append(e.item)
    them = _and([f"the {_cls(r)} at {_site(r)}" for r in reps])
    this = f"the {_cls(item)} at {_site(item)}"
    closing = SL.structure_orders(this, them) if len(reps) == 1 else \
        f"The timeline's structure orders {this} against each of {them}, one wholly before the other."
    msg = (f"{_lead(item, root, role, path, owner)}, whose members Manim's clean-up of {them} changes: the tree "
           f"leaves the order of {'that replacement' if len(reps) == 1 else 'those replacements'} against this "
           f"{_cls(item)} to the solve, and in Manim {_desc(owner)} holds other members after "
           f"{'it' if len(reps) == 1 else 'each'} than before. {closing}")
    return OwnerRefused(msg, item=item, site=item.site, owner=owner, members=(), kind="unordered", closing=closing,
                        root=root, path=path, edge=edges[0], edges=edges)


def _draws_itself(h) -> bool:
    """Whether `h` draws something of its own beside its members (`Square().add(p, r)`)."""
    try:
        return bool(h._has_own_points() and not h._owns_members())
    except (AttributeError, TypeError):
        return False

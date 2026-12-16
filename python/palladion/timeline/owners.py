"""What Manim's owners hold over the timeline, and the refusal of a later use of one that
Manim's clean-up wrote into (C3 V3; owner V3).

After `ReplacementTransform(p, t)` Manim's clean-up (`Scene.replace`) writes `t` into the
first slot where the scene's search finds `p`, so a group `g = VGroup(p, r)` on the scene
holds `t` from then on: a later `FadeOut(g)` takes `t` off. Here a Python handle's
members are what was authored, always: `g` still holds `p`. A scene that names such an
owner after the replacement would draw a picture other than Manim's, so it is refused.
A refusal states the facts: the owner, the item, and the replacements that wrote into the
owner, each by class and line. A later use (`_later`, kinds "ordered" and "restructure")
also states a remedy, after `REMEDY` (`_remedy`), concrete only where it is proved: in
place of what the item names, a new group holding Manim's members of it in Manim's order,
each node Manim changed (or one holding such a node) written likewise as a new group of
its authored class in its place and any other object named whole (`_tree`), so an item
that reads its operand's members (Swap's centres, a lagged map's stagger) reads what
Manim's reads. Elsewhere it states the rule and names no object Manim holds (`_rule`):
where a node on the way draws a shape of its own (no group stands for it; the rule leads
with making it a VGroup led by a new shape) or no new group rebuilds it, where an object
the text would name shares its class and line with another nearby (made in a loop), where
an edit inside the operands is unordered against the item, where the subject may be the
item's own group of its arguments, and for a Remove (what Manim's `Scene.remove` takes off
depends on its lists at that point, which the table does not keep). The other kinds state the facts
alone for now (#2). The author writes the code.

**The table** (`table`, once per compile, and only where an item can write into a list,
`scenelist.may_replace`). The timeline as authored is played through the port of Manim's
scene lists (`scenelist.py`) from Manim's list as the scene's `add` and `remove` left it
(`Scene._manim`: Manim's own lists, and the members its replace edited before the
timeline; Manim dissolves an owner the SDK keeps whole), V5's `Remove` between two plays
as Manim's `Scene.remove` there (`_instant_removes`). `Owners` keeps, per timeline item (the compile's: a wrapper's stand-in), an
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
    of it has a drawing of its own: `drawn`), "in_play", "unordered" (`edge`: the first
    replacement whose order against it the model cannot establish; `edges`: each) or
    "unfollowed"; `root` and `path` are what the item names and the member indices from
    it to the owner."""

    def __init__(self, message: str, *, item, site, owner, members, kind: str = "", root=None,
                 path=(), structure=(), drawn=(), edge=None, edges=()):
        super().__init__(message)
        self.item, self.site, self.owner, self.members = item, site, owner, tuple(members)
        self.kind, self.root, self.path = kind, root, tuple(path)
        self.edges = list(edges)
        self.structure, self.drawn, self.edge = list(structure), list(drawn), edge


class ModelStopped(OwnerRefused):
    """The model stopped at what it does not port (`scenelist.Unmodelled`:
    TransformMatchingShapes' internal groups, taken apart by a step while its play runs),
    so whether Manim's replace writes into a group the scene names after it is not known
    (`_stopped`). `kind` is the cause: "neighbour" (another item's step, `taker`; `play`
    the item whose play holds the construct), "foreground" (a member of its source in
    the foreground list; `entries` the foreground entries before the timeline it comes
    from), "internal" (neither: the SDK's defect), or "unported" (a play of a kind the
    model does not port, `scenelist.Unported`; `guard` names the kind)."""

    def __init__(self, message: str, *, item, site, kind: str, entries=(), taker=None, play=None):
        super().__init__(message, item=item, site=site, owner=None, members=(), kind=kind)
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
    # the items' own flags, as the base read them: stage A leaves the default path as it was (AD17)
    solved = compiler.model_frames()  # the build's solved frames, where the compile read them (the solve page)
    plays = _instant_removes(root, SL.from_timeline(root, compiler.core.frame, classify=SL.own_flags, solved=solved))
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
    try:
        SL.run(sl, plays, fps=float(scene.frame_rate), marks=marks, name=_desc, guard=True, solved=solved)
    except (SL.ManimRaises, SL.Unmodelled) as e:
        stopped = e
    return Owners(sl, marks, stopped)


def _instant_removes(root, plays):
    """`plays` with each V5 `Remove` the scene's root `Sequential` `root` holds directly,
    unanchored, played as Manim's `Scene.remove` between plays (`SL.SceneRemove`), as the
    model's verdicts play it, where a play of it would first add a subject the lists do not
    hold (dissolving a listed owner holding it) and take it off at its clean-up; every other
    play as given. The root's own children are read before `from_timeline` lowers them: a
    Remove under a `Parallel` of one play or a wrapper's stand-in also comes out as a play of
    the root's `Seq`, and is no instant between plays (its placement is refused at its plan)."""
    from .animation import Sequential, played

    root = played(root)
    if not isinstance(root, Sequential) or not isinstance(plays, SL.Seq):
        return plays
    instants = {id(c) for c in root.items if SL.is_scene_remove(c, True)}
    plays.children = [SL.Play(SL.SceneRemove(k.item.mobject, item=k.item, label=getattr(k.item, "key", None)),
                              item=k.item)
                      if isinstance(k, SL.Play) and k.item is not None and id(k.item) in instants else k
                      for k in plays.children]
    return plays


# -- the refusal ---------------------------------------------------------------------------
def refuse(compiler) -> None:
    """The refusal (the module's docstring), raising `OwnerRefused` at the first item, in
    authored order, that uses an owner Manim wrote into."""
    owners: Owners = compiler.owners
    if owners.unfollowed:
        raise _unfollowed(owners.unfollowed[0])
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
            # another root the item names that Manim changed too: one remedy cannot write both
            roots = {id(r) for r, _ in operands if _reach([(r, "")], hits) is not None}
            if owners.unordered(item, owner, kind) is not None:
                raise _unordered(item, root, role, path, owner, owners.unordered_all(item, owner))
            held, before = owners.held(item, owner, kind), owners.held(item, owner)
            held_of = lambda h, kind=kind: owners.held(item, h, kind)  # noqa: E731
            if kind == "cleanup" and not (before is not None and before.changed):
                raise _in_play(item, root, role, path, held, before, owners.play_item)
            unordered_of = lambda h, kind=kind: (  # noqa: E731
                owners.unordered_all(item, h) if owners.unordered(item, h, kind) is not None else [])
            raise _later(item, root, role, path, held, held_of, compiler, unordered_of, len(roots) > 1)


def _unfollowed(owner) -> OwnerRefused:
    """An owner whose members Manim tracks apart from the SDK's (its replace, or the SDK's,
    edited them before the timeline), edited after by the author in a way the model cannot
    follow: Manim makes the edit on its own members, and which edit it was is not known."""
    text = _desc(owner)
    return OwnerRefused(
        f"Manim's member list of {text} is tracked apart from the SDK's (Manim's replace writes into its own lists), "
        f"and its members were edited in a way the model cannot follow. Manim makes "
        f"an edit on its own members, and the model follows one made by add, add_to_back, insert and remove, each of "
        f"which says which edit it is; this one was made another way (through the members list, or by another "
        f"method), which does not.",
        item=None, site=("", 0), owner=owner, members=(), kind="unfollowed")


def _stopped(compiler, e: SL.Unmodelled) -> ModelStopped:
    """The refusal of a scene the model stops in: closed by default, as nothing after the
    stop is judged. It names the construct and the step that takes its groups apart.

    The causes are closed. A TransformMatchingShapes' internal groups are on Manim's list
    only while its play runs (its clean-up takes them off before anything else can, and a
    Succession's members are cleaned up only at its end), and Manim takes an entry of its
    list apart only where a step restructures the list around an object in the entry's
    family (an add, a remove) or a replace takes an object out of it. While the play
    runs, such a step is either another item's (a neighbour: an animation of the same
    play, a member of the same animation group, or of a play the tree leaves unordered
    against it or runs beside it), or the construct's own add, which (as every add) puts
    the foreground list back on top: that takes its groups apart only through a member of
    its source the foreground holds. So: a neighbour, named with the play that holds the
    construct; and a foreground member, named with the foreground entries before the
    timeline it comes from (`SL._origins`: the foreground list gains nothing during the
    timeline but what its entries hold or a replacement writes in place of it). A step of
    neither kind (or of both at once) is refused as the SDK's defect."""
    if getattr(e, "unported", None) is not None:
        return _unported(e.unported)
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
        named = _and([_desc(x) for x in origins])
        one = len(origins) == 1
        return ModelStopped(
            f"{lead}{cause} takes them apart. Before the timeline the foreground list holds {named}, whose "
            f"{'family holds' if one else 'families hold'}, then or at that add, a member of the source or what "
            f"Manim's replacements put one in place of. {stop}",
            item=item, site=site, kind="foreground", entries=origins)
    play = getattr(e, "play", None)
    holder = getattr(play, "item", None) or item
    if not fg and taker is not None and item is not None and holder is not None:
        inside = "" if holder is item else f" (its play is the {_cls(holder)} at {_site(holder)})"
        if getattr(e, "possible", False):
            takes = (f"may take them apart while the play of {what} runs{inside}: the model cannot establish their "
                     "order from the timeline's structure, and")
        else:
            takes = f"takes them apart while the play of {what} runs{inside}, and"
        return ModelStopped(f"{lead}{cause} {takes} its groups are on Manim's list until that play's clean-up. {stop}",
                            item=item, site=site, kind="neighbour", taker=taker, play=holder)
    return ModelStopped(
        f"internal: {lead}{cause} takes them apart, a step that is neither another item's beside it nor an add "
        "through a member of its source the foreground holds. "
        "The scene is refused; this is a defect of the SDK: report it with this scene.",
        item=item, site=site, kind="internal")


def _unported(u: SL.Unported) -> ModelStopped:
    """The refusal of a step the model does not port (`scenelist.Unported`): the facts its
    detection records, by kind."""
    item, d = u.item, u.data
    it = f"the {_cls(item)} at {_site(item)}" if item is not None else "a play"
    no = "which the model of Manim's scene lists does not port"

    def who(by) -> str:
        return f"the {_cls(by)} at {_site(by)}" if by is not None else "a step of a play"

    if u.kind == "unwrite":
        # Facts that hold whichever way Manim searches its lists: which list a replace reaches,
        # and what it does there, depend on the reversed order, which the model does not follow.
        how, *what = d["edit"]
        doing = f"takes {_desc(what[0])} apart" if how == "split" else "calls Manim's replace"
        fact = (f"{it} plays {_desc(d['subject'])}, and Manim reverses the member lists of its family from its begin "
                f"to its finish; between the two {who(d['by'])} {doing}, {no} while those lists are reversed")
    elif u.kind == "padding":
        owner = _desc(d["owner"])
        doing = {"write": f"writes into the members of {owner}", "split": f"takes {owner} apart",
                 "group": f"makes a group of {owner}'s members",
                 "match": f"sorts the parts of {owner}'s family into groups"}[d["how"]]
        fact = (f"{it} plays from {_desc(d['source'])} to {_desc(d['target'])}, and Manim's alignment in that play can "
                f"change the members of {owner}'s family, {no}; {who(d['by'])}"
                f"{', in another play,' if d['other_play'] else ''} {doing}")
    elif u.kind == "self_containing":
        owner = _desc(d["owner"])
        fact = (f"{it} writes {_desc(d['target'])} in place of {_desc(d['source'])} in the members of {owner}, and "
                f"the family of {_desc(d['target'])} holds {owner}: {owner}'s family then holds itself, and Manim "
                f"raises at its next walk of that family (a RecursionError)")
    else:
        fact = f"{it} is of a kind the model of Manim's scene lists does not port ({u.kind})"
    stop = "So the model stops there, and whether Manim's replace writes into a group this scene names after it is " \
           "not known."
    out = ModelStopped(f"{fact[0].upper()}{fact[1:]}. {stop}", item=item,
                       site=getattr(item, "site", ("", 0)) if item is not None else ("", 0), kind="unported")
    out.guard = u.kind
    return out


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


def _structure(held: Held, held_of, depth: int = 0) -> tuple[list, list]:
    """Manim's members of `held.owner` as data (per member `(member, the edges that wrote
    it, its own structure where Manim wrote into it too)`), and the members of that
    structure, at any depth, that Manim wrote into and that draw something of their own
    (`_draws_itself`). No message states them."""
    data, drawn = [], []
    for m in held.members:
        run = _chain(held.owner, m, held.edges)
        inner = held_of(m) if depth < 8 else None
        sub = None
        if inner is not None and inner.changed:
            sub, inside = _structure(inner, held_of, depth + 1)
            if _draws_itself(m):
                drawn.append(m)
            drawn += inside
        data.append((m, tuple(run), sub))
    return data, drawn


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


def _later(item, root, role, path, held: Held, held_of, compiler=None, unordered_of=None,
           several: bool = False) -> OwnerRefused:
    owner = held.owner
    data, inside = _structure(held, held_of)
    on_path = [h for h in _path(root, path) if _draws_itself(h)]
    drawn = on_path + [h for h in inside if all(h is not x for x in on_path)]
    msg = (f"{_lead(item, root, role, path, owner)}, whose members Manim's clean-up changed before it starts (this "
           f"build keeps them as authored){_taken(held)}.{REMEDY}"
           f"{_remedy(item, root, role, held, held_of, compiler, unordered_of, several)}.")
    return OwnerRefused(msg, item=item, site=item.site, owner=owner, members=held.members,
                        kind="restructure" if drawn else "ordered", root=root, path=path, structure=data, drawn=drawn)


REMEDY = " To match Manim here: "  # where a message's facts end and its remedy begins


class _NoTree(Exception):
    """Manim's structure of what an item names has a cycle: no group can be written for it."""


def _tree(root, held: Held, held_of):
    """Manim's structure, at the item, of what it names: `("whole", h)` for an object whose
    family Manim's replace left as authored, else `("group", h, [children])` for a node Manim
    changed or one holding such a node at any depth, its children Manim's members of it in
    Manim's order. Returns the tree, the nodes expanded, their replacement edges, and those
    of them that draw a shape of their own."""
    def manim_of(h):
        got = held if h is held.owner else held_of(h)
        return got if got is not None and got.changed else None

    def members_of(h):
        got = manim_of(h)
        return got.members if got is not None else _members_now(h)

    below: dict = {}

    def needs(h, stack=frozenset()) -> bool:
        if id(h) in below:
            return below[id(h)]
        if id(h) in stack:
            raise _NoTree
        below[id(h)] = got = manim_of(h) is not None or any(needs(m, stack | {id(h)}) for m in members_of(h))
        return got

    expanded, edges, drawn = [], [], []

    def walk(h, stack=frozenset()):
        if id(h) in stack:
            raise _NoTree
        if not needs(h):
            return ("whole", h)
        got = manim_of(h)
        expanded.append(h)
        edges.extend(got.edges if got is not None else ())
        if _draws_itself(h):
            drawn.append(h)
        return ("group", h, [walk(m, stack | {id(h)}) for m in members_of(h)])

    return walk(root), expanded, edges, drawn


def _family_of(hs) -> list:
    out, seen, stack = [], set(), list(hs)
    while stack:
        h = stack.pop()
        if id(h) in seen:
            continue
        seen.add(id(h))
        out.append(h)
        stack.extend(_members_now(h) if not isinstance(h, SL.Made) else h.members)
    return out


def _remedy(item, root, role, held: Held, held_of, compiler=None, unordered_of=None, several: bool = False) -> str:
    """The remedy of `_later` (the module's docstring). Concrete where it is proved: in place
    of what the item names, a new group with Manim's members of it in Manim's order, a node
    Manim changed (or one holding such a node) written likewise as a new group in its place
    and any other object named whole, each new group of its authored class (a Group places
    by all its points, a VGroup by its anchors), so an item that reads the operand's members
    (Swap's centres, a lagged map's stagger) reads what Manim's reads. Rule text otherwise:
    where a node on the way draws a shape of its own (no group stands for it) or is of a
    class no new group rebuilds; where an object named shares its class and line with
    another nearby (made in a loop); where an edit anywhere the operands reach, as authored
    or as Manim holds them, is unordered against the item (the members are then one
    linearization's: the rule names those edits and decides their order first); where
    the subject may be the item's own group of its arguments, which no identity proves; for
    a Remove (what Manim's `Scene.remove` takes off depends on its lists at that point, which
    the table does not keep); where the item names another object Manim changed too
    (`several`: one remedy would leave it as authored); and where the structure has a cycle."""
    from palladion.animation import Remove

    # An item that takes its subjects as arguments of their own groups them itself (Manim's
    # `Group(*mobjects)`): the remedy is per argument, never to that group.
    own = _wrapper(item, root)
    operands = list(_members_now(root)) if own else [root]
    trees, expanded, edges, drawn = [], [], [], []
    try:
        for x in operands:
            t, ex, es, dr = _tree(x, held, held_of)
            if t[0] == "group":
                trees.append((x, t))
                expanded += ex
                edges += es
                drawn += dr
    except _NoTree:
        trees, edges = None, list(held.edges)
    named = [e for e in edges if e.index is not None]
    taken = [e for e in edges if e.index is None]
    ambiguous = False
    if trees:
        # everything the author could read a class and line as: the scene's handles and their
        # families, what the item names, and each replacement's two ends
        scope = list(compiler._declaring_handles()) if compiler is not None else []
        world = _family_of([*scope, root, *expanded, *[e.source for e in edges], *[e.target for e in edges]])
        descs: dict = {}
        for h in world:
            descs.setdefault(_desc(h), set()).add(id(h))
        wholes, stack = [x for x, _ in trees], [t for _, t in trees]
        while stack:  # the objects the text would name: each operand replaced and each object named whole
            t = stack.pop()
            if t[0] == "whole":
                wholes.append(t[1])
            else:
                stack.extend(t[2])
        ambiguous = any(len(descs.get(_desc(h), ())) > 1 for h in wholes)
    # An edit whose order against the item the tree leaves undecided, anywhere Manim's members
    # or the authored ones reach (each node the trees render, each replacement's two ends and
    # their families): the trees are one linearization's, so no edit is substituted.
    rendered, stack = [], [t for _, t in trees or ()]
    while stack:
        t = stack.pop()
        rendered.append(t[1])
        if t[0] == "group":
            stack.extend(t[2])
    reach = _family_of([*operands, *expanded, *rendered, *[e.source for e in edges], *[e.target for e in edges]])
    unknown: list = []
    for h in reach if unordered_of is not None else ():
        for e in unordered_of(h):
            if all(e.item is not x for x in unknown):
                unknown.append(e.item)
    unproved = own is None or not all(_rebuilt(t) for _, t in trees or ())
    if not trees or drawn or ambiguous or unproved or unknown or several or isinstance(item, Remove):
        subject = next((x for x in operands if any(h is held.owner for h in _family_of([x]))), root)
        return _rule(item, subject, drawn, named, taken, ambiguous, unknown, several)

    def text(t) -> tuple[str, bool]:
        if t[0] == "whole":
            h = t[1]
            by = [e for e in named if e.target is h]
            return (_desc(h) + (f" (the target of the {_cls(by[-1].item)} at {_site(by[-1].item)})" if by else ""),
                    bool(getattr(h, "_VECTOR", False)))
        cls = type(t[1]).__name__  # its authored class (`_rebuilt`)
        parts = [text(c) for c in t[2]]
        if not parts:
            return f"a new empty {cls}", True
        return f"a new {cls} of ({', '.join(x for x, _ in parts)})", cls == "VGroup"

    return "; ".join(f"in place of {_desc(x)}, name {text(t)[0]}, as Manim holds it there by then" for x, t in trees)


def _rebuilt(t) -> bool:
    """Whether a new group of each changed node's authored class rebuilds `_tree`'s `t`
    exactly: every node expanded the SDK's own Group or VGroup, by identity (another class,
    a subclass included, is no plain group of its members), its members each held once, a
    VGroup's all vector ones, and an empty node a VGroup (Manim 0.20.1 plays
    `FadeOut(VGroup())`; an empty Group's use has no record)."""
    from palladion.mobject.collection import Group, VGroup

    if t[0] == "whole":
        return True
    cls = type(t[1])
    if (cls is not Group and cls is not VGroup) or (not t[2] and cls is not VGroup):
        return False  # by identity: a subclass may place or hold its members otherwise
    if len({id(c[1]) for c in t[2]}) != len(t[2]):
        return False  # a repeated member: a new group's `add` keeps one of each
    if cls is VGroup and not all(type(c[1]) is VGroup if c[0] == "group" else getattr(c[1], "_VECTOR", False)
                                 for c in t[2]):
        return False
    return all(_rebuilt(c) for c in t[2])


def _wrapper(item, root) -> bool | None:
    """Whether `root` is the group an item that takes its subjects as arguments of their own
    made of them (Manim's `Group(*mobjects)`): True where an identity proves it (a
    `CyclicReplace`'s `group`; a `Remove` of several subjects, none of them `root`), False
    where `root` cannot be (not a Group made at the item's line by a class taking
    `*mobjects`, or one of the subjects as given), None otherwise (a fade's `Group(*mobjects)`
    keeps no record of its arguments, so a Group the author made on that line reads alike)."""
    import inspect

    from palladion.animation.transform import CyclicReplace

    site, at = made_at(root), getattr(item, "site", None)
    from palladion.mobject.collection import Group

    if type(root) is not Group or site is None or at is None or tuple(site[:2]) != tuple(at[:2]):
        return False
    try:
        params = list(inspect.signature(type(item).__init__).parameters.values())[1:]
    except (TypeError, ValueError):
        return False
    if not params or params[0].kind is not inspect.Parameter.VAR_POSITIONAL:
        return False
    if isinstance(item, CyclicReplace):
        return item.group is root
    given = getattr(item, "_subjects_given", None)
    if given is not None:
        return len(given) > 1 and all(root is not a for a in given)
    return None


def _rule(item, root, drawn, named, taken, ambiguous, unknown=(), several: bool = False) -> str:
    """The remedy as a rule, naming no object Manim holds (`_remedy`). With edits whose order
    against the item is undecided (`unknown`, their items), no edit is substituted: the
    rule decides the order first."""
    from palladion.animation import Remove

    def items(es) -> str:
        return _and(list(dict.fromkeys(f"the {_cls(e.item)} at {_site(e.item)}" for e in es)))

    change = "its members as authored"
    if named:
        change += f", with the target of {items(named)} in each source's place"
    if taken:
        change += f", without what {items(taken)} took out of it"
    out = ""
    if drawn:
        out = "first, " + "; ".join(
            f"where {_desc(h)} is made, make it a VGroup whose first member is a new {type(h).__name__} with no "
            f"members, followed by its members (the {type(h).__name__} draws a shape of its own, which no group of "
            "its members holds)" for h in drawn) + "; then "
    why = " (objects here share a class and line, so they are not listed)" if ambiguous else ""
    if unknown:
        them = _and([f"the {_cls(x)} at {_site(x)}" for x in unknown])
        one = len(unknown) == 1
        return (f"{out}the timeline's structure leaves the order of {them} against this {_cls(item)} undecided, and "
                f"what Manim holds in {_desc(root)} here depends on it: play {'it' if one else 'them'} in a play of "
                f"{'its' if one else 'their'} own before this {_cls(item)}, so that the order is decided, and then name "
                f"{_desc(root)} as a refusal here states Manim holds it by then")
    others = (f", and likewise in place of each other object this {_cls(item)} names whose members Manim changed"
              if several else "")
    if isinstance(item, Remove):
        return (f"{out}Manim's Scene.remove takes off {_desc(root)} only where its scene lists hold {_desc(root)} "
                "itself (listed, or inside a listed entry), never members of it listed on their own (an earlier "
                "remove may have split it): where they hold it itself, give in its place in the Remove, as arguments "
                f"of their own, what Manim holds in it there, {change}, keeping the Remove's other arguments; where "
                f"they do not, leave it out, and drop the Remove only where no argument remains{others}{why}")
    return (f"{out}in place of {_desc(root)}, name a new group of what Manim holds there by then, member by member in "
            f"Manim's order: {change}, likewise for each group inside it that Manim changed{others}{why}")


def _in_play(item, root, role, path, held: Held, before: Held | None, play_item) -> OwnerRefused:
    """The detection: the owner is as authored at the item's start and changed by its
    clean-up, so a write the tree puts after its start (an unordered one is `_unordered`'s)
    comes from a play's clean-up before the item's."""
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
    msg = (f"{_lead(item, root, role, path, owner)}, which its clean-up takes off at the end of its play. Before "
           f"that clean-up, the clean-up of {named} writes into it ({by} changing its members: Manim's replacements "
           f"write when the play holding them cleans up), so Manim's clean-up of this {_cls(item)} takes off what "
           f"{_desc(owner)} holds by then, while here it takes off what was authored.")
    return OwnerRefused(msg, item=item, site=item.site, owner=owner, members=held.members, kind="in_play",
                        root=root, path=path)


def _unordered(item, root, role, path, owner, edges: list) -> OwnerRefused:
    """The detection: an edit of the owner the model cannot order, from the timeline's
    structure, against the item's start or clean-up (`Owners.unordered`)."""
    reps: list = []
    for e in edges:
        if all(e.item is not x for x in reps):
            reps.append(e.item)
    them = _and([f"the {_cls(r)} at {_site(r)}" for r in reps])
    msg = (f"{_lead(item, root, role, path, owner)}, whose members Manim's clean-up of {them} changes: the model "
           f"cannot establish the order of {'that replacement' if len(reps) == 1 else 'those replacements'} against "
           f"this {_cls(item)} from the timeline's structure, and in Manim {_desc(owner)} holds other members after "
           f"{'it' if len(reps) == 1 else 'each'} than before.")
    return OwnerRefused(msg, item=item, site=item.site, owner=owner, members=(), kind="unordered",
                        root=root, path=path, edge=edges[0], edges=edges)


def _draws_itself(h) -> bool:
    """Whether `h` draws something of its own beside its members (`Square().add(p, r)`)."""
    try:
        return bool(h._has_own_points() and not h._owns_members())
    except (AttributeError, TypeError):
        return False

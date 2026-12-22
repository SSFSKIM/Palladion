"""Manim's scene lists, played forward over handles (C3 V3's scene-list model; owner V3).

What Manim's `Scene.mobjects` and `Scene.foreground_mobjects` hold after each play, and
where each `Scene.replace` of a replacing clean-up writes its target: into which owner's
members, at which index, or into a scene list. A replacement's clean-up (Manim's
`ReplacementTransform`) writes the target into the first slot where the scene's search
finds the source, and that search runs over the lists as they stand then, so the answer
depends on everything played before: `Scene.add` and its breaking of a collection apart,
each animation's set-up and clean-up, the synthetic `Group` an `AnimationGroup` adds.

The model is a port, over handles, of the parts of Manim CE 0.20.1 that decide those two
lists (MIT; the licences of 3Blue1Brown and of the Manim Community developers are beside
this file, and NOTICE.md says what is ported from where):

- `SceneList` is `manim/scene/scene.py`'s `add`, `remove`, `replace`,
  `restructure_mobjects` (with `get_restructured_mobject_list`),
  `add_mobjects_from_animations`, `add_foreground_mobjects`, `remove_foreground_mobjects`,
  `bring_to_front`, `bring_to_back` and `clear`, as the Cairo renderer runs them;
- the animation classes below are each Manim class's `is_introducer`, `is_remover`,
  `_setup_scene`, `begin`, `finish` and `clean_up_from_scene`, kept to what changes a list
  (`manim/animation/animation.py`, `composition.py`, `fading.py`, `transform.py`,
  `indication.py`, `transform_matching_parts.py`, `creation.py`, `speedmodifier.py`);
- a play is `Scene.play` as the renderer runs it (`compile_animation_data`,
  `begin_animations`, the frame loop, `play_internal`): every animation's mobject that is
  not on the scene is added, each animation is set up and begun in order, a
  `Succession`'s later members are set up on the frame its clock reaches their
  predecessor's end (every group's clock, rate function, lag ratio and run time as
  Manim's, in Manim's arithmetic: `_frame_activations`), and each animation is finished
  and cleaned up in order.

**Members** are read from handles as authored (`_submobjects`, else `submobjects`) and
never changed: what Manim's `replace` writes into an owner is kept by the model
(`SceneList.edited`). Objects Manim makes and the author never names (an
`AnimationGroup`'s group, a `FadeTransform`'s group and its copy of the target, a fade's
group of several mobjects, a `Wait`'s empty `Mobject`, TransformMatchingShapes' groups)
are `Made` objects, labelled. Manim's `Scene.replace` searches a list's entries, then
each entry's members in turn, all the way down, before the next entry's: depth first
across entries, not breadth first across the scene.

**Plays and their order** are a plain description: `Play(*animations)`, `Seq(...)` and
`Par(...)`. `run(scene, timeline)` plays it and returns one `PlayResult` per play.
`from_timeline(item)` maps the SDK's timeline tree onto it: each leaf of a `Sequential`
is one play; a lagged group's leaf (`AnimationGroup`, `LaggedStart`, `Succession`) is one
play of that one animation; the leaves of a `Parallel` that start and end together (no
anchor, the same fixed length) are one play, in authored order; leaves that end apart
are plays of their own, each cleaned up at its own end (a named difference from Manim,
which cleans up every animation of a play at the play's end). For the model's verdicts
(`scene_adds`), an `Add` of no length standing alone in a `Sequential` is Manim's
`Scene.add` between plays (`SceneAdd`), not an `Add` play, and V5's `Remove` is
`Scene.remove` between plays (`SceneRemove`).

**Order.** What the tree orders is applied in that order. The children of a `Par` start
at one instant, their first set-ups in authored order; past that, two branches are
ordered by the solve, not the tree, unless the `Par` is timed: no anchor under it and
every length fixed, so each event falls in a window of frames the solve cannot leave
(`_windows`), and events whose windows do not overlap are ordered by them, as are
events on one frame for certain, in authored order (the order Manim's one play cleans
up in). The compile takes from the model where every replacement writes and what every
owner holds after each play (paint order is presence's, `presence.py`), so two edits
the solve orders must give the same answers in either order. The model refuses on a
sufficient condition that cannot fail open (`_check_order`, which states it exactly):
two such edits are refused when what both can change reaches the part of the scene
(joined through members) that holds the source or target of one replacement among them
or after them. `OrderRefused` names the two items, the replacement, the chain of shared
members that joins each to it: facts alone. No order is enumerated, so there is no budget to run out.

Departures from Manim's source, each where it is ported:

- Manim's `Transform.begin` aligns the source's family with the target's
  (`Mobject.align_data`: a member list padded with copies, a mobject with points pushed
  into its own members) and `FadeTransformPieces.begin` pads the source's members; the
  model reads members as authored, which leaves Manim's lists less the faded copies,
  and the compile stops where a play, from the alignment's on, writes into a member
  list of the scene's that the alignment may have changed or takes its object apart
  (`_guard`, `_aligned`).
- A reversed `Write` inverts its subject's member lists from its begin to its finish;
  the model does not, and the compile stops where any replace, or any step that takes
  an object apart, comes between the two (`ReversedWrite`).
- `TransformMatchingShapes` (and `TransformMatchingTex`) sorts its parts into internal
  groups by a key of each part's shape: given `key`, the model builds Manim's groups;
  without it, a play that would break them apart (leaving them on a list) raises
  `Unmodelled` rather than guess.
- Manim's `AnimationGroup.clean_up_from_scene` sets each member's `remover` for good;
  the model passes it down for the clean-up only, so a description can be run twice.
"""

from __future__ import annotations

from dataclasses import dataclass, field

import numpy as np

__all__ = [
    "Made", "SceneList", "Write", "ManimRaises", "Unmodelled", "OrderRefused",
    "Animation", "Wait", "Add", "Transform", "ReplacementTransform", "TransformFromCopy", "FadeIn", "FadeOut",
    "Indicate", "FadeTransform", "FadeTransformPieces", "TransformMatchingShapes", "AnimationGroup", "LaggedStart",
    "Succession", "Play", "Seq", "Par", "PlayResult", "run", "from_timeline", "animation_of",
]


class ManimRaises(ValueError):
    """Manim raises here (its `Scene.replace` finds no source: "Could not find ... in scene")."""


class Unmodelled(NotImplementedError):
    """The play reaches what the model does not port (TransformMatchingShapes' internal groups)."""


class Unported(Unmodelled):
    """A step the model does not port: `kind` names it, `item` is the SDK item, `data` what
    the refusal states (`owners._unported`). The kinds: "unwrite" (a replace or a split
    while a reversed `Write` is open, `ReversedWrite`), "padding" (a list edit through a
    member list Manim's alignment may have changed, a group made of it, or a matching of
    shapes over its family, `_guard`) and "self_containing" (a replace that makes an owner
    hold itself)."""

    def __init__(self, kind: str, item, **data):
        super().__init__(f"{kind}: {_label(item) if item is not None else 'a play'}")
        self.kind, self.item, self.data = kind, item, data


class OrderRefused(ValueError):
    """Two list edits the solve orders, both reaching the part of the scene a replacement
    searches (`_check_order`). `items` are the two SDK items (None where not one),
    `write` the replacement's `Write`, `chains` per item the shortest chain of shared
    members from what it edits to the replacement's source or target (objects, each
    joined to the next as owner and member). The message states facts alone."""

    def __init__(self, message: str, *, items=(None, None), write=None, chains=((), ())):
        super().__init__(message)
        self.items, self.write, self.chains = tuple(items), write, tuple(chains)


# -- objects Manim makes ---------------------------------------------------------------
class Made:
    """An object Manim makes that the author never names: `kind` is Manim's class
    (`Group`, `Mobject`, `copy`), `members` its members as made, `animation` the model
    animation that made it. `opaque`: its members are a stand-in for Manim's internal
    structure (TransformMatchingShapes), which the model never exposes."""

    __slots__ = ("label", "kind", "members", "animation", "opaque", "__weakref__")

    def __init__(self, label, kind: str, members=(), animation=None, opaque: bool = False):
        self.label, self.kind, self.members = label, kind, tuple(members)
        self.animation, self.opaque = animation, opaque

    def __repr__(self) -> str:
        return f"<{self.kind} {self.label}>" if self.label is not None else f"<{self.kind}>"


def list_update(l1, l2) -> list:
    """Manim's `list_update` (by identity): `l1` without what `l2` holds, then `l2`; its
    renderer draws `list_update(mobjects, foreground_mobjects)`."""
    held = {id(x) for x in l2}
    return [e for e in l1 if id(e) not in held] + list(l2)


def _remove_list_redundancies(items) -> list:
    """Manim's `remove_list_redundancies`: each object once, at its last place (identity)."""
    seen, out = set(), []
    for x in reversed(list(items)):
        if id(x) not in seen:
            seen.add(id(x))
            out.append(x)
    out.reverse()
    return out


def _authored(h) -> tuple:
    if isinstance(h, Made):
        return h.members
    m = getattr(h, "_submobjects", None)
    if m is None:
        m = getattr(h, "submobjects", ())
    return tuple(m)


def _has_points(h, members: tuple) -> bool:
    if isinstance(h, Made):
        return False
    own = getattr(h, "_has_own_points", None)
    if callable(own):
        return bool(own())
    return not members


# -- the scene's lists -----------------------------------------------------------------
@dataclass(frozen=True, eq=False)
class Write:
    """One write of Manim's `Scene.replace`: `target` took `source`'s slot at `index` of
    `owner`'s members, or of the scene list `list_name` when `owner` is None.
    `removed_from` names each list the target was taken out of first (Manim's `replace`
    removes the target from each list it visits): an owner, or a scene list's name."""

    owner: object
    list_name: str
    index: int
    source: object
    target: object
    removed_from: tuple = ()
    animation: object = None  # the model animation whose clean-up wrote it (its `item` is the SDK's)

    def key(self) -> tuple:
        """What the compile reads of it: the owner and the slot, or the top level (whose
        index is paint order, presence's)."""
        where = ("top", self.list_name) if self.owner is None else (id(self.owner), self.index)
        gone = tuple(x if isinstance(x, str) else id(x) for x in self.removed_from)
        return (*where, id(self.source), id(self.target), gone)


class SceneList:
    """Manim's `Scene.mobjects` and `Scene.foreground_mobjects` over handles, and the
    members Manim's `replace` wrote into (ported from Manim CE 0.20.1, `scene/scene.py`;
    licences and notice beside this file). `members(h)` reads a handle's members as
    authored (default: `_submobjects`, else `submobjects`), `has_points(h, members)`
    whether it has points of its own (TransformMatchingShapes' parts)."""

    def __init__(self, mobjects=(), foreground_mobjects=(), *, members=None, has_points=None):
        self.mobjects: list = list(mobjects)
        self.foreground_mobjects: list = list(foreground_mobjects)
        self._read = members or _authored
        self._points = has_points or _has_points
        self._authored: dict[int, tuple] = {}
        self._objects: dict[int, object] = {}  # keeps every object keyed by id alive
        self.edited: dict[int, tuple] = {}  # members Manim's replace changed, by the owner's id (replaced whole)
        self._family: dict[int, frozenset] = {}
        self.writes: list[Write] = []
        self._members_key, self._members_ids, self._version = None, set(), 0
        self._lists: dict[int, tuple] = {}  # families in Manim's order (`_family_list`), as of `_lists_version`
        self._lists_version = 0
        self._marks: dict | None = None  # (id(item), "start" | "cleanup") -> (writes so far, event) (`run`)
        self._event = -1  # the index of the event being applied in the order applied, while `run` marks
        self.write_events: list[int] = []  # per write of the order applied, the index of its event
        self.applied: _Order | None = None  # the events of the last `run` that marked, and the tree's order of them

    # -- the public seam (V5's call producer drives the lists event by event) ------------
    def start_run(self, timeline, *, guard: bool = False, marks: dict | None = None) -> None:
        """Set the state a run of `timeline` keeps on these lists before its first event, as
        `run` sets it (`run` calls this): `guard` (a play the model does not port raises
        `Unported` at its begin, as the compile runs it), the guard's records kept across
        runs, the plays another may be open beside, the foreground entries before the
        timeline with their families, `marks` (`run`'s), and the run's plans of its open plays
        (one dict for the whole run: the plays a `Parallel` splits into by their ends share one
        begin, made once at the first of them, `_CoBegin`)."""
        self._guarded = guard
        self._plans: dict = {}
        self._guard_index: dict = {}  # `_guard`'s per play (`_GuardIndex`), built at its first guard
        # `_guard`'s and `ReversedWrite`'s: kept on the scene, so plays run one `run` at a time
        # (a replay) see what earlier ones marked
        self._pads, self._reversed = getattr(self, "_pads", {}), getattr(self, "_reversed", {})
        self._open = _under_par(timeline)  # `_guard`'s: plays another play may be open beside
        # the foreground entries before the timeline, each with its family then (what a stop's
        # foreground entries come from: `_run`)
        self._fg_start = [(f, self.family(f)) for f in self.foreground_mobjects]
        self._marks = marks

    def apply_event(self, event: "Event", fps: float) -> None:
        """Apply one event of a play (`Event`: its begin, a frame's activations, or its
        finish) to these lists after `start_run`, as `run` does in order (`run` calls this).
        `event.index` is the event's position in the run (`run`'s order), which a
        replacement's marks and `write_events` record; the plans are the run's own."""
        self._event = event.index
        _apply(event, self, self._plans, fps)

    # -- members and families --------------------------------------------------------
    def submobjects(self, m) -> list | tuple:
        """`m`'s members as Manim's play has left them."""
        got = self.edited.get(id(m))
        if got is not None:
            return got
        if isinstance(m, Made):
            return m.members
        got = self._authored.get(id(m))
        if got is None:
            got = self._authored[id(m)] = tuple(self._read(m))
            self._objects[id(m)] = m
        return got

    def _editable(self, m) -> list:
        """A copy of `m`'s members to edit; `_put` stores it (states share what is unchanged)."""
        self._objects[id(m)] = m
        return list(self.submobjects(m))

    def _put(self, owner, members: list) -> None:
        self.edited[id(owner)] = tuple(members)
        self._members_changed(owner)

    def _members_changed(self, owner=None) -> None:
        """Members changed: of `owner` (only the families holding it are read again), or
        of anything."""
        if owner is None:
            self._family.clear()
        else:
            key = id(owner)
            self._family = {k: f for k, f in self._family.items() if key not in f}
        self._version += 1

    def owner(self, key: int):
        return self._objects.get(key)

    def _mark(self, animation, kind: str) -> None:
        """Where `animation` stands in the writes, for `run`'s `marks`: at its begin
        ("start") and before a clean-up that takes its subject off ("cleanup"). A count of
        writes is the whole state of `edited` in one run (only a replace changes it)."""
        if self._marks is None or animation.item is None:
            return
        self._marks.setdefault((id(animation.item), kind), (len(self.writes), self._event))

    def family(self, m) -> frozenset:
        """Manim's `get_family`, as ids."""
        got = self._family.get(id(m))
        if got is None:
            out = {id(m)}
            stack, depth = list(self.submobjects(m)), 0
            while stack:
                x = stack.pop()
                if id(x) not in out:
                    out.add(id(x))
                    stack.extend(self.submobjects(x))
                depth += 1
                if depth > 1_000_000:
                    raise RecursionError("a family that holds itself")
            got = self._family[id(m)] = frozenset(out)
        return got

    def _families(self, mobjects) -> set:
        out: set = set()
        for m in mobjects:
            out |= self.family(m)
        return out

    def get_mobject_family_members(self) -> set:
        """Manim's `get_mobject_family_members` (Cairo), as ids (a copy)."""
        key = (tuple(map(id, self.mobjects)), self._version)
        if self._members_key != key:
            self._members_key, self._members_ids = key, self._families(self.mobjects)
        return set(self._members_ids)

    def has_points(self, m) -> bool:
        return self._points(m, tuple(self.submobjects(m)))

    def get_family(self, m) -> list:
        """Manim's `get_family`, in its order: `m`, then each member's family, each object
        at its last place."""
        return list(self._family_list(m))

    def _family_list(self, m) -> tuple:
        """`get_family`, kept until members change."""
        if self._lists_version != self._version:
            self._lists_version, self._lists = self._version, {}
        got = self._lists.get(id(m))
        if got is None:
            members = self.submobjects(m)
            if members:
                out = [m]
                for s in members:
                    out.extend(self._family_list(s))
                got = tuple(_remove_list_redundancies(out))
            else:
                got = (m,)
            self._lists[id(m)] = got
        return got

    def _padded_edit(self, owner, by, how: str) -> None:
        """`Unported` where a step (`how`: "write", "split", "group" or "match") goes through a
        member list Manim's alignment may have changed (`_guard`'s `_pads`), from that play's
        begin on."""
        got = getattr(self, "_pads", {}).get(id(owner))
        if got is not None:
            raise Unported("padding", got["item"], **{k: v for k, v in got.items() if k != "item"}, owner=owner,
                           by=by, how=how, other_play=got["play"] is not getattr(self, "_play", None))

    def _matched_edit(self, source, by) -> None:
        """`Unported` where Manim's matching of shapes reads the parts of `source`'s family and
        an object of it carries a record (`_padded_edit`)."""
        for x in self.get_family(source):
            self._padded_edit(x, by, "match")

    def _reversed_edit(self, by, edit: tuple) -> None:
        """`Unported` where a replace or a step that takes an object apart (`edit`) comes while
        a reversed `Write` is open (`ReversedWrite`)."""
        for rw in getattr(self, "_reversed", {}).values():
            raise Unported("unwrite", rw.item, subject=rw.mobject, by=by, edit=edit)

    def family_members_with_points(self, m) -> list:
        return [x for x in self.get_family(m) if self.has_points(x)]

    # -- Manim's Scene methods -------------------------------------------------------
    def add(self, *mobjects) -> SceneList:
        new_and_foreground = [*mobjects, *self.foreground_mobjects]
        self.restructure_mobjects(to_remove=new_and_foreground)
        self.mobjects += new_and_foreground
        return self

    def add_mobjects_from_animations(self, animations) -> None:
        curr = self.get_mobject_family_members()
        for animation in animations:
            if animation.is_introducer():
                continue
            mob = animation.mobject
            if mob is not None and id(mob) not in curr:
                self._doing = (animation, "start")
                self.add(mob)
                curr |= self.family(mob)

    def remove(self, *mobjects) -> SceneList:
        for list_name in ("mobjects", "foreground_mobjects"):
            self.restructure_mobjects(mobjects, list_name, False)
        return self

    def replace(self, old_mobject, new_mobject, by=None) -> None:
        """Manim's: in `mobjects`, then `foreground_mobjects`, each list visited first takes
        `new_mobject` out, then its entries are searched for `old_mobject`, then each
        entry's members the same way, depth first; the first slot found takes
        `new_mobject` (a `Write`, made `by` the animation given). `ManimRaises` where none
        is found."""
        if old_mobject is None or new_mobject is None:
            raise ValueError("Specified mobjects cannot be None")
        removed: list = []

        def replace_in_list(lst, owner, list_name) -> bool:
            if isinstance(owner, Made) and owner.opaque and id(new_mobject) in self.family(owner):
                e = Unmodelled(f"Manim's replace of {old_mobject!r} by {new_mobject!r} takes the target out of "
                               f"{owner!r}'s internal groups, which depend on shape matching, which this model "
                               "does not port")
                e.construct = owner.animation
                raise e
            if any(x is new_mobject for x in lst):
                if old_mobject is new_mobject:
                    return True  # Manim warns and stops: "replace ... with itself"
                self._reversed_edit(getattr(by, "item", None), ("remove", new_mobject, owner, list_name))
                if owner is not None:
                    self._padded_edit(owner, getattr(by, "item", None), "write")
                lst = self._editable(owner) if owner is not None else lst
                del lst[next(i for i, x in enumerate(lst) if x is new_mobject)]
                removed.append(owner if owner is not None else list_name)
                if owner is not None:
                    self._put(owner, lst)
            for i in range(len(lst)):
                if lst[i] is old_mobject:
                    if owner is not None and id(owner) in self.family(new_mobject):
                        e = Unported("self_containing", getattr(by, "item", None), owner=owner, source=old_mobject,
                                     target=new_mobject)
                        e.construct = by
                        raise e
                    self._reversed_edit(getattr(by, "item", None),
                                        ("write", old_mobject, new_mobject, owner, list_name))
                    if owner is not None:
                        self._padded_edit(owner, getattr(by, "item", None), "write")
                    lst = self._editable(owner) if owner is not None else lst
                    lst[i] = new_mobject
                    if owner is not None:
                        self._put(owner, lst)
                    self.writes.append(Write(owner, list_name, i, old_mobject, new_mobject, tuple(removed), by))
                    if self._marks is not None:
                        self.write_events.append(self._event)
                    return True
            for mob in list(lst):
                family = self.family(mob)
                if id(old_mobject) not in family and id(new_mobject) not in family:
                    continue  # its lists hold neither: searching them finds nothing and takes nothing out
                if replace_in_list(self.submobjects(mob), mob, "submobjects"):
                    return True
            return False

        replaced = replace_in_list(self.mobjects, None, "mobjects") or \
            replace_in_list(self.foreground_mobjects, None, "foreground_mobjects")
        if not replaced:
            e = ManimRaises(f"Could not find {old_mobject!r} in scene")
            e.attempt = Write(None, "mobjects", -1, old_mobject, new_mobject, (), by)  # the replace that found nothing
            raise e

    def restructure_mobjects(self, to_remove, mobject_list_name: str = "mobjects",
                             extract_families: bool = True) -> SceneList:
        ids = self._families(to_remove) if extract_families else {id(m) for m in to_remove}
        setattr(self, mobject_list_name,
                self.get_restructured_mobject_list(getattr(self, mobject_list_name), ids))
        return self

    def get_restructured_mobject_list(self, mobjects, to_remove: set) -> list:
        new_mobjects: list = []

        def add_safe_mobjects_from_list(list_to_examine, set_to_remove: set) -> None:
            for mob in list_to_examine:
                if id(mob) in set_to_remove:
                    continue
                intersect = set_to_remove & self.family(mob)
                if intersect:
                    doing = getattr(getattr(self, "_doing", (None,))[0], "item", None)
                    self._padded_edit(mob, doing, "split")
                    self._reversed_edit(doing, ("split", mob))
                    if isinstance(mob, Made) and mob.opaque:
                        e = Unmodelled(f"the play breaks {mob!r} apart, which leaves Manim's internal groups of "
                                       "TransformMatchingShapes on the scene; they depend on shape matching, "
                                       "which this model does not port")
                        e.construct, e.meet = mob.animation, intersect
                        raise e
                    add_safe_mobjects_from_list(self.submobjects(mob), intersect)
                else:
                    new_mobjects.append(mob)

        add_safe_mobjects_from_list(mobjects, set(to_remove))
        return new_mobjects

    def add_foreground_mobjects(self, *mobjects) -> SceneList:
        ids = {id(m) for m in mobjects}
        self.foreground_mobjects = [e for e in self.foreground_mobjects if id(e) not in ids] + list(mobjects)
        self.add(*mobjects)
        return self

    add_foreground_mobject = add_foreground_mobjects

    def remove_foreground_mobjects(self, *to_remove) -> SceneList:
        self.restructure_mobjects(to_remove, "foreground_mobjects")
        return self

    remove_foreground_mobject = remove_foreground_mobjects

    def bring_to_front(self, *mobjects) -> SceneList:
        return self.add(*mobjects)

    def bring_to_back(self, *mobjects) -> SceneList:
        self.remove(*mobjects)
        self.mobjects = list(mobjects) + self.mobjects
        return self

    def clear(self) -> SceneList:
        self.mobjects, self.foreground_mobjects = [], []
        return self


# -- the animations (each Manim class's list effects) ----------------------------------
class Animation:
    """Manim's `Animation`: `mobject` (Manim's empty `Mobject` when None), `introducer`
    and `remover`. `item` is what it stands for (an SDK timeline item), for messages;
    `label` names what it makes."""

    def __init__(self, mobject=None, *, run_time: float = 1.0, introducer: bool = False, remover: bool = False,
                 item=None, label=None):
        self.item, self.label = item, label
        self.run_time = float(run_time)
        self.introducer, self.remover = introducer, remover
        self.mobject = mobject if mobject is not None else Made(label, "Mobject", animation=self)

    def is_introducer(self) -> bool:
        return self.introducer

    def is_remover(self) -> bool:
        return self.remover

    def _setup_scene(self, scene: SceneList) -> None:
        if self.is_introducer() and id(self.mobject) not in scene.get_mobject_family_members():
            scene.add(self.mobject)

    def begin(self, scene: SceneList, plan) -> None:
        """Manim's `begin`; only a group's starts what changes a list."""
        scene._mark(self, "start")

    def finish(self, scene: SceneList, plan) -> None:
        """Manim's `finish`; only a `Succession`'s sets up what is left."""

    def clean_up_from_scene(self, scene: SceneList, remover: bool = False) -> None:
        """`remover`: an enclosing group's (Manim's `AnimationGroup.clean_up_from_scene`
        sets each member's)."""
        if self.is_remover() or remover:
            scene._mark(self, "cleanup")
            scene.remove(self.mobject)

    def _handles(self) -> list:
        return [self.mobject]

    def __repr__(self) -> str:
        return f"{type(self).__name__}({self.label or self.mobject!r})"


def _one_or_group(mobjects, label, animation):
    if len(mobjects) == 1:
        return mobjects[0]
    return Made(label, "Group", _remove_list_redundancies(mobjects), animation=animation)


class Wait(Animation):
    """Manim's `Wait`: its mobject is an empty `Mobject`, which a play adds to the scene."""

    def __init__(self, run_time: float = 1.0, **kwargs):
        super().__init__(None, run_time=run_time, **kwargs)

    def clean_up_from_scene(self, scene, remover: bool = False) -> None:
        pass


class Add(Animation):
    """Manim's `Add`: an introducer whose clean-up does nothing."""

    def __init__(self, *mobjects, run_time: float = 0.0, **kwargs):
        kwargs.pop("introducer", None)
        super().__init__(None, run_time=run_time, introducer=True, **kwargs)
        self.mobject = _one_or_group(mobjects, self.label, self)

    def clean_up_from_scene(self, scene, remover: bool = False) -> None:
        pass


class SceneAdd(Add):
    """Manim's `Scene.add(*mobjects)` between plays (`self.add`, no play): what the SDK's
    `Add` of no length standing alone in a `Sequential` means, as Manim cannot play an
    `Add` of no length (a play of it alone raises). `Scene.add` takes what it adds and the
    foreground out of the lists (splitting an entry whose family holds one) and appends
    them, so it moves what is already on, where an `Add` play's set-up adds only what is
    absent from the scene's family. The model gives it a play of its own (`from_timeline`)
    whose begin is that `Scene.add` alone: a play's own adds skip an introducer, and its
    clean-up does nothing. It adds the subjects as the SDK's `Add` was given them
    (`_subjects_given`, a tuple in the order written: `self.add(a, b)` adds `a` and `b`,
    `self.add(group)` the group). Without that record its subject a plain `Group` is a
    stop: the SDK's `Add(a, b)` and `Add(Group(a, b))` both hold one, and the model cannot
    tell them apart."""

    def _setup_scene(self, scene: SceneList) -> None:
        from palladion.mobject import Group

        given = getattr(self.item, "_subjects_given", None)
        if given is not None:
            scene.add(*given)
            return
        if type(self.mobject) is Group:
            raise Unmodelled("an Add of no length between plays adds a Group: Manim's `self.add` of its members "
                             "or of the group itself, which the model cannot tell apart")
        scene.add(self.mobject)


class SceneRemove(Animation):
    """Manim's `Scene.remove(*mobjects)` between plays (`self.remove`, no play): what the
    SDK's `Remove` means (V5's, `palladion.animation.remove`, which stands only between
    two children of the root `Sequential`). `Scene.remove` restructures both lists by
    identity (`extract_families=False`): a subject is taken off where it is an entry or
    held under one, which splits a listed group holding it into its other members, and
    a subject not on the lists changes nothing. The model gives it a play of its own
    (`from_timeline`, `scene_adds`) whose begin is that `Scene.remove` alone of the
    subjects as given (`_subjects_given`; without that record, a stop; an empty record,
    V5's `Remove` of the camera's frame alone, which it leaves out, changes nothing): an
    introducer to the play, so the play's own adds skip it, and its clean-up does nothing.
    Only the lists follow Manim; what is drawn is presence's."""

    def __init__(self, mobject, *, item=None, label=None):
        super().__init__(mobject, run_time=0.0, introducer=True, item=item, label=label)

    def _setup_scene(self, scene: SceneList) -> None:
        given = getattr(self.item, "_subjects_given", None)
        if given is None:
            raise Unmodelled("a Remove between plays that does not keep its subjects as given")
        if given:
            scene.remove(*given)

    def clean_up_from_scene(self, scene, remover: bool = False) -> None:
        pass


class Transform(Animation):
    """Manim's `Transform`: `replace_mobject_with_target_in_scene` makes its clean-up
    `Scene.replace(mobject, target_mobject)`."""

    def __init__(self, mobject, target_mobject=None, *, replace_mobject_with_target_in_scene: bool = False,
                 **kwargs):
        super().__init__(mobject, **kwargs)
        self.replace_mobject_with_target_in_scene = replace_mobject_with_target_in_scene
        self.target_mobject = target_mobject if target_mobject is not None else Made(self.label, "Mobject",
                                                                                      animation=self)

    def clean_up_from_scene(self, scene, remover: bool = False) -> None:
        super().clean_up_from_scene(scene, remover)
        if self.replace_mobject_with_target_in_scene:
            scene._mark(self, "cleanup")
            scene.replace(self.mobject, self.target_mobject, self)

    def _handles(self) -> list:
        return [self.mobject, self.target_mobject]


class ReplacementTransform(Transform):
    """Manim's: a `Transform` whose clean-up replaces (the flag is fixed; Manim refuses it
    as a keyword, so one that is off is set on the instance after)."""

    def __init__(self, mobject, target_mobject, **kwargs):
        super().__init__(mobject, target_mobject, replace_mobject_with_target_in_scene=True, **kwargs)


class TransformFromCopy(Transform):
    """Manim's: a `Transform` of the target from the source, so its mobject is the target."""

    def __init__(self, mobject, target_mobject, **kwargs):
        super().__init__(target_mobject, mobject, **kwargs)


class _Fade(Transform):
    def __init__(self, *mobjects, **kwargs):
        if not mobjects:
            raise ValueError("At least one mobject must be passed.")
        super().__init__(None, **kwargs)
        self.mobject = _one_or_group(mobjects, self.label, self)


class FadeIn(_Fade):
    def __init__(self, *mobjects, **kwargs):
        super().__init__(*mobjects, introducer=True, **kwargs)


class FadeOut(_Fade):
    def __init__(self, *mobjects, **kwargs):
        super().__init__(*mobjects, remover=True, **kwargs)


class Indicate(Transform):
    """Manim's `Indicate`: a `Transform` into a scaled copy, neither introducer nor remover."""

    def __init__(self, mobject, **kwargs):
        super().__init__(mobject, None, **kwargs)


class FadeTransform(Transform):
    """Manim's `FadeTransform`: its mobject is `Group(mobject, target.copy())`; its
    clean-up removes that group and adds the target (the restored source stays off)."""

    def __init__(self, mobject, target_mobject, **kwargs):
        super().__init__(None, **kwargs)
        self.to_add_on_completion = target_mobject
        self.source = mobject
        copy = Made(None if self.label is None else f"{self.label}'", "copy", animation=self)
        self.mobject = Made(self.label, "Group", (mobject, copy), animation=self)

    def clean_up_from_scene(self, scene, remover: bool = False) -> None:
        scene._mark(self, "cleanup")
        Animation.clean_up_from_scene(self, scene, remover)
        scene.remove(self.mobject)
        scene.add(self.to_add_on_completion)

    def _handles(self) -> list:
        return [self.mobject, self.source, self.to_add_on_completion]


class FadeTransformPieces(FadeTransform):
    """Manim's: a `FadeTransform` whose `begin` pads the source's members to the target's
    (not modelled: members are as authored)."""


def _linear(alpha: float) -> float:
    return alpha


class AnimationGroup(Animation):
    """Manim's `AnimationGroup`: its mobject is `group`, or a `Group` of its non-introducing
    members' mobjects (each once, at its last place), which a play adds to the scene;
    its set-up sets up each member, and its clean-up cleans each up in member order."""

    default_lag_ratio = 0.0

    def __init__(self, *animations, group=None, run_time=None, lag_ratio=None, rate_func=None,
                 introducer: bool = False, remover: bool = False, item=None, label=None):
        self.animations = list(animations)
        self.lag_ratio = self.default_lag_ratio if lag_ratio is None else float(lag_ratio)
        self.rate_func = rate_func if rate_func is not None else _linear  # its clock (`_frame_activations`)
        if group is None:
            group = Made(label, "Group", _remove_list_redundancies(
                [a.mobject for a in self.animations if not a.is_introducer()]))
        super().__init__(group, run_time=0.0, introducer=introducer, remover=remover, item=item, label=label)
        if isinstance(group, Made) and group.animation is None:
            group.animation = self
        self.group = group
        starts, t = [], 0.0
        for a in self.animations:
            starts.append(t)
            t += a.run_time * self.lag_ratio
        self.timings = [(s, s + a.run_time) for s, a in zip(starts, self.animations, strict=True)]
        self.max_end_time = max((e for _, e in self.timings), default=0.0)
        self.run_time = self.max_end_time if run_time is None else float(run_time)

    def _setup_scene(self, scene) -> None:
        for anim in self.animations:
            _acting(scene, anim)
            anim._setup_scene(scene)

    def begin(self, scene, plan) -> None:
        scene._mark(self, "start")
        for anim in self.animations:
            _acting(scene, anim)
            anim.begin(scene, plan)

    def finish(self, scene, plan) -> None:
        for anim in self.animations:
            anim.finish(scene, plan)

    def clean_up_from_scene(self, scene, remover: bool = False) -> None:
        remover = self.is_remover() or remover
        for anim in self.animations:
            anim.clean_up_from_scene(scene, remover)

    def _handles(self) -> list:
        return [self.mobject, *(h for a in self.animations for h in a._handles())]


class LaggedStart(AnimationGroup):
    default_lag_ratio = 0.05


class EmptyGroup(Animation):
    """An animation group with no members: Manim adds its empty `Group`, then raises at its
    begin."""

    def __init__(self, **kwargs):
        super().__init__(Made(kwargs.get("label"), "Group", ()), **kwargs)

    def begin(self, scene, plan) -> None:
        raise ManimRaises("Trying to play an animation group without animations, this is not supported")


class ShowSubmobjectsOneByOne(Animation):
    """Manim's: it plays a `Group` it makes of its subject (`Group(*group)`, which iterates
    `split()`: the subject itself where it has points of its own, then its members), as it
    stands when it is made, which a script does at its play: here at the play's begin
    (`_bind`), before the play adds its mobjects."""

    def __init__(self, group, **kwargs):
        self.subject = group
        super().__init__(Made(kwargs.get("label"), "Group", ()), **kwargs)
        self.mobject.animation = self

    def _bind(self, scene) -> None:
        # Manim's subject as it stands may not be the model's where an alignment marked it
        scene._padded_edit(self.subject, self.item, "group")
        # `Group(*group)` iterates the subject's `split()`: itself first where it has points
        own = (self.subject,) if scene.has_points(self.subject) else ()
        self.mobject.members = own + tuple(scene.submobjects(self.subject))
        scene._members_changed()

    def _handles(self) -> list:
        return [self.mobject, self.subject]


class ChangeSpeed(Animation):
    """Manim's: a wrapper whose mobject is its held animation's, neither an introducer nor a
    remover, whose set-up, begin, finish and clean-up are the held animation's (an
    enclosing group's `remover` does not reach it). Its progress is the held animation's
    (`_frame_activations`), whose rate function is the remapped one (the SDK's stand-in's,
    Manim's `set_rate_func`)."""

    def __init__(self, held, **kwargs):
        self.animations = [held]
        super().__init__(held.mobject, run_time=held.run_time, **kwargs)

    def _setup_scene(self, scene) -> None:
        self.animations[0]._setup_scene(scene)

    def begin(self, scene, plan) -> None:
        self.animations[0].begin(scene, plan)

    def finish(self, scene, plan) -> None:
        self.animations[0].finish(scene, plan)

    def clean_up_from_scene(self, scene, remover: bool = False) -> None:
        self.animations[0].clean_up_from_scene(scene)

    def _handles(self) -> list:
        return self.animations[0]._handles()


class ReversedWrite(Animation):
    """Manim's `Write` played with `reverse` (`Unwrite`'s default): its begin inverts every
    member list of its subject's family (`invert(recursive=True)`) and its finish inverts
    them back, so its own lists come out as they went in. The model does not reverse them,
    and what a replace takes out and writes, or the order a step that takes an object
    apart leaves its pieces in, can depend on that order: in the compile (`run`'s `guard`)
    any write or removal a replace makes, and any such step, from the begin to the finish
    raises `Unported` (`SceneList._reversed_edit`; a replace that finds nothing raises as
    Manim does)."""

    def begin(self, scene, plan) -> None:
        super().begin(scene, plan)
        if getattr(scene, "_guarded", False):
            scene._reversed[id(self)] = self

    def finish(self, scene, plan) -> None:
        getattr(scene, "_reversed", {}).pop(id(self), None)


class Succession(AnimationGroup):
    """Manim's `Succession`: member 0 is set up as it begins, member k on the frame
    member k - 1 ends (`update_active_animation`), the rest at its finish; under
    `introducer` its set-up adds its non-introducing members' mobjects. `handed`
    (`hand_over`, the default clock's owners' table): each member is cleaned up at its own
    end, before the next is set up, as the same members in a `Sequential`; Manim's own
    defers every member's clean-up to the group's."""

    default_lag_ratio = 1.0
    handed = False

    def _setup_scene(self, scene) -> None:
        if self.is_introducer():
            for anim in self.animations:
                if not anim.is_introducer() and anim.mobject is not None:
                    scene.add(anim.mobject)

    def begin(self, scene, plan) -> None:
        if not self.animations:
            raise ValueError(f"Trying to play {self} without animations, this is not supported.")
        scene._mark(self, "start")
        _activate(self, 0, scene, plan)

    def finish(self, scene, plan) -> None:
        k = plan.active.get(id(self), 0)
        while k < len(self.animations):
            self.animations[k].finish(scene, plan)
            _handed_off(self, k, scene)
            k += 1
            if k < len(self.animations):
                _activate(self, k, scene, plan)

    def clean_up_from_scene(self, scene, remover: bool = False) -> None:
        if not self.handed:
            super().clean_up_from_scene(scene, remover)
            return
        # every member was cleaned up at its own end (`finish`); an enclosing remover group
        # still takes each member's subject off at its own clean-up
        if self.is_remover() or remover:
            for anim in self.animations:
                Animation.clean_up_from_scene(anim, scene, True)


def _handed_off(succession: Succession, k: int, scene) -> None:
    """A handed Succession's member k, just finished, cleaned up at its own end."""
    if succession.handed:
        member = succession.animations[k]
        _acting(scene, member, "clean-up")
        member.clean_up_from_scene(scene)


def hand_over(node) -> None:
    """Mark every `Succession` in the plays of `node` (a `Play`, `Seq` or `Par`) that is not
    itself a remover as `handed`: the default clock's hand-offs, where presence ends each
    member at its own end (`presence.PresenceMixin._walk_presence`). A remover Succession
    keeps Manim's clean-up at the group's end, as presence does. Every play is marked
    `handed` too: on one solved frame, what ends there is released in every branch before
    anything that starts there reads the lists (`_Order`)."""
    def mark(a) -> None:
        if isinstance(a, Succession) and not a.is_remover() and not getattr(a.item, "remover", False):
            a.handed = True
        for m in getattr(a, "animations", ()) if isinstance(a, (AnimationGroup, ChangeSpeed)) else ():
            mark(m)

    if isinstance(node, Play):
        node.handed = True
        for a in node.animations:
            mark(a)
    elif isinstance(node, (Seq, Par)):
        for c in node.children:
            hand_over(c)


def _acting(scene, anim, phase: str | None = None) -> None:
    """The member of an animation group now set up or begun is what a stop names as the
    step's cause (`scene._doing`), not the group holding it: a sibling's step is the
    sibling's."""
    doing = getattr(scene, "_doing", None)
    if doing is not None:
        scene._doing = (anim, phase or doing[1])


def _activate(succession: Succession, k: int, scene, plan) -> None:
    """Manim's `Succession.update_active_animation(k)`: the member's set-up, then its begin."""
    plan.active[id(succession)] = k
    member = succession.animations[k]
    if succession.handed and k > 0:  # set up as a play of its own begins
        scene.add_mobjects_from_animations([member])
        if getattr(scene, "_play", None) is not None:
            _guard(scene._play, scene, (id(succession), k))
    _acting(scene, member, None if k == 0 else "set-up")
    member._setup_scene(scene)
    member.begin(scene, plan)


class TransformMatchingShapes(AnimationGroup):
    """Manim's `TransformMatchingAbstractBase` (`TransformMatchingShapes`, and
    `TransformMatchingTex` given its parts and keys).

    Its parts (`parts(source)`; by default the source's family members with points, in
    Manim's family order, read at the play's start) are sorted by `key(part)` into one
    `VGroup` per key, in order of first appearance; the groups whose key the target's parts
    share go into `ts` and the rest into `fs`, each in the order Python's `set`
    intersection and difference give, as Manim's do over the same keys; with `ordered`, in
    the source's order, as the SDK's hand-over gives its own (its keys hash through strings,
    so a set's order would follow the hash seed). The group a play
    adds is `Group(ts, fs)` (with `fade_transform_mismatches`, `fs` inside a
    `FadeTransformPieces`' group); a `FadeIn` of a copy of the target's unmatched parts
    introduces that copy unless a mismatch keyword is given. With `key_map`, each entry
    whose keys the source and the target hold moves the source's group of that key into
    one `VGroup` (after `ts` is made, so a matched key's group is in both) and out of the
    source's and the target's keys, and a `FadeTransformPieces` of it, whose group comes
    after `ts` in the play's group, is made where any entry moved. Its clean-up removes its
    group, the source and that copy, and adds the target; its members are not cleaned up.

    Without `key` the model does not know the sorting: `ts` holds the parts and a play
    that would break the group apart raises `Unmodelled`."""

    def __init__(self, mobject, target_mobject, *, transform_mismatches: bool = False,
                 fade_transform_mismatches: bool = False, key_map=None, key=None, parts=None, run_time: float = 1.0,
                 item=None, label=None, ordered: bool = False, **_):
        self.source, self.to_add = mobject, target_mobject
        self._key, self._parts, self._ordered = key, parts, ordered
        named = lambda suffix: None if label is None else f"{label}{suffix}"  # noqa: E731
        self._named = named
        opaque = key is None
        self.ts = Made(named(".ts"), "VGroup", opaque=opaque)
        self.fs = Made(named(".fs"), "VGroup", opaque=opaque)
        self.fade_target_copy = Made(named(".fade_target"), "copy")
        members = [Animation(self.ts, run_time=run_time)]
        self.key_map = dict(key_map or {})
        self.km = self._kmp = None
        if self.key_map:  # in the compile (no keys) it is made: the SDK refuses an entry the source does not hold
            self.km = Made(named(".km"), "VGroup", opaque=opaque)
            self._kmp = Made(named(".kmp"), "Group", (self.km, Made(named(".kmp'"), "copy")), opaque=opaque)
            members.append(Animation(self._kmp, run_time=run_time))
        if transform_mismatches:
            members.append(Animation(self.fs, run_time=run_time))
        elif fade_transform_mismatches:
            members.append(Animation(Made(named(".ftp"), "Group", (self.fs, Made(named(".ftp'"), "copy"))),
                                     run_time=run_time))
        else:
            members += [Animation(self.fs, run_time=run_time),
                        Animation(self.fade_target_copy, run_time=run_time, introducer=True)]
        group = Made(label, "Group", _remove_list_redundancies(
            [a.mobject for a in members if not a.is_introducer()]), opaque=opaque)
        super().__init__(*members, group=group, item=item, label=label)
        for m in (group, self.ts, self.fs, self.fade_target_copy, self.km, self._kmp):
            if m is not None:
                m.animation = self
        self._shape_groups: list[Made] = []
        self.to_remove = [mobject, self.fade_target_copy]

    def _bind(self, scene: SceneList) -> None:
        """Manim's construction of the internal groups, from the members as they stand (in the
        compile, `Unported` where an object of the source's family carries a record of an
        alignment, whose parts then may not be the model's: `SceneList._matched_edit`)."""
        scene._matched_edit(self.source, self.item)
        parts_of = self._parts or scene.family_members_with_points
        parts = parts_of(self.source)
        if self._key is None:
            self.ts.members = tuple(parts)
            scene._members_changed()
            return
        source_map: dict = {}
        for p in parts:
            source_map.setdefault(self._key(p), []).append(p)
        target_map: dict = {}
        for p in parts_of(self.to_add):
            target_map.setdefault(self._key(p), []).append(p)
        shape = {}
        for i, (k, members) in enumerate(source_map.items()):
            if i == len(self._shape_groups):
                self._shape_groups.append(Made(self._named(f".k{i}"), "VGroup", animation=self))
            shape[k] = self._shape_groups[i]
            shape[k].members = tuple(members)
        if self._ordered:  # the SDK's keys hash through strings, so a set's order would follow the hash seed
            matched = [k for k in source_map if k in target_map]
            unmatched = lambda: [k for k in source_map if k not in target_map]  # noqa: E731
        else:
            matched = set(source_map).intersection(target_map)
            unmatched = lambda: set(source_map).difference(target_map)  # noqa: E731
        self.ts.members = tuple(shape[k] for k in matched)
        if self.km is not None:
            mapped = []
            for k1, k2 in self.key_map.items():
                if k1 in source_map and k2 in target_map:
                    mapped.append(shape[k1])
                    source_map.pop(k1)
                    target_map.pop(k2)
            self.km.members = tuple(mapped)
            if not mapped:  # Manim makes no FadeTransformPieces: the play's group goes without it
                self.mobject.members = tuple(m for m in self.mobject.members if m is not self._kmp)
        self.fs.members = tuple(shape[k] for k in unmatched())
        scene._members_changed()

    def clean_up_from_scene(self, scene, remover: bool = False) -> None:
        scene._mark(self, "cleanup")
        scene.remove(self.mobject)
        scene.remove(*self.to_remove)
        scene.add(self.to_add)

    def _handles(self) -> list:
        return [self.mobject, self.source, self.to_add, self.ts, self.fs]


# -- plays and their order -------------------------------------------------------------
class _CoBegin:
    """Plays a `Parallel` split from one Manim play by their ends (`from_timeline`): they begin
    together as that play does, in Manim's two phases over the animations in authored order
    (`Scene.add_mobjects_from_animations`, then each one's `_setup_scene` and `begin`), at the
    first of their begins (`_apply`)."""

    def __init__(self, plays: list, animations: list):
        self.plays, self.animations = plays, animations
        self.play_of = {id(a): p for p in plays for a in p.animations}


class Play:
    """One `Scene.play` of `animations`; `item` is what it stands for, for messages.
    `handed` (`hand_over`, the default clock): its clean-ups and a handed Succession's
    member releases on a frame are applied before any start on that frame (`_Order`)."""

    handed = False

    def __init__(self, *animations, item=None):
        if not animations:
            raise ValueError("Called Scene.play with no animations")
        self.animations, self.item = list(animations), item
        self.run_time = max(a.run_time for a in self.animations)
        self._frames: dict = {}

    def _framed(self, fps) -> tuple[list, set]:
        got = self._frames.get(fps)
        if got is None:
            got = self._frames[fps] = _frame_activations(self, fps)
        return got

    def __repr__(self) -> str:
        return f"Play({', '.join(map(repr, self.animations))})"


class Seq:
    """Plays one after another."""

    def __init__(self, *children, item=None):
        self.children, self.item = [c for c in children if c is not None], item


class Par:
    """Branches that start at one instant; past their first set-ups the solve orders them,
    except where `timed` (the scene's frame, in Flicks): nothing under it is anchored and
    every length is fixed, so each event's time from the start lies in a window the
    solve cannot leave (`_windows`), and two events whose windows do not overlap, or
    that fall on one frame for certain, are ordered by them (the latter in authored
    order)."""

    def __init__(self, *children, item=None, timed: int | None = None):
        self.children, self.item = [c for c in children if c is not None], item
        self.timed = timed


_TIMED = True  # a Parallel whose times are fixed before the solve is ordered by them (`Par.timed`)
# An implementation limit, not part of the rule: a larger Parallel is left to the part rule
# whole (untimed: more refusals, never fewer), as ordering it compares every pair of its
# windows.
_TIMED_EVENTS = 400


def _frames(seconds: float, frame: int) -> tuple[int, int]:
    """A fixed length's whole frames as the solve may place it: exact where whole, else
    the floor and ceiling (`core.timing`: a beat that is not whole frames is a window)."""
    from palladion.core.timing import to_flicks

    n, rest = divmod(to_flicks(seconds), frame)
    return (n, n) if rest == 0 else (n, n + 1)


def _windows(node, t, frame: int) -> list:
    """A timed `Par`'s events (`t`, its tree of events) with the window of frames each can
    fall on from the group's start, in authored order: `(event, lo, hi)`. A play's begin
    at its start, its end a length later, a member's set-up within a frame of Manim's
    frame for it."""
    out: list = []

    def walk(n, tn, lo, hi):
        if isinstance(n, Play):
            a, b = _frames(n.run_time, frame)
            for ev in tn:
                if ev.kind == "begin":
                    out.append((ev, lo, hi))
                elif ev.kind == "end":
                    out.append((ev, lo + a, hi + b))
                else:  # Manim's frame j of the play; the build places the member within a frame of it
                    j = ev.data[0]
                    out.append((ev, lo + max(j - 1, 0), min(hi + j + 1, hi + b)))
            return lo + a, hi + b
        if isinstance(n, Seq):
            for c, tc in zip(n.children, tn, strict=True):
                lo, hi = walk(c, tc, lo, hi)
            return lo, hi
        ends = [walk(c, tc, lo, hi) for c, tc in zip(n.children, tn, strict=True)]
        return max((e[0] for e in ends), default=lo), max((e[1] for e in ends), default=hi)

    walk(node, t, 0, 0)
    return out


def _solved_step(ev, solved: dict) -> int | None:
    """The same absolute member boundary inside a play and between plays."""
    _, _, succession, k = ev.data
    members = succession.animations
    if ev.kind == "release" or k == len(members):
        span = solved.get(id(members[k - 1].item))
        return span[1] if span is not None else None
    span = solved.get(id(members[k].item))
    return span[0] if span is not None else None


def _solved_windows(node, t, solved: dict):
    """A `Par`'s events with their solved frames (the solve page's B6), absolute:
    `(event, lo, hi)` in authored order, or None where an event under it has no frame.
    `solved` maps the id of each SDK item (as played) to its interval's solved `(start,
    end)`. A play's begin is its first leaf's solved start and its end the latest solved
    end among its leaves; a `Succession` member's set-up is the member's own solved start,
    or, where the member has no interval, the window of Manim's frame for it from its
    play's begin; a `Succession`'s finish is its last member's solved end. Each event's
    window is narrowed by the play's own order of its events; where none is left (the
    solve contradicts the play's order), the `Contradicted` that names it, so the `Par`
    is ordered by the tree's windows and presence stops by that name (`_Order`)."""
    out: list = []
    contradicted: list = []

    def walk(n, tn) -> bool:
        if isinstance(n, Play):
            spans = [solved.get(id(getattr(a, "item", None))) for a in n.animations]
            if any(x is None for x in spans):
                return False
            b, e = spans[0][0], max(x[1] for x in spans)
            mine = []
            for ev in tn:
                if ev.kind == "begin":
                    mine.append((ev, b, b))
                elif ev.kind == "end":
                    mine.append((ev, e, e))
                else:
                    j = ev.data[0]
                    got = _solved_step(ev, solved)
                    mine.append((ev, got, got) if got is not None else (ev, b + max(j - 1, 0), min(b + j + 1, e)))
            given = list(mine)
            # the play gives its events in this order: each window narrowed by its neighbours'
            for i in range(1, len(mine)):
                ev, lo, hi = mine[i]
                mine[i] = (ev, max(lo, mine[i - 1][1]), hi)
            for i in range(len(mine) - 2, -1, -1):
                ev, lo, hi = mine[i]
                mine[i] = (ev, lo, min(hi, mine[i + 1][2]))
            bad = next((x for x in mine if x[1] < b or x[2] > e or x[1] > x[2]), None)
            if bad is not None:
                contradicted.append(Contradicted(n, given, (b, e)))
                return False
            out.extend(mine)
            return True
        return all(walk(c, tc) for c, tc in zip(n.children, tn, strict=True))

    if walk(node, t):
        return out
    return contradicted[0] if contradicted else None


class Contradicted:
    """A play whose events the build's solve places out of the play's own order (an
    off-grid Succession's finishes, rounded apart): `play`, its events with their solved
    frames in the play's order (`events`: `(event, lo, hi)`), and the play's frames
    (`span`). `text` states it as a fact."""

    def __init__(self, play, events: list, span: tuple):
        self.play, self.events, self.span = play, events, span

        def frames(lo, hi) -> str:
            return f"{lo}" if lo == hi else f"{lo}-{hi}"

        def what(ev) -> str:
            if ev.kind in ("begin", "end"):
                return ev.kind
            _, _, succession, k = ev.data
            return f"member {k + 1}'s set-up" if k < len(succession.animations) else "a Succession's finish"

        # a handed release before its set-up is one step of the play's, as presence names it
        listed = ", ".join(f"{what(ev)} {frames(lo, hi)}" for ev, lo, hi in events
                           if not (ev.kind == "release" and ev.data[3] < len(ev.data[2].animations)))
        self.text = (f"the build's solve places the events of the play of {_label(play)} out of the play's own order "
                     f"(in that order, on frames: {listed})")


def _flatten(t):
    for x in t:
        if isinstance(x, list):
            yield from _flatten(x)
        else:
            yield x


@dataclass(eq=False)
class PlayResult:
    """The lists after `play` and the writes of its clean-ups. `edited` is every owner's
    members that Manim's replace has changed so far, by the owner's id; `members(h)`
    reads a handle's members after the play."""

    play: Play
    mobjects: tuple
    foreground_mobjects: tuple
    writes: tuple
    edited: dict
    _scene: SceneList = field(repr=False)

    def members(self, h) -> tuple:
        got = self.edited.get(id(h))
        return got if got is not None else tuple(self._scene._authored.get(id(h)) or self._scene._read(h))


class _Plan:
    """A play's per-run state: which member of each Succession is active."""

    def __init__(self):
        self.active: dict[int, int] = {}


@dataclass(eq=False)
class _Event:
    kind: str  # "begin", "frame", "end"; "release": a handed Succession's member k - 1 finished and cleaned up
    play: Play
    node: object  # the Play's description node
    data: object = None  # ("frame": the activations, in order)
    index: int = 0


def _frame_activations(play: Play, fps: float) -> tuple[list, set]:
    """Each step of a Succession that Manim's frame loop takes, in the order it does:
    (frame, order, succession, k), the active member finished and member k set up (k
    below the member count; at it, the last member finished and none set up), and the
    member set-ups left for the finish. Manim's loop, on the
    frames `t` of `numpy.arange(0, run_time, 1 / fps)`, interpolates each animation of the
    play at `t / run_time`. A group maps that progress to its own time, `rate_func(progress)
    · max_end_time`: an AnimationGroup interpolates each member that time has begun and
    not left behind (`AnimationGroup.interpolate`); a Succession first advances while its
    time has reached the active member's end, setting each next member up
    (`next_animation`), then interpolates the active one. A ChangeSpeed hands its progress
    to what it holds. The arithmetic is Manim's, comparisons exact: a member whose end the
    clock reaches only up to rounding (a remapped clock's last value a rounding below 1) is
    set up by the finish, as Manim's is."""
    out: list = []
    state: dict = {}

    def interp(anim, alpha: float, j: int) -> None:
        if isinstance(anim, ChangeSpeed):
            interp(anim.animations[0], alpha, j)
            return
        if not isinstance(anim, AnimationGroup) or isinstance(anim, TransformMatchingShapes) or not anim.animations:
            return
        tau = float(anim.rate_func(alpha)) * anim.max_end_time
        timings, n = anim.timings, len(anim.animations)
        if isinstance(anim, Succession):
            k = state.get(id(anim), 0)
            while k < n and tau >= timings[k][1]:
                k += 1
                out.append((j, len(out), anim, k))
            state[id(anim)] = k
            if k < n:
                rt = anim.animations[k].run_time
                interp(anim.animations[k], (tau - timings[k][0]) / rt if rt != 0.0 else 1.0, j)
            return
        begun, finished, before = state.get(id(anim)) or ([False] * n, [False] * n, 0.0)
        back = tau < before
        for i, (s, e) in enumerate(timings):
            now_begun, now_finished = tau >= s, tau > e
            if (begun[i] or now_begun) and (not finished[i] or not now_finished):
                zero = e - s == 0
                sub = (tau - s) / ((e - s) if not zero else 1.0)
                if back:
                    sub = 0.0 if (sub < 0 or zero) else sub
                else:
                    sub = 1.0 if (sub > 1 or zero) else sub
                interp(anim.animations[i], sub, j)
            begun[i], finished[i] = now_begun, now_finished
        state[id(anim)] = (begun, finished, tau)

    for j, t in enumerate(np.arange(0, play.run_time, 1 / fps).tolist()):
        for a in play.animations:
            interp(a, t / a.run_time if a.run_time else 1.0, j)
    return out, {(id(s), k) for _, _, s, k in out if k < len(s.animations)}


def _events(node, fps, parents: dict, solved, parent=None):
    """`node`'s events as a tree of lists (a Play's: begin, its frame set-ups, end)."""
    parents[id(node)] = parent
    if isinstance(node, Play):
        steps: list = []
        for f in node._framed(fps)[0]:
            succession, k = f[2], f[3]
            if succession.handed:  # the finished member's release, then (if any) the next one's set-up
                steps.append(_Event("release", node, node, f))
                if k < len(succession.animations):
                    steps.append(_Event("frame", node, node, f))
            else:
                steps.append(_Event("frame", node, node, f))
        return [_Event("begin", node, node), *_releases_first(node, steps, solved), _Event("end", node, node)]
    if isinstance(node, (Seq, Par)):
        return [_events(c, fps, parents, solved, node) for c in node.children]
    raise TypeError(f"a timeline description holds Play, Seq and Par, not {type(node).__name__}")


def _releases_first(play: Play, steps: list, solved: dict | None) -> list:
    """Order member hand-offs inside a play by the same cuts as across plays.
    A replay tick can collapse distinct solved cuts or split a single one. Only
    independent releases precede set-ups at a cut: an instant member (including
    one nested under it) still needs its own set-up before it can finish."""
    if len(steps) < 2 or not any(e.kind == "release" for e in steps):
        return steps
    parent = {id(m): g for g in _all_animations(play.animations) for m in getattr(g, "animations", ())}

    def under(x, held) -> bool:  # `x` is `held` or below it
        while x is not held and id(x) in parent:
            x = parent[id(x)]
        return x is held

    span = solved.get(id(play.animations[0].item)) if solved is not None else None
    groups: dict[int, list] = {}
    for ev in steps:
        cut = _solved_step(ev, solved) if span is not None else None
        j = ev.data[0] if cut is None else cut - span[0]
        groups.setdefault(j, []).append(ev)

    out: list = []
    for j, group in sorted(groups.items()):
        if j == 0 or len(group) < 2:
            out += group
            continue
        set_up: list = []  # (succession, the member set up) so far on this frame
        free, rest = [], []
        for e in group:
            _, _, succession, k = e.data
            if e.kind == "release" and not any(succession is g or under(succession, m) for g, m in set_up):
                free.append(e)
                continue
            rest.append(e)
            if e.kind == "frame" and k < len(succession.animations):
                set_up.append((succession, succession.animations[k]))
        out += free + rest
    return out


class _Order:
    """The events in canonical order and the order the tree gives them (ancestor bitsets)."""

    def __init__(self, root, fps, solved: dict | None = None):
        self.solved = solved  # id(SDK item) -> its solved (start, end) in frames, or None: no solve to read
        self.par_windows: dict[int, list] = {}  # id(Par) -> its events' windows, for every Par ordered by them
        self.solved_pars: set[int] = set()  # the Pars ordered by solved frames (`_solved_windows`)
        # the plays the solve places out of their own order (`Contradicted`): each Par above
        # one is ordered by the tree's windows, and presence stops by its name
        self.contradicted: list[Contradicted] = []
        self.parents: dict = {}
        self.events: list[_Event] = []
        self.anc: list[int] = []
        self.concurrent = False
        self.plays: list[Play] = []
        self.windows: dict[int, tuple] = {}  # id(event) -> (timed Par, lo, hi): its window of frames (`_windows`)
        if root is not None:
            self._build(root, fps)

    def _build(self, root, fps):
        tree = _events(root, fps, self.parents, self.solved)

        timed: dict[int, list] = {}

        def flat(node, t):
            """A timed Par's events with their windows (`_windows`), in authored order."""
            got = timed.get(id(node))
            if got is None:
                got = timed[id(node)] = solved_of[id(node)] if id(node) in solved_of else _windows(node, t, node.timed)
                self.par_windows[id(node)] = got
                if id(node) not in solved_of:
                    for ev, lo, hi in got:
                        self.windows.setdefault(id(ev), (node, lo, hi))  # the first timed Par to order it, from its start
            return got

        solved_of: dict[int, list] = {}  # id(Par) -> its solved windows, where every event under it has a frame

        def is_timed(node, t):
            if isinstance(node, Par) and self.solved is not None:
                if id(node) not in solved_of:
                    got = _solved_windows(node, t, self.solved)
                    if isinstance(got, Contradicted):
                        if all(c.play is not got.play for c in self.contradicted):
                            self.contradicted.append(got)
                        got = None
                    if got is not None:
                        solved_of[id(node)] = got
                        self.solved_pars.add(id(node))
                if id(node) in solved_of:
                    return True
            return isinstance(node, Par) and bool(node.timed) and sum(1 for _ in _flatten(t)) <= _TIMED_EVENTS

        def sources(node, t):
            if isinstance(node, Play):
                return [t[0]]
            if isinstance(node, Seq):
                for c, tc in zip(node.children, t, strict=True):
                    s = sources(c, tc)
                    if s:
                        return s
                return []
            return [e for c, tc in zip(node.children, t, strict=True) for e in sources(c, tc)]

        def sinks(node, t):
            if isinstance(node, Play):
                return [t[-1]]
            if isinstance(node, Seq):
                for c, tc in reversed(list(zip(node.children, t, strict=True))):
                    s = sinks(c, tc)
                    if s:
                        return s
                return []
            return [e for c, tc in zip(node.children, t, strict=True) for e in sinks(c, tc)]

        def linear(node, t):
            """The authored order: the priority among events no edge orders."""
            if isinstance(node, Play):
                return list(t)
            if isinstance(node, Seq):
                return [e for c, tc in zip(node.children, t, strict=True) for e in linear(c, tc)]
            src = sources(node, t)
            ids = {id(e) for e in src}
            return src + [e for c, tc in zip(node.children, t, strict=True) for e in linear(c, tc)
                          if id(e) not in ids]

        preds: dict[int, list] = {}

        def edge(a, b):
            preds.setdefault(id(b), []).append(a)

        def relate(node, t):
            if isinstance(node, Play):
                for a, b in zip(t, t[1:]):
                    edge(a, b)
                return
            if is_timed(node, t):
                for c, tc in zip(node.children, t, strict=True):
                    relate(c, tc)
                src = sources(node, t)
                evs = flat(node, t)
                by_solve = id(node) in solved_of
                if by_solve:  # a source is an event at the Par's own solved start (none, where every
                    # branch starts later: then the solved frames alone order them)
                    at = {id(e): lo for e, lo, hi in evs if lo == hi}
                    own = self.solved.get(id(node.item)) if node.item is not None else None
                    first = own[0] if own is not None else min((lo for _, lo, _ in evs), default=0)
                    src = [e for e in src if at.get(id(e)) == first]
                for a, b in zip(src, src[1:]):
                    edge(a, b)
                ids = {id(e) for e in src}
                if src:  # every branch's first set-up before anything else in the group, as untimed
                    for e in linear(node, t):
                        if id(e) not in ids:
                            edge(src[-1], e)
                if by_solve:
                    _solved_edges(evs, preds, edge)
                    if sum(1 for c, tc in zip(node.children, t, strict=True) if linear(c, tc)) > 1:
                        self.concurrent = True
                    return
                for a, _, hi_a in evs:  # apart for certain: the earlier window first
                    for b, lo_b, _ in evs:
                        if hi_a < lo_b:
                            edge(a, b)
                # On one frame for certain: in authored order, as far as the tree's edges allow
                # (a play's begin before its end, a group's first set-ups first).
                ranked = {id(e): k for k, e in enumerate(_topological([e for e, _, _ in evs], preds))}
                frames: dict[int, list] = {}
                for e, lo, hi in evs:
                    if lo == hi:
                        frames.setdefault(lo, []).append(e)
                handed = any(e.play.handed for e, _, _ in evs)
                for same in frames.values():
                    same.sort(key=lambda e: ranked[id(e)])
                    if handed:  # the native contract: releases first (`_one_frame`)
                        same[:] = _one_frame(same, preds)
                    for a, b in zip(same, same[1:]):
                        edge(a, b)
                if sum(1 for c, tc in zip(node.children, t, strict=True) if linear(c, tc)) > 1:
                    self.concurrent = True
                return
            for c, tc in zip(node.children, t, strict=True):
                relate(c, tc)
            if isinstance(node, Seq):
                done = []
                for c, tc in zip(node.children, t, strict=True):
                    src = sources(c, tc)
                    if src and done:
                        for a in done:
                            for b in src:
                                edge(a, b)
                    snk = sinks(c, tc)
                    if snk:
                        done = snk
                return
            # An untimed Par: nothing proves how its branches' times relate (an anchor, a hold
            # the solve sizes, a group's rate function), so no edge joins two branches.
            if sum(1 for c, tc in zip(node.children, t, strict=True) if linear(c, tc)) > 1:
                self.concurrent = True

        relate(root, tree)
        self.events = _topological(linear(root, tree), preds)
        for i, e in enumerate(self.events):
            e.index = i
        for e in self.events:
            bits = 0
            for p in preds.get(id(e), ()):
                bits |= self.anc[p.index] | (1 << p.index)
            self.anc.append(bits)
        # Descendants, for the order check: built backwards over the direct successors.
        succ: list[list[int]] = [[] for _ in self.events]
        for e in self.events:
            for p in preds.get(id(e), ()):
                succ[p.index].append(e.index)
        self.desc = [0] * len(self.events)
        for i in range(len(self.events) - 1, -1, -1):
            bits = 0
            for k in succ[i]:
                bits |= self.desc[k] | (1 << k)
            self.desc[i] = bits
        seen = set()
        for e in self.events:
            if id(e.play) not in seen:
                seen.add(id(e.play))
                self.plays.append(e.play)


def _solved_edges(evs: list, preds: dict, edge) -> None:
    """The order solved frames give a `Par`'s events (`evs`, `(event, lo, hi)`): an event on
    one frame for certain before every event on a later one, and events on one frame for
    certain in authored order as far as the edges so far allow (a play's begin before its
    end, a group's first set-ups first); an event with a window of frames (a set-up with
    no interval of its own) before or after another only where their windows are apart.
    The events on one frame for certain form one chain, so its edges are linear in their
    number."""
    ranked = {id(e): k for k, e in enumerate(_topological([e for e, _, _ in evs], preds))}
    exact = sorted(((lo, ranked[id(e)], e) for e, lo, hi in evs if lo == hi), key=lambda x: x[:2])
    chain = [e for _, _, e in exact]
    if any(e.play.handed for e, _, _ in evs):  # the native contract (`_one_frame`), frame by frame
        frames: dict = {}
        for lo, _, e in exact:
            frames.setdefault(lo, []).append(e)
        chain = [e for _, same in sorted(frames.items()) for e in _one_frame(same, preds)]
    for a, b in zip(chain, chain[1:]):
        edge(a, b)
    wide = [(e, lo, hi) for e, lo, hi in evs if lo != hi]
    for w, lo_w, hi_w in wide:
        for e, lo, hi in evs:
            if e is w:
                continue
            if hi < lo_w:
                edge(e, w)
            elif hi_w < lo:
                edge(w, e)


def _one_frame(same: list, preds: dict) -> list:
    """The native contract's order of the events a solved (or timed) `Par` puts on one frame
    (`same`, in an order the edges so far agree with; plays marked `handed`): every
    *release* (a play's end or a handed Succession member's release with no start on this
    frame before it in its own play: what ended a clip that began earlier) before every
    other event there, in every branch, so a start on the frame reads the lists after every
    hand-off on it; each part keeps the given order. The releases are closed under the
    edges' predecessors (a predecessor that is not one is a start or follows one), so the
    order still agrees with every edge. Two events of one part stay in the order given, as
    every pair of events on one frame did before: what the solve leaves simultaneous is
    judged by the conflict checks that already read that order (`listpresence`'s stop of a
    begin taken before an end), not reordered here."""
    on = {id(e) for e in same}
    begun: set = set()  # a start, or after one, on this frame in its own play
    for e in same:
        for p in preds.get(id(e), ()):
            if id(p) in on and (p.kind in ("begin", "frame") or id(p) in begun):
                begun.add(id(e))
                break
    released = [e for e in same if e.kind in ("end", "release") and id(e) not in begun]
    gone = {id(e) for e in released}
    return released + [e for e in same if id(e) not in gone]


def _topological(events: list, preds: dict) -> list:
    """`events` in an order every edge among them agrees with (`preds`: id -> the events
    before it), ties by their order in `events` (Kahn's, by least position)."""
    import heapq

    pos = {id(e): k for k, e in enumerate(events)}
    succ: dict[int, list] = {}
    need = [0] * len(events)
    for e in events:
        for p in preds.get(id(e), ()):
            k = pos.get(id(p))
            if k is not None:
                succ.setdefault(k, []).append(pos[id(e)])
                need[pos[id(e)]] += 1
    ready = [k for k in range(len(events)) if not need[k]]
    heapq.heapify(ready)
    out = []
    while ready:
        k = heapq.heappop(ready)
        out.append(events[k])
        for j in succ.get(k, ()):
            need[j] -= 1
            if not need[j]:
                heapq.heappush(ready, j)
    if len(out) != len(events):
        raise AssertionError("the timeline's order of events has a cycle (an internal error of the scene-list model)")
    return out


def _bind_all(play, scene) -> None:
    """At a play's begin, before its additions: the groups its matching transforms (and
    `ShowSubmobjectsOneByOne`) build from the members as they stand."""
    for a in _all_animations(play.animations):
        if isinstance(a, (TransformMatchingShapes, ShowSubmobjectsOneByOne)):
            a._bind(scene)
        if isinstance(a, TransformMatchingShapes) and getattr(scene, "_guarded", False):
            # its own `Transform` aligns the groups of the source's parts with the target's
            # (`_guard`'s record of what it groups, with no pairing; a step through a group
            # the model does not know is refused as it is)
            for x in scene.get_family(a.mobject):
                if isinstance(x, Made) and x.opaque:
                    continue
                scene._pads.setdefault(id(x), {"item": a.item, "play": play, "source": a.source,
                                               "target": a.to_add, "fact": "unknown"})


def _apply(ev: _Event, scene: SceneList, plans: dict, fps: float) -> None:
    play = ev.play
    scene._play = play  # the play a guard's record names as its own (`_guard`, `SceneList._padded_edit`)
    plan = plans.setdefault(id(play), _Plan())
    co = getattr(play, "co", None) if ev.kind == "begin" else None
    if co is not None:
        if ("co", id(co)) in plans:  # begun with the first of its plays
            return
        plans[("co", id(co))] = True
        for p in co.plays:
            plans[id(p)] = _Plan()
            scene._play = p
            _guard(p, scene)
            _bind_all(p, scene)
        scene._play = play
        scene._doing = (None, "start")
        scene.add_mobjects_from_animations(co.animations)
        for a in co.animations:
            scene._doing = (a, "start")
            a._setup_scene(scene)
            a.begin(scene, plans[id(co.play_of[id(a)])])
        return
    if ev.kind == "begin":
        plans[id(play)] = plan = _Plan()
        _guard(play, scene)
        _bind_all(play, scene)
        scene._doing = (None, "start")  # what a stop names as its cause: the play's adding its subjects
        scene.add_mobjects_from_animations(play.animations)
        for a in play.animations:
            scene._doing = (a, "start")
            a._setup_scene(scene)
            a.begin(scene, plan)
    elif ev.kind == "release":  # a handed Succession's active member finishes and is cleaned up
        _, _, succession, k = ev.data
        scene._doing = (succession, "clean-up")
        active = plan.active.get(id(succession), 0)
        succession.animations[active].finish(scene, plan)
        _handed_off(succession, active, scene)
        if k == len(succession.animations):
            plan.active[id(succession)] = k
    elif ev.kind == "frame":
        _, _, succession, k = ev.data
        scene._doing = (succession, "set-up")
        # Manim's `next_animation`: the active member finishes, the next (if any) is set up
        # (a handed Succession's member finished at its own release).
        if not succession.handed:
            succession.animations[plan.active.get(id(succession), 0)].finish(scene, plan)
        if k < len(succession.animations):
            _activate(succession, k, scene, plan)
        else:
            plan.active[id(succession)] = k
    else:
        for a in play.animations:
            scene._doing = (a, "clean-up")
            a.finish(scene, plan)
            a.clean_up_from_scene(scene)
        del plans[id(play)]  # only an open play keeps a plan


# `_guard`'s exact record of an alignment alone in its play (`_aligned`), and the held side's
# record of one met in it (`_HOLDS`); off, every alignment records both families as possibly
# changed
_EXACT_ALIGNMENT = True


def _holds():
    """The ported kinds that align (exact class) whose partner Manim aligns as a copy, each
    with the pinned Manim 0.20.1 source that shows it (manim/animation/): a met alignment of
    one records the family of the object it holds alone (records are per object, so a member
    of both families is reached through the held side's); any other kind records both."""
    return {
        # `Transform.begin` aligns `self.mobject` with `self.target_copy`, a copy of the target,
        # never the target (transform.py:199-211); `ReplacementTransform` keeps that begin
        Transform, ReplacementTransform,
        # `Transform`'s, with the target as its mobject and the source as its target
        # (transform.py:309-310)
        TransformFromCopy,
        # its group holds the source and a copy of the target (transform.py:846); its begin
        # aligns the source's members with that copy's (transform.py:925), and its clean-up's
        # `restore` aligns the source with its state saved at construction (transform.py:842, 890)
        FadeTransformPieces,
        # the same group and clean-up; its begin is `Animation.begin` alone (transform.py:858)
        FadeTransform,
    }


def _never_edits(b) -> bool:
    """`b`, an animation of a play, is of a kind (exact class, the model's or its SDK item's)
    whose own steps never change a member list, by the pinned Manim 0.20.1 source
    (manim/animation/); every other kind that meets an alignment's families counts:
    `Indicate` aligns its mobject with a scaled, coloured copy of itself
    (indication.py:164-167); `FadeIn`'s target is its mobject (fading.py:139-140) and
    `FadeOut`'s a faded copy of it (fading.py:187-188, 90), each aligned as a copy
    (transform.py:199-211); `AnimationGroup`, `LaggedStart`, `Succession` and `ChangeSpeed`
    set up, begin, finish and clean up by their members' (composition.py:86-116, 238-260,
    297; speedmodifier.py:285-296), each member judged as itself."""
    from palladion.animation.fading import FadeIn as _SdkFadeIn, FadeOut as _SdkFadeOut
    from palladion.animation.indication import Indicate as _SdkIndicate

    return type(b) in (Indicate, FadeIn, FadeOut, AnimationGroup, LaggedStart, Succession, ChangeSpeed) or \
        type(getattr(b, "item", None)) in (_SdkIndicate, _SdkFadeIn, _SdkFadeOut) and \
        type(b) in (Animation, Transform)


class _GuardIndex:
    """`_guard`'s view of one play, built once per run (the play's animations and the
    handed marks do not change while it runs): `anims` (every animation, in order),
    `parent`, `paths` (per animation, `(id(succession), k)` for each handed Succession above
    it, innermost first: the member it falls under) and `at` (the alignments guarded at each
    set-up: None at the play's begin, else the handed Succession's id and member index)."""

    def __init__(self, play: Play):
        self.anims = list(_all_animations(play.animations))
        self.parent: dict = {}
        index: dict = {}
        for g in self.anims:
            for k, m in enumerate(getattr(g, "animations", ())):
                self.parent[id(m)], index[id(m)] = g, k
        self.paths: dict = {}
        self.at: dict = {}
        aligns = (Transform, ReplacementTransform, TransformFromCopy, FadeTransformPieces, FadeTransform)
        for a in self.anims:  # a group before its members (`_all_animations`), so a path extends its group's
            g = self.parent.get(id(a))
            path = () if g is None else self.paths[id(g)]
            if isinstance(g, Succession) and g.handed:
                path = ((id(g), index[id(a)]), *path)
            self.paths[id(a)] = path
            if type(a) in aligns:
                late = next(((g, k) for g, k in path if k > 0), None)  # the set-up it is guarded at
                self.at.setdefault(late, []).append(a)


def _guard(play: Play, scene: SceneList, at: tuple | None = None) -> None:
    """In the compile (`run`'s `guard`), at a play's begin: records each object of the
    scene's own whose member list an alignment of the play (a `Transform`,
    `ReplacementTransform`, `TransformFromCopy`, `FadeTransformPieces` or `FadeTransform`)
    may change (`_pads`). Any list edit through one from then on raises `Unported`
    (`SceneList._padded_edit`); every other read of it is the model's, as the copies are
    faded and never named. The model does not order the begins inside a play, nor what
    another play open beside it does: the exact record (`_aligned`) is kept for an alignment
    whose play has no `Par` above it in the timeline's tree (`scene._open`: no other play is
    open between its begin and its clean-up; a `Seq`'s children do not overlap, and a group
    is one play) and that no other animation of its play meets (no
    family of what it plays holds an object of either side's family; a kind that never
    changes a member list does not count, `_never_edits`); for any other the held side's
    family is recorded, with no pairing (`_holds`; `FadeTransform`'s clean-up
    restores its source, which aligns it with its state at the play's start). A
    `TransformMatchingShapes` stops at its `_bind` where its source's family holds a
    recorded object, and its own `Transform` of the groups of its source's parts records
    their families after it (`_apply`).

    A handed Succession's members (`hand_over`) play one after another, each as a play
    of its own does: a member after the first is guarded when it is set up (`at`, the
    Succession's id and the member's index), over the families as they stand then, and
    an animation in another of its members does not meet it."""
    if not getattr(scene, "_guarded", False):
        return
    cache = scene.__dict__.setdefault("_guard_index", {})
    index = cache.get(id(play))
    if index is None or index[0] is not play:
        index = cache[id(play)] = (play, _GuardIndex(play))
    index = index[1]
    anims, parent, paths = index.anims, index.parent, index.paths
    for a in index.at.get(at, ()):
        mine = dict(paths[id(a)])

        def apart(b) -> bool:  # in a different member of one handed Succession than `a`
            return any(g in mine and mine[g] != k for g, k in paths[id(b)])

        if type(a) in (Transform, ReplacementTransform, TransformFromCopy):  # a TransformFromCopy's mobject is its target
            held, other, pieces = a.mobject, a.target_mobject, False
            named = (other, held) if type(a) is TransformFromCopy else (held, other)
        elif type(a) in (FadeTransformPieces, FadeTransform):
            held, other, pieces = a.source, a.to_add_on_completion, True
            named = (held, other)
        else:
            continue
        up, p = {id(a)}, a
        while id(p) in parent:
            p = parent[id(p)]
            up.add(id(p))
        sides = scene.family(held) | scene.family(other)
        met = any(id(b) not in up and not _never_edits(b) and not apart(b) and
                  any(sides & scene.family(h) for h in b._handles() if h is not None) for b in anims)
        if met or not _EXACT_ALIGNMENT or id(play) in getattr(scene, "_open", ()):
            sides_ = [held] if _EXACT_ALIGNMENT and type(a) in _holds() else [held, other]
            marks = [(x, {"fact": "unknown"}) for f in sides_ for x in scene.get_family(f)]
        else:
            marks = _aligned(scene, held, other, pieces) if type(a) is not FadeTransform else []
        for x, fact in marks:
            scene._pads.setdefault(id(x), {"item": a.item, "play": play, "source": named[0], "target": named[1],
                                           **fact})


def _aligned(scene: SceneList, held, other, pieces: bool = False) -> list:
    """`(x, fact)` for each object of `held`'s family (the scene's own) whose member list
    Manim's alignment of `held` with a copy of `other` may change, followed over the
    model's members as `Mobject.align_data` recurses: `null_point_align` pushes an object
    with points of its own into a copy among its members where its partner has none
    ("push"), and `align_submobjects` pads the shorter member list of a pair with copies
    ("pad"), after which each member is aligned with its partner at its place (a copy's
    partner is a copy). Where the members Manim holds may not be the model's (an object
    the alignment reaches twice or an earlier alignment marked, or a partner an earlier
    alignment marked, whose own points and members then may not be the model's; its
    owner's member count is), every object of the family below that pair is marked
    ("unknown"): the record may say more than Manim changed, never less. `pieces`: `FadeTransformPieces`' `align_submobjects` of
    `held`'s own member list alone."""
    pads = getattr(scene, "_pads", {})
    marks: list = []
    seen: set = set()

    def unknown(x, why: str, at=None) -> None:
        for y in scene.get_family(x):
            marks.append((y, {"fact": "unknown", "at": x, "why": why, "partner": at}))

    def node(o, depth: int = 0) -> tuple:
        kids = scene.submobjects(o) if depth < 64 else ()
        return scene.has_points(o), [node(c, depth + 1) for c in kids], o

    def spread(items: list, target: int, copy) -> list:
        """`add_n_more_submobjects`: each item followed by its copies, to `target` in all."""
        curr = len(items)
        if curr == 0:
            return [copy(None)] * target
        out, last = [], None
        for j in range(target):
            i = j * curr // target
            out.append(items[i] if i != last else copy(items[i]))
            last = i
        return out

    def walk(h, part: tuple) -> None:
        o_points, o_members, o = part
        if id(h) in seen or id(h) in pads:
            unknown(h, "twice" if id(h) in seen else "earlier")
            return
        seen.add(id(h))
        if o is not None and id(o) in pads:
            unknown(h, "other", o)
            return
        h_points, h_members = scene.has_points(h), list(scene.submobjects(h))
        if not pieces:
            if not h_points and o_points:  # the copy pushes itself into its own members
                o_points, o_members = False, o_members + [(True, [], o)]
            elif h_points and not o_points:
                h_points, h_members = False, h_members + [None]
                marks.append((h, {"fact": "push", "partner": o}))
        if len(h_members) < len(o_members):
            marks.append((h, {"fact": "pad", "partner": o, "counts": (len(h_members), len(o_members))}))
            h_members = spread(h_members, len(o_members), lambda x: None)
        elif len(o_members) < len(h_members):
            o_members = spread(o_members, len(h_members), lambda x: x if x is not None else (True, [], o))
        if pieces:
            return
        for x, y in zip(h_members, o_members, strict=True):
            if x is not None:
                walk(x, y)

    walk(held, node(other))
    return marks


def _all_animations(animations):
    for a in animations:
        yield a
        yield from _all_animations(getattr(a, "animations", ()))


def _label(x) -> str:
    if isinstance(x, Play) and len(x.animations) > 1 and all(a.item is not None for a in x.animations):
        return " with ".join(_label(a) for a in x.animations)
    item = getattr(x, "item", None)
    if item is not None:
        site = getattr(item, "site", None)
        if site is not None:
            return f"{type(item).__name__} at {site[0]}:{site[1]}"
        return repr(item)
    return repr(x)


def run(scene: SceneList, timeline, *, fps: float = 60, check_order: bool = True,
        marks: dict | None = None, name=None, guard: bool = False, solved: dict | None = None) -> list[PlayResult]:
    """Plays `timeline` (a `Play`, `Seq` or `Par`, or None) on `scene` and returns one
    `PlayResult` per play, in the order applied. Raises `ManimRaises` where Manim would,
    `Unmodelled` where the play reaches what the model does not port, and `OrderRefused`
    where two edits the solve orders are not shown to commute (`_check_order`).

    `marks`, a dict, is filled with where each animation that stands for an SDK item
    (`Animation.item`) stands in `scene.writes` in the order applied: `(id(item),
    "start")` at its begin, and `(id(item), "cleanup")` before a clean-up of it that takes
    its subject off (a remover's, a replacement's, `FadeTransform`'s and
    `TransformMatchingShapes`'), with the index of the event (in the order applied) it
    was marked in; `scene.write_events` keeps the event of each write, and
    `scene.applied` the events and the tree's order of them (`_Order`: `anc`, `desc`).
    `name(h)`, given, is the text an `OrderRefused` names a handle by. `guard`: a play of
    a kind the model does not port raises `Unported` at its begin (`_guard`; the compile's
    table runs so, the differential replay of Manim's record without). `solved`, given, is
    the build's solved frames by SDK item (`_Order`): a `Par` every event under which has
    a frame is ordered by them."""
    order = _Order(timeline, fps, solved)
    scene.contradicted = list(order.contradicted)  # the Pars ordered by the tree's windows (`Contradicted`)
    scene.start_run(timeline, guard=guard)
    if not order.events:
        return []
    check = check_order and order.concurrent
    entries, foreground = list(scene.mobjects), list(scene.foreground_mobjects)
    scene._marks = marks
    if marks is not None:
        scene.applied = order
    try:
        results, per_event, present = _run(scene, order, fps, check)
    except (ManimRaises, Unmodelled) as e:
        # The order applied stops here; a pair the solve may order otherwise is judged on what
        # was played (and the replace that found nothing) before the stop is reported.
        if check and getattr(e, "partial", None) is not None:
            scene._marks = None
            _check_order(order, scene, e.partial[0], entries, foreground, name, e.partial[1], e.partial[2])
        raise
    finally:
        scene._marks = None
    if check:
        _check_order(order, scene, per_event, entries, foreground, name, present)
    return results


def _under_par(node, under: bool = False) -> set:
    """The ids of the plays of the tree `node` that have a `Par` above them."""
    if isinstance(node, Play):
        return {id(node)} if under else set()
    if isinstance(node, (Seq, Par)):
        return set().union(*(_under_par(c, under or isinstance(node, Par)) for c in node.children))
    return set()


def _play_of(order: _Order, construct):
    """The play that holds the model animation `construct`, else None."""
    return next((p for p in order.plays if any(a is construct for a in _all_animations(p.animations))), None)


def _origins(scene: SceneList, ids: set) -> list:
    """The foreground entries before the timeline (`scene._fg_start`) whose family, then or
    now, holds an object of `ids`, or one Manim's replacements put an object of `ids` in
    place of (followed back through every write): the entries what the foreground holds of
    `ids` comes from."""
    lineage, grew = set(ids), True
    while grew:
        grew = False
        for w in scene.writes:
            if id(w.target) in lineage and id(w.source) not in lineage:
                lineage.add(id(w.source))
                grew = True
    return [f for f, fam in getattr(scene, "_fg_start", ()) if fam & lineage or scene.family(f) & lineage]


def _run(scene: SceneList, order: _Order, fps: float, check: bool = False) -> tuple:
    present: dict[int, set] = {}  # a quiet play's begin (`_quiet`) -> the family members on the scene before it
    results: list[PlayResult] = []
    play_writes: dict[int, list] = {}
    per_event: list[tuple] = []  # per event, its writes
    raised, after = None, 0  # the first raise of Manim's, and the events the tree proves after a raise
    for ev in order.events:
        if after >> ev.index & 1:
            per_event.append(())
            continue
        n = len(scene.writes)
        if check and _QUIET and ev.kind == "begin" and _quiet(ev.play):
            present[ev.index] = scene.get_mobject_family_members()
        try:
            scene.apply_event(ev, fps)
        except (ManimRaises, Unmodelled) as e:
            attempt = getattr(e, "attempt", None)
            per_event.append(tuple(scene.writes[n:]) + ((attempt,) if attempt is not None else ()))
            if isinstance(e, ManimRaises):
                # Only what the tree proves after the raise is past it in every order: the
                # rest plays on (and is judged) as if no raise had happened.
                after |= order.desc[ev.index]
                if raised is None:
                    raised = ManimRaises(f"{_label(ev.play)}: in Manim this play raises: {e}")
                    raised.construct, raised.event = None, ev
                    raised.attempt = attempt
                continue
            per_event += [()] * (len(order.events) - len(per_event))
            out = Unmodelled(f"{_label(ev.play)}: {e}")
            out.unported = e if isinstance(e, Unported) else None
            out.partial = (per_event, present, after)
            out.construct, out.event = getattr(e, "construct", None), ev
            out.cause = getattr(scene, "_doing", (None, ""))
            source = getattr(out.construct, "source", None)
            fg = scene._families(scene.foreground_mobjects)
            meet = getattr(e, "meet", None)
            out.meet = meet  # the ids the step took out of what holds the groups (None: a replace's)
            out.foreground = [] if source is None or meet is None else \
                [m for m in scene.get_family(source) if id(m) in fg and id(m) in meet]
            src = set() if source is None else scene._families([source])
            out.entries = [] if meet is None else \
                [f for f in scene.foreground_mobjects if scene.family(f) & (src or meet)]
            out.fg_ids = fg
            out.play = _play_of(order, out.construct)
            out.origins = _origins(scene, {id(m) for m in out.foreground} | src) if out.foreground else []
            raise out from None
        play_writes.setdefault(id(ev.play), []).extend(scene.writes[n:])
        per_event.append(tuple(scene.writes[n:]))
        if ev.kind == "end":
            results.append(PlayResult(ev.play, tuple(scene.mobjects), tuple(scene.foreground_mobjects),
                                      tuple(play_writes[id(ev.play)]),
                                      {k: tuple(v) for k, v in scene.edited.items()}, scene))
    if raised is not None:
        raised.partial = (per_event, present, after)
        raise raised
    return results, per_event, present


def _check_order(order: _Order, scene: SceneList, per_event: list, entries: list, foreground: list,
                 name=None, present=None, skipped: int = 0) -> None:
    """The order rule: two events the tree leaves unordered (in different plays, each
    able to change a list: `_inert`) are refused when the list edits of **both** involve
    one relevant replacement. Exactly:

    - The scene's **parts**: every object the run reaches, joined to its members, in any
      state the run reaches (as authored, with every target a replacement wrote into an
      owner, and the `Group` a play of an animation group puts on the list over its
      subjects). A part is closed: an object whose family meets it is in it.
    - An event's **reach**: the families of the handles its list edits are given
      (`_edited`: what a begin or a member's set-up can add, what an end's clean-ups and
      finishes add, remove or replace), and the families of the foreground entries: an
      `add` takes them out and puts them back on top, and a removal can change the
      foreground list every later `add` reads (closed by default: no live event is
      proved apart from the foreground).
    - A replacement `R` (each write of the run, source `s`, target `t`) is **relevant**
      to the pair when the tree puts it before neither of the two (it is one of them,
      after them, or unordered against them). An event **involves** `R` when its reach
      meets the part that holds `s` or the part that holds `t`.

    Why this cannot let an order-dependent pair through: an edit changes the scene's
    list, the foreground list, or the members of an entry `restructure_mobjects` splits,
    which it splits only where the entry's family meets what it removes (an `add` first
    removes what it adds, and the foreground); all of that is in its reach. So an event
    that does not involve `R` never adds, removes or splits an entry of `R`'s parts, and
    never changes whether an object of them is on the scene (all an `add` of a played
    subject asks). `R`'s search reads only those entries, in their order, and the
    foreground list, which no event reorders; so swapping that event with a neighbour
    the tree leaves unordered changes nothing `R` reads, nor what the neighbour does to
    it. Every order the solve can give is reached from the canonical one by such swaps,
    and each of the compile's answers (where every replacement writes, whether Manim
    raises, what every owner holds, which only writes change) is one replacement's. An
    owner Manim wrote into is in the part of the source it wrote over.

    - A play that neither introduces, removes nor cleans up into a list (`_quiet`: an
      `Indicate`, an `.animate`) makes no list edit when each of its subjects is on the
      scene at its begin in the order applied and no event the tree leaves unordered
      against it reaches the subjects' families: then in every order its subjects are on
      the scene as it begins, and its begin adds nothing. (Its subject merely on the
      scene, with no unordered edit removing it or a group holding it, is not enough: an
      unordered removal of a member splits the group off the list, and the play adds it
      back.)

    Where Manim raises, the run goes on through every event the tree does not prove after
    the raise, as if it had not happened, and the pairs are judged on all of it, the
    replace that found nothing among its writes: another order the solve may give does not
    raise there. Where a play reaches what the model does not port, the pairs are judged on
    what was played before it (the compile refuses the scene all the same). An event the
    tree leaves unordered against a TransformMatchingShapes' play that reaches its source
    may take its internal groups apart in another order: `Unmodelled`
    (`_check_open_groups`).

    Not judged: whether the two orders differ. A refused scene whose answers do not
    depend on the order is an over-refusal: the edits share a part but happen to commute
    (two removals of one member, say). Its count on the generated timelines, by shape,
    is in the V3 record."""
    events = order.events
    inv = _involvement(order, scene, per_event, entries, foreground)
    involves, before, every = inv["involves"], inv["before"], inv["every"]
    for k, got in (present or {}).items():  # a quiet play whose subjects stay on the scene in every order
        subjects = [a.mobject for a in events[k].play.animations]
        if not all(id(m) in got for m in subjects):
            continue
        fam = frozenset().union(*(inv["family"](m) for m in subjects))
        if all(r is None or r.isdisjoint(fam) or order.anc[k] >> x & 1 or order.desc[k] >> x & 1
               or events[x].play is events[k].play for x, r in enumerate(inv["reach"])):
            involves[k] = 0
    _check_open_groups(order, inv, skipped)
    cand = [k for k in range(len(events)) if involves[k]]
    for a_i, i in enumerate(cand):
        for j in cand[a_i + 1:]:
            if order.anc[j] >> i & 1 or events[i].play is events[j].play:
                continue
            both = involves[i] & involves[j] & every & ~(before[i] | before[j])
            if both:
                w = inv["writes"][both.bit_length() - 1][1]
                chains = tuple(_chain(inv, k, w) for k in (i, j))
                raise _order_refused(order, events[i], events[j], w, chains, inv["members"], name)


def _check_open_groups(order: _Order, inv: dict, skipped: int = 0) -> None:
    """A TransformMatchingShapes' internal groups (which the model does not port) are on
    Manim's list while its play runs; an event the tree leaves unordered against that
    span whose reach meets its source's family may take them apart in an order the solve
    gives, where the order applied did not: `Unmodelled` (`possible`), naming the first.
    An event the tree proves after a Manim raise (`skipped`) is in no order Manim plays:
    neither as the play nor as the step is it judged."""
    events, reach = order.events, inv["reach"]
    ends = {id(ev.play): ev.index for ev in events if ev.kind == "end"}
    for b in events:
        if b.kind != "begin" or skipped >> b.index & 1:
            continue
        for a in _all_animations(b.play.animations):
            if not (isinstance(a, TransformMatchingShapes) and a._key is None):
                continue
            fam = inv["family"](a.source)
            e = ends.get(id(b.play), b.index)
            for x, r in enumerate(reach):
                if r is None or events[x].play is b.play or order.anc[b.index] >> x & 1 or order.desc[e] >> x & 1 \
                        or skipped >> x & 1:
                    continue
                if r.isdisjoint(fam):
                    continue
                ev = events[x]
                doing = next((d for d in ev.play.animations
                              if any(not inv["family"](h).isdisjoint(fam) for h in d._handles() if h is not None)),
                             ev.play.animations[0])
                out = Unmodelled(f"{_label(ev.play)} may take apart the internal groups of {_label(b.play)} in an "
                                 "order the model cannot establish from the timeline's structure (Manim's "
                                 "TransformMatchingShapes' groups depend on shape matching, which this model does "
                                 "not port)")
                out.construct, out.event, out.possible = a, ev, True
                out.cause = (doing, {"begin": "start", "end": "clean-up", "release": "clean-up of a member"}.get(ev.kind, "set-up of a member"))
                out.meet, out.foreground, out.entries, out.fg_ids = None, [], [], set()
                out.play, out.origins = b.play, []
                raise out


def _involvement(order: _Order, scene: SceneList, per_event: list, entries: list, foreground: list) -> dict:
    """`_check_order`'s terms: `writes` (event index, `Write`), per event the
    replacements it involves (`involves`, bits over `writes`) and those the tree puts
    before it (`before`), `every` (all bits), `reach` per event (None for an inert one),
    `family(x)`, and for `_chain`: `starts` per event, `members` (by id, every state)
    and `objects` (by id)."""
    events = order.events
    writes = [(k, w) for k, ws in enumerate(per_event) for w in ws]
    members: dict[int, list] = {}
    objects: dict[int, object] = {}

    def members_of(x) -> list:
        got = members.get(id(x))
        if got is None:
            objects[id(x)] = x
            got = list(x.members) if isinstance(x, Made) else list(scene._authored.get(id(x)) or scene._read(x))
            got += scene.edited.get(id(x), ())
            members[id(x)] = got
        return got

    for _, w in writes:
        if w.owner is not None:
            members_of(w.owner).append(w.target)
    fam: dict[int, frozenset] = {}

    def family(x) -> frozenset:
        got = fam.get(id(x))
        if got is None:
            out, stack = set(), [x]
            while stack:
                y = stack.pop()
                if id(y) not in out:
                    out.add(id(y))
                    stack.extend(members_of(y))
            got = fam[id(x)] = frozenset(out)
        return got

    fg = list(foreground) + [w.target for _, w in writes if w.owner is None and w.list_name == "foreground_mobjects"]
    fg_reach = frozenset().union(*(family(f) for f in fg))
    for x in entries:  # the scene's entries as the run began: what holds a source may be on no play
        family(x)
    reach: list = [None] * len(events)
    starts: list = [()] * len(events)  # per event, the handles its edits are given (and the foreground's)
    for k, ev in enumerate(events):
        if not _inert(ev):
            hs = _edited(ev)
            got = frozenset().union(*(family(h) for h in hs))
            # Every live event reaches the foreground's families: an add puts them back on top,
            # and a removal may change the foreground list every later add reads (A.1).
            reach[k] = got | fg_reach
            starts[k] = tuple(hs) + tuple(fg)
    parent: dict[int, int] = {}  # the parts of the scene joined through members, in any state

    def find(x: int) -> int:
        while parent.setdefault(x, x) != x:
            parent[x] = parent[parent[x]]
            x = parent[x]
        return x

    for x in list(objects.values()):
        for m in members_of(x):
            a, b = find(id(x)), find(id(m))
            if a != b:
                parent[a] = b
    part: dict[int, set] = {}
    for k in list(parent):
        part.setdefault(find(k), set()).add(k)
    holders = [frozenset(part.get(find(id(w.source)), {id(w.source)}) | part.get(find(id(w.target)), {id(w.target)}))
               for _, w in writes]
    involves = [0 if r is None else sum(1 << q for q, h in enumerate(holders) if not r.isdisjoint(h)) for r in reach]
    before = [sum(1 << q for q, (r, _) in enumerate(writes) if order.anc[k] >> r & 1) for k in range(len(events))]
    return {"writes": writes, "involves": involves, "before": before, "every": (1 << len(writes)) - 1,
            "reach": reach, "family": family, "starts": starts, "members": members, "objects": objects}


def _inert(ev: _Event) -> bool:
    """Whether the event changes no list in any state: a play's end whose clean-ups and
    finishes do nothing (an `Indicate`'s, a `FadeIn`'s), a frame set-up of a member that
    introduces nothing. A play's begin may always add its animations' mobjects."""
    if ev.kind == "begin":
        return False
    if ev.kind == "release":
        member = ev.data[2].animations[ev.data[3] - 1]
        return not (_cleans_up(member, False) or _finishes(member))
    if ev.kind == "frame":
        _, _, succession, k = ev.data
        if succession.handed:  # the set-up alone (its member finished at its release), judged as unsplit
            return k == len(succession.animations) or not _sets_up(succession.animations[k])
        return not _finishes(succession.animations[k - 1]) and (
            k == len(succession.animations) or not _sets_up(succession.animations[k]))
    return not any(_cleans_up(a, False) or _finishes(a) for a in ev.play.animations)


def _edited(ev: _Event) -> list:
    """The handles whose families the event's list edits can reach: what a begin or a
    member's set-up can add (every animation's subject in the play, and
    TransformMatchingShapes' groups, which its begin binds), and what an end's finishes
    and clean-ups can add, remove or replace (`_cleaned`)."""
    if ev.kind == "release":
        member = ev.data[2].animations[ev.data[3] - 1]
        return _cleaned(member, False) + \
            ([m.mobject for m in _all_animations(member.animations)] if _finishes(member) else [])
    anims = list(_all_animations(ev.play.animations))
    if ev.kind != "end":
        return [x for a in anims for x in (a._handles() if isinstance(a, TransformMatchingShapes) else [a.mobject])]
    out: list = []
    for a in ev.play.animations:
        out += _cleaned(a, False)
        if _finishes(a):
            out += [m.mobject for m in _all_animations(a.animations)]
    return out


def _cleaned(a, remover: bool) -> list:
    """The handles `a`'s clean-up passes to `add`, `remove` or `replace`."""
    if isinstance(a, ChangeSpeed):
        return _cleaned(a.animations[0], False)
    if isinstance(a, (Wait, Add, SceneRemove)):
        return []
    if isinstance(a, TransformMatchingShapes):
        return list(a._handles())
    if isinstance(a, AnimationGroup):
        return [h for m in a.animations for h in _cleaned(m, remover or a.is_remover())]
    out = [a.mobject] if a.is_remover() or remover else []
    if isinstance(a, FadeTransform):
        return out + [a.mobject, a.to_add_on_completion]
    if isinstance(a, Transform) and a.replace_mobject_with_target_in_scene:
        return out + [a.mobject, a.target_mobject]
    return out


_QUIET = True  # a quiet play whose subjects stay on the scene in every order makes no list edit (`_check_order`)


def _quiet(play: Play) -> bool:
    """A play whose animations neither introduce, remove nor clean up into a list (an
    `Indicate`, an `.animate`): its begin adds only a subject not on the scene."""
    return all(type(a) in (Animation, Indicate, Transform) and not a.is_introducer() and not a.is_remover()
               and not _cleans_up(a, False) and not isinstance(a, AnimationGroup) for a in play.animations)


def _sets_up(a) -> bool:
    """Whether `a`'s set-up and begin can add to a list."""
    if isinstance(a, ChangeSpeed):
        return _sets_up(a.animations[0])
    if isinstance(a, Succession):
        return (a.is_introducer() and bool(a.animations)) or (bool(a.animations) and _sets_up(a.animations[0]))
    if isinstance(a, AnimationGroup):
        return any(_sets_up(m) for m in a.animations)
    return a.is_introducer()


def _cleans_up(a, remover: bool) -> bool:
    if isinstance(a, ChangeSpeed):  # its held animation's clean-up, which a group's `remover` does not reach
        return _cleans_up(a.animations[0], False)
    if isinstance(a, (Wait, Add, SceneRemove)):
        return False
    if isinstance(a, (FadeTransform, TransformMatchingShapes)):
        return True
    if isinstance(a, AnimationGroup):
        return any(_cleans_up(m, remover or a.is_remover()) for m in a.animations)
    if isinstance(a, Transform) and a.replace_mobject_with_target_in_scene:
        return True
    return a.is_remover() or remover


def _finishes(a) -> bool:
    """Whether `a`'s finish can set up a Succession's member (which may add to a list)."""
    if isinstance(a, ChangeSpeed):
        return _finishes(a.animations[0])
    if isinstance(a, Succession) and any(_sets_up(m) for m in a.animations[1:]):
        return True
    return isinstance(a, AnimationGroup) and any(_finishes(m) for m in a.animations)


def _chain(inv: dict, k: int, write: Write) -> tuple:
    """The shortest chain of shared members (breadth first over owner and member, in any
    state the run reaches) from a handle event `k` edits to `write`'s source or target."""
    members, objects = inv["members"], inv["objects"]
    adj: dict[int, set] = {}
    for o, ms in members.items():
        for m in ms:
            adj.setdefault(o, set()).add(id(m))
            adj.setdefault(id(m), set()).add(o)
            objects.setdefault(id(m), m)
    goal = {id(write.source), id(write.target)}
    objects.setdefault(id(write.source), write.source)
    objects.setdefault(id(write.target), write.target)
    back: dict[int, int | None] = {}
    queue = []
    for h in inv["starts"][k]:
        objects.setdefault(id(h), h)
        if id(h) not in back:
            back[id(h)] = None
            queue.append(id(h))
    for x in queue:
        if x in goal:
            path = []
            while x is not None:
                path.append(objects[x])
                x = back[x]
            return tuple(reversed(path))
        for y in sorted(adj.get(x, ()), key=lambda y: (y not in goal, y)):
            if y not in back:
                back[y] = x
                queue.append(y)
    return ()


def _made_text(h) -> str | None:
    if not isinstance(h, Made):
        return None
    by = h.animation.item if h.animation is not None else None
    site = getattr(by, "site", None)
    where = f" of the {type(by).__name__} at {site[0]}:{site[1]}" if site is not None else ""
    return f"<the {h.kind}{where}>"


def _branches(order: _Order, x_node, y_node) -> tuple:
    """`(common, bx, by)`: the nearest node holding both `x_node` and `y_node` (None where
    none does), and its two children holding each (the nodes themselves where none does)."""
    def chain(node):
        out = []
        while node is not None:
            out.append(node)
            node = order.parents.get(id(node))
        return out

    cx, cy = chain(x_node), chain(y_node)
    ids_y = {id(n) for n in cy}
    k = next((k for k, n in enumerate(cx) if id(n) in ids_y), None)
    common = cx[k] if k is not None else None
    bx = cx[k - 1] if k else x_node
    by = cy[[id(n) for n in cy].index(id(common)) - 1] if common is not None else y_node
    return common, bx, by


def _order_refused(order: _Order, x: _Event, y: _Event, write: Write, chains: tuple, members: dict,
                   name) -> OrderRefused:
    common = _branches(order, x.node, y.node)[0]
    where = f"the {_label(common)}" if common is not None and common.item is not None else "a Parallel"
    msg = (f"The model cannot establish the order of {_label(x.play)} and {_label(y.play)} from the timeline's "
           f"structure (they are in different branches of {where}).")
    items = tuple(ev.play.item if ev.play.item is not None else None for ev in (x, y))
    return OrderRefused(msg, items=items, write=write, chains=chains)


# -- the SDK's timeline tree -----------------------------------------------------------
def _names(obj) -> list[str]:
    return [k.__name__ for k in type(obj).__mro__]


def own_flags(item) -> tuple[bool, bool]:
    """An item's own `introducer` and `remover` attributes, False where it has none: the
    classification the owners' table reads on the default path in AD17's stage A (the one
    classification, `animation.manim_flags`, reaches it at stage C)."""
    return bool(getattr(item, "introducer", False)), bool(getattr(item, "remover", False))


def animation_of(item, label=None, classify=None):
    """The model animation for the SDK's animation `item` (a stand-in followed, under a
    `ChangeSpeed` wrapper of its own): Manim's class by name where its list effects
    differ from the base's, else Manim's base `Animation` with the item's `introducer` and
    `remover` as `classify` gives them (`animation.manim_flags` unless given, `own_flags`
    for the owners' table)."""
    from .animation import played

    raw = item
    item = played(item)
    out = _animation_of(item, _names(item), label, classify)
    if raw is not item and "ChangeSpeed" in _names(raw):
        out = ChangeSpeed(out, item=raw, label=label if label is not None else getattr(raw, "key", None))
    return out


def _sdk_matching_keys(item):
    """The SDK's own shape keys for a `TransformMatchingShapes` (`morph.matching`: Manim's
    `get_mobject_key`, a member with no key under itself), so the model sorts the parts into
    Manim's internal groups as the SDK's hand-over does, and `key_map`'s keys as its shape maps
    hold them; `(None, key_map)` where the SDK's keys cannot be read (the hand-over refuses it
    then, by name), leaving the model's groups opaque."""
    key_map = getattr(item, "key_map", None) or None
    if not hasattr(item, "_shape_map"):
        return None, key_map
    try:
        source, target = item._shape_map(item.mobject), item._shape_map(item.target_mobject)
        mapped = None if key_map is None else {item._map_key(k1, source): item._map_key(k2, target)
                                               for k1, k2 in key_map.items()}
    except Exception:  # noqa: BLE001 (refused by the SDK's hand-over, with its own message)
        return None, key_map
    from palladion.morph.matching import _Unkeyed, shape_key

    keys = {id(p): (p, k) for shapes in (source, target) for k, parts in shapes.items() for p in parts}

    def key(part):  # read from the hand-over's maps: each member keyed once per compile (`morph.matching`);
        # a member the run's earlier edits brought in, which the maps do not hold, is keyed as Manim keys it.
        # Each entry holds its part: an id is reused once its object is gone
        got = keys.get(id(part))
        if got is not None and got[0] is part:
            return got[1]
        k = shape_key(part)
        k = _Unkeyed(part) if k is None else k
        keys[id(part)] = (part, k)
        return k

    return key, mapped


def _animation_of(item, names, label, classify=None):
    from .animation import manim_flags

    introducer, remover = (classify or manim_flags)(item)  # the one classification presence reads too
    flags = {"introducer": introducer, "remover": remover}
    run_time = float(getattr(item, "run_time", 1.0) or 0.0)
    common = {"item": item, "label": label if label is not None else getattr(item, "key", None)}
    if "TransformMatchingShapes" in names:
        # the model's verdicts (`classify` None: Manim's flags, `listpresence`) sort the parts as the
        # SDK's hand-over does; AD14's replay (`owners`, its own flags) keeps the groups opaque
        key, key_map = _sdk_matching_keys(item) if classify is None else (None, getattr(item, "key_map", None) or None)
        return TransformMatchingShapes(item.mobject, item.target_mobject, run_time=run_time,
                                       transform_mismatches=bool(getattr(item, "transform_mismatches", False)),
                                       fade_transform_mismatches=bool(getattr(item, "fade_transform_mismatches", False)),
                                       key_map=key_map, key=key, ordered=key is not None, **common)
    if "AnimationGroup" in names and not item.animations:  # the SDK plays an empty group, at whose begin Manim raises
        return EmptyGroup(run_time=run_time, **common)
    if "AnimationGroup" in names:
        members = [animation_of(a, classify=classify) for a in item.animations]
        cls = Succession if "Succession" in names else AnimationGroup
        rate = getattr(item, "rate_func", None)
        return cls(*members, group=getattr(item, "group", None), run_time=run_time,
                   lag_ratio=getattr(item, "lag_ratio", None), rate_func=rate if callable(rate) else None, **flags,
                   **common)
    if "ShowSubmobjectsOneByOne" in names:
        return ShowSubmobjectsOneByOne(item.mobjects[0], run_time=run_time, **flags, **common)
    if "Write" in names and getattr(item, "reverse", False) is True:
        return ReversedWrite(item.mobject, run_time=run_time, **flags, **common)
    if "ClockwiseTransform" in names or "CounterclockwiseTransform" in names:  # Manim's: a Transform along an arc
        return Transform(item.mobject, item.target_mobject, run_time=run_time, **flags, **common)
    if "Wait" in names or "Hold" in names:
        return Wait(run_time, **common)
    if "Add" in names:
        return Add(item.mobject, run_time=run_time, **common)
    replace = getattr(item, "replace_mobject_with_target_in_scene", None)
    for name, cls in (("ReplacementTransform", ReplacementTransform), ("TransformFromCopy", TransformFromCopy),
                      ("FadeTransformPieces", FadeTransformPieces), ("FadeTransform", FadeTransform)):
        if name in names:
            made = cls(item.mobject, item.target_mobject, run_time=run_time, **flags, **common)
            if replace is not None:
                made.replace_mobject_with_target_in_scene = bool(replace)
            return made
    if "Transform" in names and hasattr(item, "target_mobject"):
        return Transform(item.mobject, item.target_mobject, run_time=run_time,
                         replace_mobject_with_target_in_scene=bool(replace), **flags, **common)
    return Animation(item.mobject if getattr(item, "mobjects", None) else None, run_time=run_time, **flags,
                     **common)


def may_replace(item) -> bool:
    """Whether the model animation for the SDK's animation `item` (`animation_of`) can
    write into a list (`Scene.replace`): a `Transform` whose clean-up replaces."""
    from .animation import played

    item = played(item)
    names = _names(item)
    if any(n in names for n in ("TransformMatchingShapes", "TransformMatchingTex", "AnimationGroup", "Wait", "Hold",
                                "Add", "ClockwiseTransform", "CounterclockwiseTransform")):
        return False
    replace = getattr(item, "replace_mobject_with_target_in_scene", None)
    for name in ("ReplacementTransform", "TransformFromCopy", "FadeTransformPieces", "FadeTransform"):
        if name in names:
            return name == "ReplacementTransform" and replace is not False or (
                name == "TransformFromCopy" and bool(replace))
    return "Transform" in names and hasattr(item, "target_mobject") and bool(replace)


# The kinds whose times the windows were checked against the build's solve over the
# recorded scenes (`test_the_windows_order_events_as_the_build_solves_them`): a Parallel is
# timed only where its tree, and the path to it from the root, is made of these alone. The
# rows head's kinds (`.animate`, the SDK's `AnimationBuilder`, and the one-subject rows) are
# leaves with a begin and an end and no set-up between, checked over the rows record.
_WINDOW_LEAVES = frozenset({"FadeIn", "FadeOut", "ReplacementTransform", "TransformFromCopy", "FadeTransform",
                            "FadeTransformPieces", "TransformMatchingShapes", "Indicate", "Wait",
                            "AnimationBuilder", "Create", "Uncreate", "DrawBorderThenFill", "Write",
                            "ShowPassingFlash", "GrowArrow", "GrowFromCenter", "GrowFromEdge", "GrowFromPoint",
                            "GrowBars", "Rotate", "Wiggle", "MoveAlongPath", "ApplyMatrix"})
# The animation groups it covered, each with its defaults only (lag ratio, a linear rate
# function, its members' run time, no `group`), over members that are allowed.
_WINDOW_GROUPS = {"AnimationGroup": 0, "LaggedStart": 0.05, "Succession": 1}


def _plain(item) -> bool:
    """A plain `Sequential` or `Parallel` with no anchor of its own."""
    from .animation import Parallel, Sequential

    return type(item) in (Sequential, Parallel) and item._at is None and item._until is None


def _allowed(item) -> bool:
    """Whether `item`'s times, from its start, are fixed before the solve up to the frame
    grid, by an allow-list: plain `Sequential`s and `Parallel`s of leaves of the kinds
    `_WINDOW_LEAVES` names exactly (no subclass), each a fixed length (a length that is not
    whole frames the solve places on one of the two frames around it, `_windows`), the
    animation groups `_WINDOW_GROUPS` names with their defaults only, over allowed members,
    and no anchor anywhere in it. Anything else (an anchor, a `Hold`, a group's rate
    function or lag ratio of its own, which move its members' set-ups, a narration) is
    not."""
    from palladion.rate import linear

    from . import composition
    from .animation import Animation as SdkAnimation, played

    item = played(item)
    if _plain(item):
        return all(_allowed(c) for c in item.items)
    name = type(item).__name__
    if not (type(item).__module__.startswith("palladion.") and isinstance(item, SdkAnimation)
            and item._at is None and item._until is None and item.length[0] == "fixed"):
        return False
    if name in _WINDOW_GROUPS:  # the kind itself, not a subclass of it (`LaggedStartMap` is not on the list)
        return (type(item) is getattr(composition, name) and item.rate_func is linear
                and item.lag_ratio == _WINDOW_GROUPS[name] and item.group is None
                and abs(item.run_time - item.max_end_time) < 1e-9 and all(_allowed(a) for a in item.animations))
    return name in _WINDOW_LEAVES


def _anchor_targets(root) -> set:
    """The ids of the items any anchor in the tree under `root` points at."""
    from palladion.timeline.animation import TimePoint, played

    out, stack = set(), [root]
    while stack:
        it = played(stack.pop())
        for k in ("_at", "_until"):
            p = getattr(it, k, None)
            if isinstance(p, TimePoint):
                out.add(id(played(p.item)))
                out.add(id(p.item))
        stack.extend(getattr(it, "items", ()))
        stack.extend(getattr(it, "animations", ()))
    return out


def _pinned(item) -> bool:
    """Whether `item`'s tree holds a wait of the solve's first rank or a pin: an item
    carrying `.at` (the compile writes a wait before it, `Compiler.hold`), a group the
    compile writes with no children (an empty `Sequential`, `Parallel` or `Succession`,
    each a wait; an empty `AnimationGroup` is a leaf), or, as a margin, an item carrying `.until`, which fixes an end and leaves
    which group holds to the solve's ties. The solve measures a wait from the content
    before it, taken down named children, and buys a hold on that path to shorten it
    (timing.h), so a group earlier in a Sequential holding such an item can end after its
    last child: no Parallel there is timed (`from_timeline`)."""
    from .animation import Parallel, Sequential, played
    from .composition import Succession

    for x in _subtree(item):
        if getattr(x, "_at", None) is not None or getattr(x, "_until", None) is not None:
            return True
        x = played(x)
        if isinstance(x, (Sequential, Parallel)) and not x.items or isinstance(x, Succession) and not x.animations:
            return True
    return False


def _subtree(item) -> list:
    from .animation import played

    out, stack = [], [item]
    while stack:
        it = stack.pop()
        out += [it, played(it)]
        stack.extend(getattr(played(it), "items", ()))
        stack.extend(getattr(played(it), "animations", ()))
    return out


def _no_play(item) -> bool:
    """Whether the SDK's `item` is a call Manim makes between plays, not a play: a class of
    the `palladion` package that says so (`_no_play`: `add_updater`, `remove_updater`,
    `clear_updaters`). Manim's lists are what they were across it, and it is no boundary,
    so the model passes over it. An author's class cannot claim it: the closed table
    (`listpresence.table`) stays the model's only way to a play."""
    return getattr(type(item), "_no_play", False) is True and type(item).__module__.startswith("palladion.")


def _between(item) -> bool:
    """Whether the SDK's `item`, a child of a `Sequential`, is `Scene.add` between plays
    (`SceneAdd`): the SDK's `Add` itself, of no length, with no anchor."""
    from palladion.animation.add import Add as SdkAdd

    from .animation import played

    return type(item) is SdkAdd and played(item) is item and item.length == ("fixed", 0) and \
        item._at is None and item._until is None


def _is_remove(item) -> bool:
    """Whether the SDK's `item` is V5's `Remove` itself (`palladion.animation.remove`,
    absent before it lands), with no stand-in."""
    from .animation import played

    if type(item).__name__ != "Remove":
        return False
    try:
        from palladion.animation.remove import Remove as SdkRemove
    except ImportError:
        return False
    return type(item) is SdkRemove and played(item) is item


def _scene_remove(item, root: bool) -> bool:
    """Whether the SDK's `item`, a child of a `Sequential` (the scene's root one when
    `root`), is `Scene.remove` between plays (`SceneRemove`): V5's `Remove`, with no
    anchor, as a child of the root `Sequential`."""
    return root and _is_remove(item) and item._at is None and item._until is None


def from_timeline(root, frame: int | None = None, _path: bool = True, _targets: set | None = None, classify=None,
                  scene_adds: bool = False, _root: bool = True, solved: dict | None = None):
    """The plays of the SDK's timeline tree `root` (the module's docstring): a `Seq`,
    `Par` or `Play`, or None when it plays nothing. Given the scene's `frame` (in
    Flicks), a `Parallel` whose times are fixed before the solve up to that grid is
    timed (`Par.timed`): its tree is allowed (`_allowed`), so is every node on the path
    from the root down to it, no anchor anywhere points into it, and no item after it in
    an enclosing `Sequential` holds a pin (`_pinned`). `classify` is
    `animation_of`'s. `scene_adds` (the model's verdicts, `listpresence`): an `Add` of no
    length standing alone as a child of a `Sequential` is Manim's `Scene.add` between plays
    (`SceneAdd`, a play of its own); an `Add` with a run time, or beside other animations
    in a play, is Manim's `Add` animation (`Add`) either way; V5's `Remove` as a child of
    the root `Sequential`, with no anchor, is Manim's `Scene.remove` between plays
    (`SceneRemove`); anywhere else the verdicts stop at it (`listpresence._verdicts`). Off (the owners' table on the default
    path, as the base had it), every `Add` is Manim's `Add`, and a `Remove` is played as
    `animation_of` gives it. `solved`, given (the build's solved frames by SDK item,
    `_Order`'s), merges a `Parallel`'s leaves into one play only where their solved
    frames coincide too (the solve page's B6): leaves with unequal solved ends are plays
    of their own."""
    from .animation import Animation as SdkAnimation, Parallel, Sequential, played

    item = played(root)
    if _no_play(item):
        return None  # a call between plays: no play and no list change (`_no_play`)
    if _targets is None:
        _targets = _anchor_targets(root)
    path = _path and _plain(item)
    if isinstance(item, Sequential):
        # a child with a pin after it in this Sequential is off the path (`_pinned`)
        later, clear = False, []
        for c in reversed(item.items):
            clear.append(not later)
            later = later or _pinned(c)
        kids = [Play(SceneAdd(c.mobject, item=c, label=getattr(c, "key", None)), item=c)
                if scene_adds and _between(c) else
                Play(SceneRemove(c.mobject, item=c, label=getattr(c, "key", None)), item=c)
                if scene_adds and _scene_remove(c, _root) else
                from_timeline(c, frame, path and ok, _targets, classify, scene_adds, False, solved)
                for c, ok in zip(item.items, reversed(clear), strict=True)]
        kids = [k for k in kids if k is not None]
        return Seq(*kids, item=item) if kids else None
    if isinstance(item, Parallel):
        out: list = []
        together: dict = {}
        for c in item.items:
            c = played(c)
            if _no_play(c):
                continue
            if isinstance(c, SdkAnimation) and c._at is None and c._until is None and c.length[0] == "fixed":
                key = c.length[1] if solved is None else (c.length[1], solved.get(id(c)))
                got = together.get(key)
                if got is None:
                    got = together[key] = []
                    out.append(got)
                got.append(c)
            else:
                kid = from_timeline(c, frame, path, _targets, classify, scene_adds, False, solved)
                if kid is not None:
                    out.append(kid)
        made = {id(a): animation_of(a, classify=classify) for k in out if isinstance(k, list) for a in k}
        kids = [Play(*(made[id(a)] for a in k), item=k[0] if len(k) == 1 else None) if isinstance(k, list) else k
                for k in out]
        if not kids:
            return None
        groups = [p for p, k in zip(kids, out, strict=True) if isinstance(k, list)]
        if scene_adds and len(groups) > 1:  # plays of one Manim play, split by their ends: one begin
            # (the model's verdicts only: the owners' table keeps the base's plays)
            co = _CoBegin(groups, [made[id(played(c))] for c in item.items if id(played(c)) in made])
            for p in groups:
                p.co = co
        timed = _TIMED and frame is not None and path and _allowed(item) and \
            not any(id(x) in _targets for x in _subtree(item))
        return kids[0] if len(kids) == 1 else Par(*kids, item=item, timed=frame if timed else None)
    if isinstance(item, SdkAnimation):
        return Play(animation_of(item, classify=classify), item=item)
    return None  # a narration plays nothing on the scene's lists


# -- the public seam: names a consumer outside this module may hold ----------------------
Event = _Event  # one event of a play, as `apply_event` takes it


def is_scene_add(item) -> bool:
    """Whether the SDK's `item`, a child of a `Sequential`, is `Scene.add` between plays."""
    return _between(item)


def is_scene_remove(item, root: bool) -> bool:
    """Whether the SDK's `item`, a child of a `Sequential` (the scene's root one when
    `root`), is `Scene.remove` between plays."""
    return _scene_remove(item, root)


__all__ += ["Event", "is_scene_add", "is_scene_remove"]  # the public seam

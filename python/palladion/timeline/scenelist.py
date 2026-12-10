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
  `indication.py`, `transform_matching_parts.py`);
- a play is `Scene.play` as the renderer runs it (`compile_animation_data`,
  `begin_animations`, the frame loop, `play_internal`): every animation's mobject that is
  not on the scene is added, each animation is set up and begun in order, a
  `Succession`'s later members are set up on the frame their predecessor ends, and each
  animation is finished and cleaned up in order.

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
which cleans up every animation of a play at the play's end).

**Order.** What the tree orders is applied in that order. The children of a `Par` start
at one instant, their first set-ups in authored order; past that, two branches are
ordered by the solve, not the tree. Two edits the solve orders commute when both orders
give the compile the same answers to everything it takes from the model: where every
replacement writes (these two and every later one in the timeline) and what every owner
holds after each play. The order of the scene's list is not something the compile takes
(paint order is presence's, `presence.py`), so it is compared only through a later
replacement's search. Each pair of such edits that can change a list and reach a common
part of the scene (through members, a replacement's source and target, an animation
group's group, or the foreground list every `add` puts back on top) is applied both ways;
where they do not commute, `OrderRefused` names the two items and the `Sequential` that
would order them, in place of their branches of the `Parallel`.

Departures from Manim's source, each where it is ported:

- Manim's `Transform.begin` aligns the source's family with the target's
  (`Mobject.align_data`: a member list padded with copies, a mobject with points pushed
  into its own members) and `FadeTransformPieces.begin` pads the source's members; the
  model reads members as authored. The differential test excludes scenes where that
  padding shows in a list or an owner's members.
- `TransformMatchingShapes` (and `TransformMatchingTex`) sorts its parts into internal
  groups by a key of each part's shape: given `key`, the model builds Manim's groups;
  without it, a play that would break them apart (leaving them on a list) raises
  `Unmodelled` rather than guess.
- An animation group's own rate function is taken as linear (Manim's default for
  `AnimationGroup`, `LaggedStart` and `Succession`) when it decides on which frame a
  `Succession`'s member is set up; only the order of set-ups within one play depends on
  it.
- Manim's `AnimationGroup.clean_up_from_scene` sets each member's `remover` for good;
  the model passes it down for the clean-up only, so a description can be run twice.
"""

from __future__ import annotations

import math
from dataclasses import dataclass, field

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


class OrderRefused(ValueError):
    """Two list edits the solve orders do not commute."""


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
        self._probe = False  # whether replace counts what is order-sensitive (`run`, when it checks the order)
        self.order_sensitive = 0  # replacements whose search the top-level order could change (`_sensitive`)
        self._marks: dict | None = None  # (id(item), "start" | "cleanup") -> (writes so far, event) (`run`)
        self._event = -1  # the index of the event being applied in the order applied, while `run` marks
        self.write_events: list[int] = []  # per write of the order applied, the index of its event
        self.applied: _Order | None = None  # the events of the last `run` that marked, and the tree's order of them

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
        out = [m]
        for s in self.submobjects(m):
            out.extend(self.get_family(s))
        return _remove_list_redundancies(out)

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
        if self._probe and self._sensitive(old_mobject, new_mobject):
            self.order_sensitive += 1
        removed: list = []

        def replace_in_list(lst, owner, list_name) -> bool:
            if isinstance(owner, Made) and owner.opaque and id(new_mobject) in self.family(owner):
                raise Unmodelled(f"Manim's replace of {old_mobject!r} by {new_mobject!r} takes the target out of "
                                 f"{owner!r}'s internal groups, which depend on shape matching, which this model "
                                 "does not port")
            if any(x is new_mobject for x in lst):
                if old_mobject is new_mobject:
                    return True  # Manim warns and stops: "replace ... with itself"
                lst = self._editable(owner) if owner is not None else lst
                del lst[next(i for i, x in enumerate(lst) if x is new_mobject)]
                removed.append(owner if owner is not None else list_name)
                if owner is not None:
                    self._put(owner, lst)
            for i in range(len(lst)):
                if lst[i] is old_mobject:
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
            raise ManimRaises(f"Could not find {old_mobject!r} in scene")

    def _sensitive(self, old, new) -> bool:
        """Whether the order of `mobjects`' entries could change what this replace does:
        the search stops at the first entry whose members hold `old`, and on its way
        takes `new` out of each list it visits. A source at the top level, or reached
        through one entry with the target nowhere else below the top level, is found the
        same way in any order; the foreground list's order is never the solve's."""
        if any(e is old for e in self.mobjects):
            return False
        holds_old = {id(e) for e in self.mobjects if id(old) in self.family(e)}
        if not holds_old:
            return False  # every list of `mobjects` is visited, whatever the order
        if len(holds_old) > 1:
            return True
        return any(id(new) in self.family(e) and e is not new and id(e) not in holds_old for e in self.mobjects)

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
                    if isinstance(mob, Made) and mob.opaque:
                        raise Unmodelled(f"the play breaks {mob!r} apart, which leaves Manim's internal groups of "
                                         "TransformMatchingShapes on the scene; they depend on shape matching, "
                                         "which this model does not port")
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

    # -- state, for applying two orders ----------------------------------------------
    def _state(self):
        return (list(self.mobjects), list(self.foreground_mobjects), dict(self.edited), len(self.writes))

    def _restore(self, state) -> None:
        mob, fg, edited, n = state
        self.mobjects, self.foreground_mobjects = list(mob), list(fg)
        same = self.edited.keys() == edited.keys() and all(self.edited[k] is edited[k] for k in edited)
        self.edited = dict(edited)
        del self.writes[n:]
        if not same:
            self._members_changed()

    def _same_up_to_order(self, other_state) -> bool:
        """The same entries (as a multiset), the same foreground list and the same edited
        members: the top-level order may differ, which only an order-sensitive replace
        reads (`_sensitive`)."""
        mob, fg, edited, _ = other_state
        ids = lambda xs: [id(x) for x in xs]  # noqa: E731
        return (sorted(ids(self.mobjects)) == sorted(ids(mob)) and ids(self.foreground_mobjects) == ids(fg)
                and _same_members(self.edited, edited))

    def _same(self, other_state) -> bool:
        mob, fg, edited, _ = other_state
        ids = lambda xs: [id(x) for x in xs]  # noqa: E731
        return (ids(self.mobjects) == ids(mob) and ids(self.foreground_mobjects) == ids(fg)
                and _same_members(self.edited, edited))


def _same_members(a: dict, b: dict) -> bool:
    if a.keys() != b.keys():
        return False
    return all(a[k] is b[k] or [id(x) for x in a[k]] == [id(x) for x in b[k]] for k in a)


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


class AnimationGroup(Animation):
    """Manim's `AnimationGroup`: its mobject is `group`, or a `Group` of its non-introducing
    members' mobjects (each once, at its last place), which a play adds to the scene;
    its set-up sets up each member, and its clean-up cleans each up in member order."""

    default_lag_ratio = 0.0

    def __init__(self, *animations, group=None, run_time=None, lag_ratio=None, introducer: bool = False,
                 remover: bool = False, item=None, label=None):
        self.animations = list(animations)
        self.lag_ratio = self.default_lag_ratio if lag_ratio is None else float(lag_ratio)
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
            anim._setup_scene(scene)

    def begin(self, scene, plan) -> None:
        scene._mark(self, "start")
        for anim in self.animations:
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


class Succession(AnimationGroup):
    """Manim's `Succession`: member 0 is set up as it begins, member k on the frame
    member k - 1 ends (`update_active_animation`), the rest at its finish; under
    `introducer` its set-up adds its non-introducing members' mobjects."""

    default_lag_ratio = 1.0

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
            k += 1
            if k < len(self.animations):
                _activate(self, k, scene, plan)


def _activate(succession: Succession, k: int, scene, plan) -> None:
    """Manim's `Succession.update_active_animation(k)`: the member's set-up, then its begin."""
    plan.active[id(succession)] = k
    member = succession.animations[k]
    member._setup_scene(scene)
    member.begin(scene, plan)


class TransformMatchingShapes(AnimationGroup):
    """Manim's `TransformMatchingAbstractBase` (`TransformMatchingShapes`, and
    `TransformMatchingTex` given its parts and keys), without `key_map`.

    Its parts (`parts(source)`; by default the source's family members with points, in
    Manim's family order, read at the play's start) are sorted by `key(part)` into one
    `VGroup` per key, in order of first appearance; the groups whose key the target's parts
    share go into `ts` and the rest into `fs`, each in the order Python's `set`
    intersection and difference give, as Manim's do over the same keys. The group a play
    adds is `Group(ts, fs)` (with `fade_transform_mismatches`, `fs` inside a
    `FadeTransformPieces`' group); a `FadeIn` of a copy of the target's unmatched parts
    introduces that copy unless a mismatch keyword is given. Its clean-up removes its
    group, the source and that copy, and adds the target; its members are not cleaned up.

    Without `key` the model does not know the sorting: `ts` holds the parts and a play
    that would break the group apart raises `Unmodelled`."""

    def __init__(self, mobject, target_mobject, *, transform_mismatches: bool = False,
                 fade_transform_mismatches: bool = False, key=None, parts=None, run_time: float = 1.0,
                 item=None, label=None, **_):
        self.source, self.to_add = mobject, target_mobject
        self._key, self._parts = key, parts
        named = lambda suffix: None if label is None else f"{label}{suffix}"  # noqa: E731
        self._named = named
        opaque = key is None
        self.ts = Made(named(".ts"), "VGroup", opaque=opaque)
        self.fs = Made(named(".fs"), "VGroup", opaque=opaque)
        self.fade_target_copy = Made(named(".fade_target"), "copy")
        members = [Animation(self.ts, run_time=run_time)]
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
        for m in (group, self.ts, self.fs, self.fade_target_copy):
            m.animation = self
        self._shape_groups: list[Made] = []
        self.to_remove = [mobject, self.fade_target_copy]

    def _bind(self, scene: SceneList) -> None:
        """Manim's construction of the internal groups, from the members as they stand."""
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
        self.ts.members = tuple(shape[k] for k in set(source_map).intersection(target_map))
        self.fs.members = tuple(shape[k] for k in set(source_map).difference(target_map))
        scene._members_changed()

    def clean_up_from_scene(self, scene, remover: bool = False) -> None:
        scene._mark(self, "cleanup")
        scene.remove(self.mobject)
        scene.remove(*self.to_remove)
        scene.add(self.to_add)

    def _handles(self) -> list:
        return [self.mobject, self.source, self.to_add, self.ts, self.fs]


# -- plays and their order -------------------------------------------------------------
class Play:
    """One `Scene.play` of `animations`; `item` is what it stands for, for messages."""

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
    """Branches that start at one instant; past their first set-ups the solve orders them."""

    def __init__(self, *children, item=None):
        self.children, self.item = [c for c in children if c is not None], item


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
    kind: str  # "begin", "frame", "end"
    play: Play
    node: object  # the Play's description node
    data: object = None  # ("frame": the activations, in order)
    index: int = 0


def _frame_activations(play: Play, fps: float) -> tuple[list, set]:
    """Each Succession member k >= 1 that Manim's frame loop sets up, in the order it does:
    (frame, preorder, succession, k), and those left for the finish. Frames are
    `j / fps` for j with `j / fps < run_time`; a member is set up on the first frame at
    or after its predecessor's end, mapped to the play's time (group rate functions
    linear)."""
    out: list = []
    order = [0]

    def walk(anim, to_play):
        if isinstance(anim, AnimationGroup) and not isinstance(anim, TransformMatchingShapes):
            def member_map(i, a):
                s, e = anim.timings[i]
                rt = e - s
                return lambda x, s=s, rt=rt, me_a=getattr(a, "max_end_time", 0.0): (
                    to_play(s + (x * rt / me_a if me_a > 0 else 0.0)))

            for i, a in enumerate(anim.animations):
                if isinstance(anim, Succession) and i >= 1:
                    tau = to_play(anim.timings[i - 1][1])
                    order[0] += 1
                    out.append((tau, order[0], anim, i))
                walk(a, member_map(i, a))

    for a in play.animations:
        rt, me = a.run_time, getattr(a, "max_end_time", 0.0)
        walk(a, (lambda x, rt=rt, me=me: x * rt / me if me > 0 else 0.0))
    n_frames = math.ceil(play.run_time * fps - 1e-9)
    framed = []
    for tau, pre, s, k in out:
        j = max(0, math.ceil(tau * fps - 1e-9))
        if j < n_frames:
            framed.append((j, pre, s, k))
    framed.sort(key=lambda x: (x[0], x[1]))
    return framed, {(id(s), k) for _, _, s, k in framed}


def _events(node, fps, parents: dict, parent=None):
    """`node`'s events as a tree of lists (a Play's: begin, its frame set-ups, end)."""
    parents[id(node)] = parent
    if isinstance(node, Play):
        return [_Event("begin", node, node)] + [_Event("frame", node, node, f) for f in node._framed(fps)[0]] + \
            [_Event("end", node, node)]
    if isinstance(node, (Seq, Par)):
        return [_events(c, fps, parents, node) for c in node.children]
    raise TypeError(f"a timeline description holds Play, Seq and Par, not {type(node).__name__}")


class _Order:
    """The events in canonical order and the order the tree gives them (ancestor bitsets)."""

    def __init__(self, root, fps):
        self.parents: dict = {}
        self.events: list[_Event] = []
        self.anc: list[int] = []
        self.concurrent = False
        self.plays: list[Play] = []
        if root is not None:
            self._build(root, fps)

    def _build(self, root, fps):
        tree = _events(root, fps, self.parents)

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
            src = sources(node, t)
            for a, b in zip(src, src[1:]):
                edge(a, b)
            if src:
                ids = {id(e) for e in src}
                for e in linear(node, t):
                    if id(e) not in ids:
                        edge(src[-1], e)
                if sum(1 for c, tc in zip(node.children, t, strict=True) if linear(c, tc)) > 1:
                    self.concurrent = True

        relate(root, tree)
        self.events = linear(root, tree)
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


def _apply(ev: _Event, scene: SceneList, plans: dict, fps: float) -> None:
    play = ev.play
    plan = plans.setdefault(id(play), _Plan())
    if ev.kind == "begin":
        plans[id(play)] = plan = _Plan()
        for a in _all_animations(play.animations):
            if isinstance(a, TransformMatchingShapes):
                a._bind(scene)
        scene.add_mobjects_from_animations(play.animations)
        for a in play.animations:
            a._setup_scene(scene)
            a.begin(scene, plan)
    elif ev.kind == "frame":
        _, _, succession, k = ev.data
        # Manim's `next_animation`: the active member finishes, the next is set up.
        succession.animations[plan.active.get(id(succession), 0)].finish(scene, plan)
        _activate(succession, k, scene, plan)
    else:
        for a in play.animations:
            a.finish(scene, plan)
            a.clean_up_from_scene(scene)
        del plans[id(play)]  # only an open play keeps a plan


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


def _components(order: _Order, scene: SceneList, foreground: list) -> dict:
    """Per play, the ids of the parts of the scene its list edits can reach: handles joined
    through members (as authored, and as Manim's replace left them), each animation's
    handles (a replacement joins its source and target), and the foreground list
    (`foreground`, as the run began), which every `add` puts back on top."""
    parent: dict[int, int] = {}

    def find(x):
        while parent.setdefault(x, x) != x:
            parent[x] = parent[parent[x]]
            x = parent[x]
        return x

    def union(a, b):
        ra, rb = find(a), find(b)
        if ra != rb:
            parent[ra] = rb

    seen: set = set()

    def join_family(h):
        stack = [h]
        while stack:
            x = stack.pop()
            if id(x) in seen:
                continue
            seen.add(id(x))
            find(id(x))
            authored = x.members if isinstance(x, Made) else scene._authored.get(id(x), ())
            for m in (*authored, *scene.edited.get(id(x), ())):
                union(id(x), id(m))
                stack.append(m)

    per_play: dict[int, list] = {}
    for play in order.plays:
        hs = [h for a in _all_animations(play.animations) for h in a._handles() if h is not None]
        for h in hs:
            join_family(h)
        for a, b in zip(hs, hs[1:]):
            union(id(a), id(b))
        per_play[id(play)] = hs
    for h in [*scene.mobjects, *foreground]:
        join_family(h)
    fg = {find(id(h)) for h in foreground}
    return {k: {find(id(h)) for h in hs} | fg for k, hs in per_play.items()}


def _differ_from(scene: SceneList, events: list, start_state, plans, fps) -> tuple:
    """Runs `events` from `start_state` and returns what the order decides: each event's
    writes, where Manim raises, and the members replace changed."""
    scene._restore(start_state)
    plans = {k: _copy_plan(v) for k, v in plans.items()}
    writes, raised = [], None
    for ev in events:
        n = len(scene.writes)
        try:
            _apply(ev, scene, plans, fps)
        except (ManimRaises, Unmodelled) as e:
            raised = (id(ev), type(e).__name__, str(e))
            break
        writes.append((id(ev), tuple(w.key() for w in scene.writes[n:])))
    return (sorted(writes), raised, dict(scene.edited))


def _copy_plan(p: _Plan) -> _Plan:
    q = _Plan()
    q.active = dict(p.active)
    return q


def run(scene: SceneList, timeline, *, fps: float = 60, check_order: bool = True,
        marks: dict | None = None) -> list[PlayResult]:
    """Plays `timeline` (a `Play`, `Seq` or `Par`, or None) on `scene` and returns one
    `PlayResult` per play, in the order applied. Raises `ManimRaises` where Manim would,
    `Unmodelled` where the play reaches what the model does not port, and `OrderRefused`
    where two edits the solve orders do not commute (the module's docstring).

    `marks`, a dict, is filled with where each animation that stands for an SDK item
    (`Animation.item`) stands in `scene.writes` in the order applied: `(id(item),
    "start")` at its begin, and `(id(item), "cleanup")` before a clean-up of it that takes
    its subject off (a remover's, a replacement's, `FadeTransform`'s and
    `TransformMatchingShapes`'), with the index of the event (in the order applied) it
    was marked in; `scene.write_events` keeps the event of each write, and
    `scene.applied` the events and the tree's order of them (`_Order`: `anc`, `desc`)."""
    order = _Order(timeline, fps)
    if not order.events:
        return []
    check = check_order and order.concurrent
    foreground = list(scene.foreground_mobjects)
    scene._probe = check
    scene._marks = marks
    if marks is not None:
        scene.applied = order
    try:
        return _run(scene, order, check, foreground, fps)
    finally:
        scene._marks = None


def _run(scene: SceneList, order: _Order, check: bool, foreground: list, fps: float) -> list[PlayResult]:
    plans: dict = {}
    results: list[PlayResult] = []
    states: list = []  # the state before each event, for applying the other order
    play_writes: dict[int, list] = {}
    sensitive: list[int] = []  # per event, the order-sensitive replaces it made
    ev_writes: list[tuple] = []  # per event, its writes' keys
    for ev in order.events:
        if check:
            states.append((scene._state(), {k: _copy_plan(v) for k, v in plans.items()}))
        n, before = len(scene.writes), scene.order_sensitive
        scene._event = ev.index
        try:
            _apply(ev, scene, plans, fps)
        except ManimRaises as e:
            raise ManimRaises(f"{_label(ev.play)}: in Manim this play raises: {e}") from None
        except Unmodelled as e:
            raise Unmodelled(f"{_label(ev.play)}: {e}") from None
        play_writes.setdefault(id(ev.play), []).extend(scene.writes[n:])
        sensitive.append(scene.order_sensitive - before)
        ev_writes.append(tuple(w.key() for w in scene.writes[n:]))
        if ev.kind == "end":
            results.append(PlayResult(ev.play, tuple(scene.mobjects), tuple(scene.foreground_mobjects),
                                      tuple(play_writes[id(ev.play)]),
                                      {k: tuple(v) for k, v in scene.edited.items()}, scene))
    if check:
        scene._marks = None  # the other orders are probes, not the order applied
        end_state, writes = scene._state(), list(scene.writes)
        states.append((end_state, None))
        try:
            later = [0] * (len(sensitive) + 1)
            for k in range(len(sensitive) - 1, -1, -1):
                later[k] = later[k + 1] + sensitive[k]
            _check_order(order, scene, states, ev_writes, later, foreground, fps)
        finally:
            scene._restore(end_state)
            scene.writes[:] = writes
    return results


def _check_order(order: _Order, scene: SceneList, states: list, ev_writes: list, later: list, foreground: list,
                 fps) -> None:
    """Each pair of events x before y that the tree does not order, both of which can
    change a list (`_inert`) and whose plays reach a common part of the scene
    (`_components`), applied both ways in a context the solve can reach: everything the
    canonical order puts before x, then what y needs of the events between them. The two
    must write the same. Where they leave different entries, or the same entries in
    another order while a replacement after x reads the order (`later`,
    `SceneList._sensitive`), the canonical run is compared with the run that pulls y
    before x and plays the rest of the timeline after it.

    The context for each x is built once and grown along a branch (what y needs only
    grows as y advances in its branch), so a pair costs a few events, not the length of
    the timeline between them."""
    comps = _components(order, scene, foreground)
    events = order.events
    live = [not _inert(ev) for ev in events]
    live_bits = sum(1 << k for k, v in enumerate(live) if v)

    def run_from(state, plans, evs):
        return _differ_from(scene, evs, state, plans, fps)

    for i, x in enumerate(events):
        if not live[i]:
            continue
        later_than_x = ~((1 << (i + 1)) - 1)
        bits = live_bits & later_than_x & ~order.desc[i]
        concurrent = []
        while bits:
            low = bits & -bits
            j = low.bit_length() - 1
            bits ^= low
            if events[j].play is not x.play and comps[id(x.play)] & comps[id(events[j].play)]:
                concurrent.append(j)
        if not concurrent:
            continue
        ctx_bits, ctx = 0, None  # the events applied after states[i], and the state they leave
        for j in concurrent:
            y = events[j]
            need = order.anc[j] & later_than_x & ((1 << j) - 1)
            if ctx is None or need & ctx_bits != ctx_bits:
                ctx_bits, base = 0, states[i]
                scene._restore(base[0])
                plans = {k: _copy_plan(v) for k, v in base[1].items()}
            else:
                scene._restore(ctx[0])
                plans = {k: _copy_plan(v) for k, v in ctx[1].items()}
            extra = need & ~ctx_bits
            while extra:
                low = extra & -extra
                _apply(events[low.bit_length() - 1], scene, plans, fps)
                extra ^= low
            ctx_bits, ctx = need, (scene._state(), {k: _copy_plan(v) for k, v in plans.items()})
            a = run_from(ctx[0], ctx[1], [x, y])
            a_state = scene._state()
            b = run_from(ctx[0], ctx[1], [y, x])
            if a[0] != b[0] or a[1] != b[1]:
                raise OrderRefused(_order_message(order, x, y, a, b))
            if scene._same(a_state) or (scene._same_up_to_order(a_state) and not later[i + 1]):
                continue
            pulled = [events[k] for k in range(i + 1, j) if need >> k & 1]
            rest = [events[k] for k in range(i + 1, j) if not need >> k & 1]
            a = (sorted((id(e), ev_writes[e.index]) for e in events[i:]), None, states[-1][0][2])
            b = run_from(states[i][0], states[i][1], pulled + [y, x] + rest + events[j + 1:])
            if a[0] != b[0] or a[1] != b[1] or not _same_members(a[2], b[2]):
                raise OrderRefused(_order_message(order, x, y, a, b))
    _check_threes(order, scene, states, ev_writes, live, comps, run_from)


_THREES = 256  # the orders of three branches checked at most: past it the check stops (the table stays)


def _check_threes(order: _Order, scene: SceneList, states: list, ev_writes: list, live: list, comps: dict,
                  run_from) -> None:
    """Three events no two of which the tree orders, each of which can change a list, all
    reaching a common part of the scene, where a replacement writes at or after the first:
    a pair checked in the canonical context misses an order that moves two of them past
    the third, so every order of the three is run with the rest of the timeline after it
    and must write what the canonical order writes."""
    import itertools

    events = order.events
    n = len(events)
    writes_from = [False] * (n + 1)
    for k in range(n - 1, -1, -1):
        writes_from[k] = writes_from[k + 1] or bool(ev_writes[k])

    def free(i, j):
        return not ((order.anc[j] >> i) & 1 or (order.desc[j] >> i) & 1) and events[i].play is not events[j].play \
            and comps[id(events[i].play)] & comps[id(events[j].play)]

    cand = [k for k in range(n) if live[k]]
    checked = 0
    for a_i, i in enumerate(cand):
        if not writes_from[i]:
            break
        for b_i in range(a_i + 1, len(cand)):
            j = cand[b_i]
            if not free(i, j):
                continue
            for k in cand[b_i + 1:]:
                if not (free(i, k) and free(j, k)):
                    continue
                if checked >= _THREES:
                    return
                checked += 1
                canonical = (sorted((id(e), ev_writes[e.index]) for e in events[i:]), None, states[-1][0][2])
                for perm in itertools.permutations((i, j, k)):
                    if perm == (i, j, k):
                        continue
                    seq, done = [], {i, j, k}
                    for m in perm:
                        need = order.anc[m] & ~((1 << (i + 1)) - 1) & ((1 << m) - 1)
                        for q in range(i + 1, m):
                            if need >> q & 1 and q not in done:
                                done.add(q)
                                seq.append(events[q])
                        seq.append(events[m])
                    rest = [events[q] for q in range(i + 1, n) if q not in done]
                    got = run_from(states[i][0], states[i][1], seq + rest)
                    if canonical[0] != got[0] or canonical[1] != got[1] or not _same_members(canonical[2], got[2]):
                        x, y, z = (events[m] for m in (i, j, k))
                        raise OrderRefused(
                            f"{_label(x.play)}, {_label(y.play)} and {_label(z.play)} change Manim's scene list in an "
                            "order the solve decides (each in a branch of a Parallel that leaves it unordered against "
                            "the others), and one of their orders makes a later replacement write elsewhere than the "
                            "order written does. Order them with a Sequential of those branches, in the order Manim "
                            "should play them")


def _inert(ev: _Event) -> bool:
    """Whether the event changes no list in any state: a play's end whose clean-ups and
    finishes do nothing (an `Indicate`'s, a `FadeIn`'s), a frame set-up of a member that
    introduces nothing. A play's begin may always add its animations' mobjects."""
    if ev.kind == "begin":
        return False
    if ev.kind == "frame":
        _, _, succession, k = ev.data
        return not _sets_up(succession.animations[k])
    return not any(_cleans_up(a, False) or _finishes(a) for a in ev.play.animations)


def _sets_up(a) -> bool:
    """Whether `a`'s set-up and begin can add to a list."""
    if isinstance(a, Succession):
        return (a.is_introducer() and bool(a.animations)) or (bool(a.animations) and _sets_up(a.animations[0]))
    if isinstance(a, AnimationGroup):
        return any(_sets_up(m) for m in a.animations)
    return a.is_introducer()


def _cleans_up(a, remover: bool) -> bool:
    if isinstance(a, (Wait, Add)):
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
    if isinstance(a, Succession) and any(_sets_up(m) for m in a.animations[1:]):
        return True
    return isinstance(a, AnimationGroup) and any(_finishes(m) for m in a.animations)


def _order_message(order: _Order, x: _Event, y: _Event, a, b) -> str:
    def chain(node):
        out = []
        while node is not None:
            out.append(node)
            node = order.parents.get(id(node))
        return out

    cx, cy = chain(x.node), chain(y.node)
    ids_y = {id(n) for n in cy}
    k = next((k for k, n in enumerate(cx) if id(n) in ids_y), None)
    common = cx[k] if k is not None else None
    bx = cx[k - 1] if k else x.node
    by = cy[[id(n) for n in cy].index(id(common)) - 1] if common is not None else y.node
    what = "whether Manim raises" if a[1] != b[1] else "where a replacement writes its target" \
        if a[0] != b[0] or not _same_members(a[2], b[2]) else "what the scene holds after them"
    where = f"the Parallel {_label(common)}" if common is not None and common.item is not None else "a Parallel"
    return (f"{_label(x.play)} and {_label(y.play)} change Manim's scene list in an order the solve decides "
            f"(they are in different branches of {where}), and the two orders differ in {what}. Order them "
            f"with a Sequential: Sequential({_label(bx)}, {_label(by)}) plays the first branch before the second, "
            "in place of those two branches of the Parallel (or the other way round, as Manim should play them)")


# -- the SDK's timeline tree -----------------------------------------------------------
def _names(obj) -> list[str]:
    return [k.__name__ for k in type(obj).__mro__]


def animation_of(item, label=None):
    """The model animation for the SDK's animation `item` (a stand-in followed): Manim's
    class by name where its list effects differ from the base's, else Manim's base
    `Animation` with the item's `introducer` and `remover`."""
    from .animation import played

    item = played(item)
    names = _names(item)
    flags = {"introducer": bool(getattr(item, "introducer", False)), "remover": bool(getattr(item, "remover", False))}
    run_time = float(getattr(item, "run_time", 1.0) or 0.0)
    common = {"item": item, "label": label if label is not None else getattr(item, "key", None)}
    if "TransformMatchingShapes" in names or "TransformMatchingTex" in names:
        return TransformMatchingShapes(item.mobject, item.target_mobject, run_time=run_time, **common)
    if "AnimationGroup" in names and not item.animations:  # the SDK plays an empty group (Manim raises): no list effect
        return Wait(run_time, **common)
    if "AnimationGroup" in names:
        members = [animation_of(a) for a in item.animations]
        cls = Succession if "Succession" in names else AnimationGroup
        return cls(*members, group=getattr(item, "group", None), run_time=run_time,
                   lag_ratio=getattr(item, "lag_ratio", None), **flags, **common)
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
                                "Add")):
        return False
    replace = getattr(item, "replace_mobject_with_target_in_scene", None)
    for name in ("ReplacementTransform", "TransformFromCopy", "FadeTransformPieces", "FadeTransform"):
        if name in names:
            return name == "ReplacementTransform" and replace is not False or (
                name == "TransformFromCopy" and bool(replace))
    return "Transform" in names and hasattr(item, "target_mobject") and bool(replace)


def from_timeline(root):
    """The plays of the SDK's timeline tree `root` (the module's docstring): a `Seq`,
    `Par` or `Play`, or None when it plays nothing."""
    from .animation import Animation as SdkAnimation, Parallel, Sequential, played

    item = played(root)
    if isinstance(item, Sequential):
        kids = [from_timeline(c) for c in item.items]
        kids = [k for k in kids if k is not None]
        return Seq(*kids, item=item) if kids else None
    if isinstance(item, Parallel):
        out: list = []
        together: dict = {}
        for c in item.items:
            c = played(c)
            if isinstance(c, SdkAnimation) and c._at is None and c._until is None and c.length[0] == "fixed":
                got = together.get(c.length[1])
                if got is None:
                    got = together[c.length[1]] = []
                    out.append(got)
                got.append(c)
            else:
                kid = from_timeline(c)
                if kid is not None:
                    out.append(kid)
        kids = [Play(*(animation_of(a) for a in k), item=k[0] if len(k) == 1 else None) if isinstance(k, list) else k
                for k in out]
        if not kids:
            return None
        return kids[0] if len(kids) == 1 else Par(*kids, item=item)
    if isinstance(item, SdkAnimation):
        return Play(animation_of(item), item=item)
    return None  # a narration plays nothing on the scene's lists

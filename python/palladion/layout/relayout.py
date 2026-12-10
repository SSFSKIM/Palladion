"""A container's flow, and its family methods on `.animate`: one key pose per animation (C3 V8, M3; Z6).

**The flow** (`Flow`) is one working model, used by the base forms and by a pose alike:
the full sequence of a container's items, each in or out of the flow. Every method acts
on it in turn, with its arguments normalised as the kernel normalises them on the base
(`add` keeps a repeated item at its last place, `add_to_back` and `remove` at its first):
`add` and `add_to_back` move their items to the end or the front of the sequence and into
the flow; `insert(i, x)` puts `x` into the flow at index `i` of the flow; `reorder`,
`sort`, `invert` and `shuffle` permute the items in the flow, and an item out of the flow
keeps its place: its index in the sequence, the items in the flow taking the other places
in their new order; `remove` (on `.animate`) and `in_flow=False` take an item
out of the flow where it stands, and `in_flow=True` puts it back there.

**On `.animate`** (`row.animate.remove(b)`, `row.animate(run_time=0.5).reorder(d, a, c)`,
`card.animate.layout(width=5.0)`), V3's builder keeps the calls a container names
(`_layout_method`) in chain order and hands them back three times.
- At the hand-over (`adopt`) the whole chain is checked first, and each checked keyword is
  written back into the call's own keywords in an immutable form the core takes again, so
  the compile, which reads only the calls it is handed, reads what was checked. Then a member a joining call brings in becomes one of the container's items for
  the whole scene, out of the flow on the base: the tree does not change in time.
- For presence (`presence`, asked as each call is written, so a call's arguments are
  refused at the author's line) `add`, `insert` and `add_to_back` introduce their item at
  the animation's end and `remove` removes it there; the builder keeps each handle's last
  membership call of the chain, and the pose states the chain's net effect on the flow
  (`remove(a).add(a)`: `a` back in, at the end).
- At the compile (`plan`) the chain is one set of members per node, declared as one
  `LayoutPose` whose span is the animation's interval and whose rate is its rate function
  (`Scene.layout_pose`); nothing is a clip.

**Order is absolute.** The flow at a pose's start is the base's with every pose of the
container declared before it in this build applied, in declaration order, which is the
timeline's order as written. A pose that changes the flow's members or order (`add`,
`insert`, `add_to_back`, `in_flow=True`, `reorder`, `sort`, `invert`, `shuffle`; a
joining call with no items is none) states `order` on every item of the container, in the
flow or out of it: its rank in the whole sequence. So the sequence after it is the one
written whatever was applied before, and an item that returns to the flow at a later pose
returns to its place; `remove` and `in_flow=False` alone state none. The one case
where the order written is not the order of effect: two poses in different branches of a
`Parallel` are applied by the build in the order their spans end.
"""

from __future__ import annotations

import operator
import random
import weakref

from palladion.core.nodes import layout_members
from palladion.mobject import manim_math as mm
from palladion.mobject.handle import Mobject
from palladion.mobject.handle import family_nodes
from palladion.mobject.membership import members_now, owner_of, reachable

from . import members as _members
from . import reach as _reach
from .measure import flowing

METHODS = ("add", "insert", "remove", "add_to_back", "sort", "invert", "shuffle", "layout", "reorder")
_JOINING = ("add", "insert", "add_to_back")
_ORDERING = ("add", "insert", "add_to_back", "reorder", "sort", "invert", "shuffle")


class _Omitted:
    def __repr__(self) -> str:
        return "<omitted>"


OMITTED = _Omitted()  # `layout()`'s item when none is given (None given is refused)


def first_wins(xs) -> list:
    """`xs` with a repeated item kept at its first place (`add_to_back`, `remove`)."""
    seen: set[int] = set()
    return [x for x in xs if not (id(x) in seen or seen.add(id(x)))]


# Each method's arguments as the base method takes them, bound the same way and normalised
# as the kernel normalises them.
def _add(*mobjects):
    return {"mobjects": tuple(mm.remove_list_redundancies(list(mobjects)))}


def _first_of(*mobjects):
    return {"mobjects": tuple(first_wins(mobjects))}


def _reorder(*mobjects):
    return {"mobjects": mobjects}


def _insert(index, mobject):
    return {"index": index, "mobjects": (mobject,)}


def _sort(point_to_num_func=lambda p: p[0], submob_func=None):
    return {"point_to_num_func": point_to_num_func, "submob_func": submob_func}


def _invert(recursive=False):
    return {"recursive": recursive}


def _shuffle(recursive=False, *, seed=0):
    return {"recursive": recursive, "seed": seed}


def _layout(item=OMITTED, /, **members):
    return {"item": item, "members": members}


_BIND = {"add": _add, "add_to_back": _first_of, "remove": _first_of, "reorder": _reorder, "insert": _insert,
         "sort": _sort, "invert": _invert, "shuffle": _shuffle, "layout": _layout}


def _call(container, name: str) -> str:
    return f"{_members.var(container)}.animate.{name}(...)"


def index(i, call: str) -> int:
    """An index as Python takes one (`operator.index`: an int, a numpy integer), never a bool."""
    try:
        if isinstance(i, bool):
            raise TypeError
        return operator.index(i)
    except TypeError:
        raise TypeError(f"{call}: an index is a whole number, counting the items in the flow, not {i!r}") from None


_INDEXED = ("insert", "reorder", "sort", "invert", "shuffle")


def check_items(container, name: str, call: str, also=()) -> None:
    """Refuses an index or an order (`insert`, `reorder`, `sort`, `invert`, `shuffle`) while
    the container holds, or the call would give it, a member with no node of its own: its
    members are items one by one, so an index or an order over the members is not one over
    the items."""
    if name not in _INDEXED:
        return
    for m in (*container.submobjects, *also):
        if _several(m):
            what = "has no node of its own" if m.node is None else "does not own its members"
            raise ValueError(
                f"{call}: {m!r}, a member of {_members.label(container)}, {what}, so each of its members is an item "
                "of the container and an index or an order over the members is not one over the items: pass its "
                "members to the container directly, or put them in a nested Flex or Grid, which is one item")


def is_one_object(m) -> bool:
    """Whether `m` is a collection that is one object (its class sets `ONE_OBJECT`: a table,
    a matrix, a brace label) with no node of its own: a container given it as a member lays
    it out as one item, under a group of its own (`containers._ItemGroup`)."""
    return isinstance(m, Mobject) and m.node is None and bool(getattr(type(m), "ONE_OBJECT", False))


def _several(m) -> bool:
    """Whether a member stands for items other than itself, by the membership's own walk
    (`family_nodes`: through a collection with no node, and through a handle whose node
    does not own its members). A collection that is one object is one item."""
    if is_one_object(m):
        return False
    return m.node is None or len(family_nodes([m], "a container's member")) > 1


def _one_object(m):
    """The first collection that is one object held inside `m` (not `m` itself), walking as
    the membership does: through a handle with no node and one that does not own its
    members, stopping at an owner. Reads the members as declared now (`members_now`), so it
    resolves nothing; iterative, so any depth of plain groups passes."""
    if is_one_object(m):
        return None
    stack, seen = [m], set()
    while stack:
        h = stack.pop()
        if not isinstance(h, Mobject) or id(h) in seen:
            continue
        seen.add(id(h))
        if h is not m and is_one_object(h):
            return h
        if h.node is None or not h._owns_members():
            stack.extend(reversed(members_now(h)))
    return None


def check_one_object(container, call: str, x) -> None:
    """Refuses a join of a collection that is one object (a table, a matrix, a brace label:
    its class sets `ONE_OBJECT`) held inside another member `x` (a plain collection, or a
    path holding parts): the container lays out `x`'s members as items one by one and groups
    only its own members that are one object, since an edit of `x` does not pass through the
    container, which could then neither make the group nor let it go (C3 AD11)."""
    o = _one_object(x)
    if o is None:
        return
    raise TypeError(
        f"{call}: {_members.label(o)}, inside {_members.label(x)}, is one object made of pieces, and "
        f"{_members.label(container)} lays one out as one item only when it is given to the container itself: "
        f"{_members.label(x)}'s members are items one by one, so its "
        f"pieces would be pulled apart. Give {type(o).__name__} to the container directly "
        f"(`{_members.var(container)}.add(obj)`), or put it in a nested Flex or Grid")


def check_held(container, name: str, call: str, xs) -> None:
    """Refuses a call that adds or removes members (`add`, `add_to_back`, `insert`,
    `remove`) naming an item the container holds through another member (one with no node
    of its own, or one that does not own its members): naming it is not one edit of the
    members (Manim's would add it a second time, or remove nothing), where a pose would
    move the item itself. Refuses a join of an item that a container inside this one owns:
    the tree keeps it there, so it would not become this container's item."""
    if name not in (*_JOINING, "remove"):
        return
    if name in _JOINING:
        for x in xs:
            check_one_object(container, call, x)
    for x in xs:
        if not isinstance(x, Mobject) or (x.node is None and not is_one_object(x)):
            continue
        through = None if x.node is None else next(
            (m for m in container.submobjects if m is not x and any(n is x.node for n in family_nodes([m], call))),
            None)
        if through is not None:
            raise ValueError(
                f"{call}: {_members.label(x)} is an item of {_members.label(container)} through {through!r}, whose "
                "members are items of the container one by one, so adding or removing it by name is not one edit of "
                "the members: pass that member's members to the container directly, or put them in a nested Flex or "
                "Grid, which is one item")
        if name in _JOINING and not any(x is h for h in container._items()):
            inside = next((m for m in container.submobjects if m is not x and any(h is x for h in m.get_family())),
                          None)
            if inside is not None:
                owner = owner_of(x) or inside
                raise ValueError(
                    f"{call}: {_members.label(x)} is an item of {_members.label(owner)}, inside "
                    f"{_members.label(container)}, and stays that container's, so the join would not make it an item "
                    f"of {_members.label(container)}: take it out of {_members.label(owner)} first "
                    f"(`{_members.var(owner)}.remove(...)`), or write the change on that container "
                    f"(`{_members.var(owner)}.animate...`)")


def _adopting_scene():
    """The scene whose hand-over runs this adoption, and the set V3's `_adopt` was given as
    what is on that scene (`on_scene`: ids of the handles its `scene.add` handles reach,
    taken once, before any adoption of the hand-over). Read from the callers' frames, as
    the timeline hands neither to `_layout_adopt`; (None, None) outside a hand-over. A
    narrower hook would pass `on_scene` to `_layout_adopt` itself (an ask to V3)."""
    import sys

    scene = on_scene = None
    f = sys._getframe(1)
    while f is not None and (scene is None or on_scene is None):
        loc = f.f_locals
        if on_scene is None and f.f_code.co_name == "_adopt" and isinstance(loc.get("on_scene"), frozenset):
            on_scene = loc["on_scene"]
        if scene is None and f.f_code.co_name == "_hand_over" and hasattr(loc.get("self"), "_handles"):
            scene = loc["self"]
        f = f.f_back
    return scene, on_scene


def check_not_on_screen(container, call: str, x, scene=None, on_scene=None) -> None:
    """Refuses a pose that joins an object (`is_one_object`) already on the scene: the
    hand-over would adopt it under a new group, which the timeline counts as structure,
    absent until the pose, so the object drawn from frame 0 would vanish until then (a
    named limit, until V3's adoption carries a grouping owner's presence from its members).
    "On the scene" is the kernel's own test (`on_scene`, the handles the scene's `add`
    handles reach now, not the node parents of the last settlement), and a handle of the
    object whose node one of those handles shares (an alias) counts too. A plain item on
    screen is adopted and stays drawn; a base `add` of the object adopts it too. Refused
    before anything changes."""
    if scene is None:
        return  # not a hand-over: nothing is adopted, so nothing is hidden
    if on_scene is None:
        on_scene = frozenset(id(h) for h in reachable(list(scene._handles)))
    drawn = {id(h.node) for h in reachable(list(scene._handles)) if id(h) in on_scene and h.node is not None}
    for h in reachable([x]):
        if id(h) in on_scene or (h.node is not None and id(h.node) in drawn):
            raise TypeError(
                f"{call}: {_members.label(x)} is on the scene already, and a pose that joins it to "
                f"{_members.label(container)} would hide it until the pose (its pieces go under a new group the "
                f"timeline counts as absent until then): add it to the container before the timeline "
                f"(`{_members.var(container)}.add(obj)`), or remove it from the scene first (`scene.remove(obj)`) and "
                "let the pose bring it on")


def no_item(call: str, container) -> TypeError:
    return TypeError(f"{call}: None is no item: the container's own members are given without one, "
                     f"`{_members.var(container)}.layout(width=...)`, and an item's with the item first")


def bind(container, name: str, args, kwargs) -> dict:
    """The call's arguments by name, refusing what the method does not take."""
    call = _call(container, name)
    try:
        b = _BIND[name](*args, **kwargs)
    except TypeError as e:
        raise TypeError(f"{call}: {str(e).replace(_BIND[name].__name__ + '()', name + '()')}") from None
    if b.get("recursive"):
        raise ValueError(f"{call}: recursive=True would change other containers' flows in this pose: a pose is one "
                         "container's, so write the method on each nested container's .animate")
    if name == "shuffle":
        seeded(b["seed"])
    if name == "sort":
        for k in ("point_to_num_func", "submob_func"):
            if b[k] is not None and not callable(b[k]):
                raise TypeError(f"{call}: {k} is a function of the item, not {b[k]!r}")
    if name == "insert":
        b["index"] = index(b["index"], call)
    if name == "layout" and b["item"] is None:
        raise no_item(call, container)
    named = (*b.get("mobjects", ()), *([b["item"]] if b.get("item", OMITTED) is not OMITTED else []))
    for m in named:
        if name in _JOINING:
            check_one_object(container, call, m)
        if not isinstance(m, Mobject) or (m.node is None and not is_one_object(m)):
            what = "has no node of its own" if isinstance(m, Mobject) else f"is a {type(m).__name__}"
            raise TypeError(f"{call}: {m!r} {what}: an item of a pose is a handle with a node of its own (name each "
                            "member of a collection)")
    if name in (*_JOINING, "remove"):
        for m in b["mobjects"]:
            if _several(m):
                raise ValueError(
                    f"{call}: {m!r} does not own its members, so it and each of them are items of the container one "
                    "by one, and a pose that joins or removes it would move only it: pass its members to the "
                    "container one by one, or put them in a nested Flex or Grid, which is one item")
    return b


def members_of(container, b: dict, call: str) -> tuple:
    """A `layout` call's members as the core names them, each value checked as the core
    checks it: (the node they are set on, the table, the members)."""
    if b["item"] is OMITTED:
        node, table = container.node, container.node.TABLE
        m = _members.container_members(table, b["members"], call, _members.var(container))
    else:
        node, table = container._item_node(b["item"]), "LayoutItem"
        m = _members.item_members(container, b["item"], b["members"], call)
    layout_members(table, m, node, pose=True)  # refuses a value of the wrong kind, before anything merges it
    return node, table, m


# -- the working model --------------------------------------------------------------------------------
class Flow:
    """A container's items in order, each in or out of the flow; the methods of the family
    act on it in turn."""

    def __init__(self, container, seq: list, on: dict):
        self.container, self.seq, self.on = container, list(seq), dict(on)

    @classmethod
    def base(cls, container) -> Flow:
        """The base: the members in order, each in the flow unless its node says otherwise."""
        seq = list(container.submobjects)
        nodes = {id(m): container._item_node(m) for m in seq}
        return cls(container, seq, {id(m): nodes[id(m)] is None or flowing(nodes[id(m)]) for m in seq})

    @classmethod
    def at_pose(cls, container, scene) -> Flow:
        """At a pose's start: the items (node order), then each pose of the container
        declared before it in this build, by `order` in force, then node order."""
        items = container._items()
        nodes = {id(h): container._item_node(h) for h in items}
        on = {id(h): flowing(nodes[id(h)]) for h in items}
        order = {id(h): (nodes[id(h)].layout_item or {}).get("order", 0) for h in items}
        by_node = {id(nodes[id(h)]): h for h in items}
        for sets in declared(container, scene):
            for nid, members in sets:
                h = by_node.get(nid)
                if h is not None:
                    on[id(h)] = members.get("in_flow", on[id(h)])
                    order[id(h)] = members.get("order", order[id(h)])
        node_index = {id(h): i for i, h in enumerate(items)}
        return cls(container, sorted(items, key=lambda h: (order[id(h)], node_index[id(h)])), on)

    def flow(self) -> list:
        return [h for h in self.seq if self.on[id(h)]]

    def has(self, m) -> bool:
        return any(m is h for h in self.seq)

    def _permute(self, new: list) -> None:
        """The items in the flow take the order `new`; the others keep their places."""
        it = iter(new)
        self.seq = [next(it) if self.on[id(h)] else h for h in self.seq]

    def add(self, xs) -> None:
        self.seq = mm.list_update(self.seq, list(xs))
        self.on.update((id(x), True) for x in xs)

    def add_to_back(self, xs) -> None:
        self.seq = list(xs) + [h for h in self.seq if not any(h is x for x in xs)]
        self.on.update((id(x), True) for x in xs)

    def insert(self, i: int, x) -> None:
        rest = [h for h in self.seq if h is not x]
        self.on[id(x)] = True
        flow = [h for h in rest if self.on[id(h)]]
        flow.insert(i, x)
        k = next(j for j, h in enumerate(flow) if h is x)
        if k + 1 < len(flow):  # just before the item it precedes in the flow
            at = next(j for j, h in enumerate(rest) if h is flow[k + 1])
        elif k > 0:  # just after the one it follows
            at = next(j for j, h in enumerate(rest) if h is flow[k - 1]) + 1
        else:
            at = len(rest)
        rest.insert(at, x)
        self.seq = rest

    def set_in_flow(self, xs, v: bool) -> None:
        self.on.update((id(x), v) for x in xs)

    def reorder(self, ms, call: str) -> None:
        check_reorder(self.container, self.flow(), ms, call)
        self._permute(list(ms))

    def sort(self, key) -> None:
        self._permute(sorted(self.flow(), key=key))

    def invert(self) -> None:
        self._permute(self.flow()[::-1])

    def shuffle(self, rng: random.Random) -> None:
        flow = self.flow()
        rng.shuffle(flow)
        self._permute(flow)


# -- the seam's three hand-backs -------------------------------------------------------------------------
def presence(container, name: str, args, kwargs) -> tuple[list, list]:
    """`_layout_presence`: what the call introduces at the animation's end, and what it
    removes there."""
    b = bind(container, name, args, kwargs)
    xs = list(b.get("mobjects", ()))  # an object as itself: its group exists only once it is a member
    if name in _JOINING:
        return xs, []
    if name == "remove":
        return [], xs
    return [], []


def frozen_members(container, b: dict, call: str) -> dict:
    """A checked `layout` call's keywords, each by the author's name, in the immutable form
    the core takes again: a length as the core coerced it (one component), tracks as a
    tuple of `GridTrack`, areas as a tuple, a name (an alignment, a direction) as given."""
    node, table, m = members_of(container, b, call)
    coerced = layout_members(table, m, node, pose=True)
    out = {}
    for k, v in b["members"].items():
        if v is None or isinstance(v, (str, bool)):
            out[k] = v
            continue
        one = (_members.container_members(table, {k: v}, call, _members.var(container)) if b["item"] is OMITTED
               else _members.item_members(container, b["item"], {k: v}, call))
        if k in ("columns", "rows") and table == "GridContainer":
            tracks = one["column_tracks" if k == "columns" else "row_tracks"]
            out[k] = tracks if tracks is not None else coerced[k]
        else:
            (name,) = one
            out[k] = one[name] if name == "areas" else coerced[name]
    return out


def adopt(container, calls):
    """`_layout_adopt`: checks the whole chain (each call's arguments and values, an item's
    presence, what a reorder must name given the chain before it), then writes each checked
    keyword back into the call's own keywords in its immutable form, so the compile, which
    reads only the calls it is handed, reads what was checked; then makes each member a
    joining call names, and that is not already one of the container's items, an item of
    the container for the whole scene, out of the flow on the base (the pose puts it in).
    Refuses before changing anything. Returns the undo of what it wrote on the items (None
    when it adopted nothing), which V3's builder keeps until the compile after this
    hand-over ends: it drops it when the compile succeeds, and runs it once, after restoring
    the members, when it fails (a nested compile sharing the container runs its own). Each
    adopted item gets back the item members it had before, if it is under the parent it
    had then."""
    new: list = []
    known: dict[int, tuple] = {}  # id -> (handle, in the flow), where the chain says so
    writes: list = []  # (the call's keywords, their checked form)
    items = container._items()  # its resolved direct children: a collection's members included
    scene_now = _adopting_scene()
    for name, args, kwargs in calls:
        call = _call(container, name)
        b = bind(container, name, args, kwargs)
        xs = b.get("mobjects", ())
        check_items(container, name, call, xs)
        check_held(container, name, call, xs)
        if name in _JOINING or name == "remove":
            for x in xs:  # the last membership call of the chain wins
                known[id(x)] = (x, name != "remove")
            if name in _JOINING:
                for x in xs:
                    if is_one_object(x) and not any(x is h for h in items):
                        check_not_on_screen(container, call, x, *scene_now)
                new.extend(m for m in xs if not any(m is h for h in [*items, *new]))
        elif name == "reorder":
            _check_known(container, xs, known, call)
        elif name == "layout":
            checked = frozen_members(container, b, call)
            writes.append((kwargs, checked))
            if b["item"] is not OMITTED and "in_flow" in checked:
                known[id(b["item"])] = (b["item"], checked["in_flow"])
        if name in ("insert", "shuffle"):  # a keyword index or seed, as a plain int
            fixed = {k: (b["index"] if k == "index" else int(v)) for k, v in kwargs.items() if k in ("index", "seed")}
            writes.append((kwargs, fixed))
    for kwargs, checked in writes:
        kwargs.update(checked)
    if not new:
        return None
    # An object's group is made by the join itself, so it has nothing to restore.
    had = [(weakref.ref(m), None if m.node.layout_item is None else dict(m.node.layout_item),
            None if m.node.parent is None else weakref.ref(m.node.parent)) for m in new if m.node is not None]
    try:  # the writes on the items come last; one that fails undoes those made before it
        container.add(*new)
        for m in new:
            container._item_node(m).set_layout_item(in_flow=False)
    except BaseException:
        _restore(had, after_undo=False)
        raise
    return lambda: _restore(had, after_undo=True)


def _restore(had: list, *, after_undo: bool) -> None:
    """Gives each adopted item still alive the item members its node had before the
    adoption touched it; after V3's undo, only an item under the parent it had then (none
    when it was detached; its owner when it never left it), not one attached elsewhere
    since."""
    for ref, members, parent in had:
        m = ref()
        if m is None or m.node is None:
            continue
        was = None if parent is None else parent()
        if not after_undo or m.node.parent is was:
            m.node.layout_item = members


def _check_known(container, ms, known: dict, call: str) -> None:
    """What a reorder must name given the chain before it, whatever the flow at its pose:
    each item once, every item the chain put in the flow, none it took out."""
    if len({id(m) for m in ms}) != len(ms):
        raise ValueError(f"{call} names an item twice; reorder names every item of the flow once, in the new order")
    for x, on in known.values():
        named = any(m is x for m in ms)
        if on != named:
            how = ("does not name {}, which an earlier method of the chain put in the flow" if on else
                   "names {}, which an earlier method of the chain took out of the flow")
            raise ValueError(f"{call} {how.format(_members.label(x))}; reorder names every item of the flow once, "
                             "in the new order")


def plan(container, calls, scene, site) -> list:
    """The pose the chain `calls` makes, from the calls as the hand-over checked them:
    `[(node, members)]` by the schema's names, the container's own first, for
    `Scene.layout_pose`. A pose that changes the flow's members or order states `order` on
    every item of the container, its rank in the whole sequence."""
    flow = Flow.at_pose(container, scene)
    where = f" (at {site[0]}:{site[1]})" if site and site[1] > 0 else ""
    own: dict = {}
    stated: dict[int, tuple] = {}  # id(handle) -> (handle, members)
    ordering = False

    def state(h) -> dict:
        return stated.setdefault(id(h), (h, {}))[1]

    def item(m, call: str):
        if not flow.has(m):
            raise ValueError(f"{call}{where}: {_members.label(m)} is not an item of {_members.label(container)} "
                             f"at this pose: add it to the container (before the timeline, or with "
                             f"`{_members.var(container)}.animate.add(item)`), or write the pose on the "
                             "container it is an item of")
        return m

    for name, args, kwargs in calls:
        call = _call(container, name)
        p = bind(container, name, args, kwargs)
        check_items(container, name, call + where)
        xs = [item(m, call) for m in p.get("mobjects", ())] if name != "reorder" else list(p["mobjects"])
        check_held(container, name, call + where, xs)
        if name == "add":
            flow.add(xs)
        elif name == "add_to_back":
            flow.add_to_back(xs)
        elif name == "insert":
            flow.insert(p["index"], xs[0])
        elif name == "remove":
            flow.set_in_flow(xs, False)
        elif name == "reorder":
            flow.reorder(xs, call + where)
        elif name == "sort":
            if p["submob_func"] is None:
                for m in flow.flow():
                    no_base_slot(container, m, call + where)
            flow.sort(sort_key(p["point_to_num_func"], p["submob_func"], call + where))
        elif name == "invert":
            flow.invert()
        elif name == "shuffle":
            flow.shuffle(seeded(p["seed"]))
        elif p["item"] is OMITTED:
            own.update(members_of(container, p, call + where)[2])
        else:
            x = item(p["item"], call)
            m = members_of(container, p, call + where)[2]
            state(x).update(m)
            if "in_flow" in m:
                flow.set_in_flow([x], m["in_flow"])
                ordering = ordering or m["in_flow"]
        if name in _JOINING or name == "remove":
            for x in xs:
                state(x)["in_flow"] = name != "remove"
        if name in _ORDERING and (name not in _JOINING or xs):  # a joining call with no items assigns nothing
            ordering = True
    if ordering:
        for i, h in enumerate(flow.seq):
            state(h)["order"] = i
    out = [(container.node, own)] if own else []
    return out + [(container._item_node(h), m) for h, m in stated.values()]


def sort_key(point_to_num_func, submob_func, call: str):
    """Manim's sort key (`Mobject.sort`), run once on base values: each item's centre from
    the finished layout, unless `submob_func` is given."""
    if submob_func is not None:
        return submob_func
    from palladion.mobject.values import constant

    return lambda m: constant(point_to_num_func(m.get_center()), "sort")


def no_base_slot(container, m, call: str) -> None:
    """In a pose, the default sort key cannot read an item with no slot on the base (it
    joins the flow by a pose)."""
    if not flowing(container._item_node(m)):
        raise ValueError(f"{call}: sort's default key reads each item's centre on the base, and "
                         f"{_members.label(m)} has no slot on the base (it joins the flow by a pose): give the key "
                         "as `sort(submob_func=...)`, a function of the item")


# -- the poses declared in this build --------------------------------------------------------------------
# Per container, per scene a pose is declared on: (a weak reference to that scene's timeline in
# the build that declared them, and each pose's item members `[(id(node), members)]`). A build
# makes its timeline anew, so a record of another timeline is an earlier build's, rolled back
# with it; keying by the scene keeps a build nested in another (a sort key that builds a second
# scene) from writing over the outer one's record. Nothing here holds a node, a scene or a
# timeline alive.
_DECLARED: weakref.WeakKeyDictionary = weakref.WeakKeyDictionary()


def declared(container, scene) -> list:
    record = _DECLARED.get(container, {}).get(scene)
    return record[1] if record is not None and record[0]() is scene.timeline else []


def declare(container, scene, sets: list, **pose) -> None:
    """Declares the pose on `scene` and records it for the poses after it."""
    _reach.record_pose(container, scene.layout_pose(container.node, dict(sets), **pose))
    items = [(id(node), dict(m)) for node, m in sets if node is not container.node]
    per = _DECLARED.setdefault(container, weakref.WeakKeyDictionary())
    per[scene] = (weakref.ref(scene.timeline), [*declared(container, scene), items])


def seeded(seed) -> random.Random:
    """The generator a shuffle draws from: seeded, so every build gives the same order."""
    if isinstance(seed, bool) or not isinstance(seed, int):
        raise TypeError(f"shuffle(seed=...): a seed is a whole number, not {seed!r}")
    return random.Random(seed)


def check_reorder(container, flow: list, members, call: str) -> None:
    """Refuses a reorder that does not name every item of `flow` once, naming them."""
    names = ", ".join(_members.label(m) for m in flow)
    for m in members:
        if not any(m is f for f in flow):
            what = "not an item of" if not any(m is x for x in container.submobjects) else "out of the flow of"
            raise ValueError(f"{call}: {m!r} is {what} {_members.label(container)}; reorder names every item of "
                             f"its flow once, in the new order: {names}")
    if len(members) != len(flow) or len({id(m) for m in members}) != len(members):
        raise ValueError(f"{call} names {len(members)} item(s) of a flow of {len(flow)}; reorder names every "
                         f"item of the flow of {_members.label(container)} once, in the new order: {names}")

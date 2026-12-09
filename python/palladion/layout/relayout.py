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
from palladion.mobject.membership import held

from . import members as _members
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
        if m.node is None:
            raise ValueError(
                f"{call}: {m!r}, a member of {_members.label(container)}, has no node of its own, so each of its "
                "members is an item of the container and an index or an order over the members is not one over the "
                "items: pass its members to the container directly, or put them in a nested Flex or Grid, which is "
                "one item")


def check_held(container, name: str, call: str, xs) -> None:
    """Refuses a call that adds or removes members (`add`, `add_to_back`, `insert`,
    `remove`) naming an item the container holds through a member with no node of its own:
    naming it is not one edit of the members (Manim's would add it a second time, or remove
    nothing), where a pose would move the item itself."""
    if name not in (*_JOINING, "remove"):
        return
    for x in xs:
        through = next((m for m in container.submobjects if m.node is None and _holds(m, x)), None)
        if through is not None:
            raise ValueError(
                f"{call}: {_members.label(x)} is an item of {_members.label(container)} through {through!r}, a member "
                "with no node of its own, so adding or removing it by name is not one edit of the members: pass that "
                "member's members to the container directly, or put them in a nested Flex or Grid, which is one item")


def _holds(group, x) -> bool:
    """Whether `x` is a member of `group` (a collection with no node of its own) or of one
    nested in it, walking through such collections only: a member with a node of its own
    (a container, a path) holds its members itself."""
    stack = [group]
    while stack:
        for m in stack.pop().submobjects:
            if m is x:
                return True
            if m.node is None:
                stack.append(m)
    return False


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
        if not isinstance(m, Mobject) or m.node is None:
            what = "has no node of its own" if isinstance(m, Mobject) else f"is a {type(m).__name__}"
            raise TypeError(f"{call}: {m!r} {what}: an item of a pose is a handle with a node of its own (name each "
                            "member of a collection)")
    return b


def members_of(container, b: dict, call: str) -> tuple:
    """A `layout` call's members as the core names them, each value checked as the core
    checks it: (the node they are set on, the table, the members)."""
    if b["item"] is OMITTED:
        node, table = container.node, container.node.TABLE
        m = _members.container_members(table, b["members"], call, _members.var(container))
    else:
        node, table = b["item"].node, "LayoutItem"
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
        return cls(container, seq, {id(m): m.node is None or flowing(m.node) for m in seq})

    @classmethod
    def at_pose(cls, container, scene) -> Flow:
        """At a pose's start: the items (node order), then each pose of the container
        declared before it in this build, by `order` in force, then node order."""
        items = held(container)
        on = {id(h): flowing(h.node) for h in items}
        order = {id(h): (h.node.layout_item or {}).get("order", 0) for h in items}
        by_node = {id(h.node): h for h in items}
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
    if name in _JOINING:
        return list(b["mobjects"]), []
    if name == "remove":
        return [], list(b["mobjects"])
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


def adopt(container, calls) -> None:
    """`_layout_adopt`: checks the whole chain (each call's arguments and values, an item's
    presence, what a reorder must name given the chain before it), then writes each checked
    keyword back into the call's own keywords in its immutable form, so the compile, which
    reads only the calls it is handed, reads what was checked; then makes each member a
    joining call names, and that is not already one of the container's items, an item of
    the container for the whole scene, out of the flow on the base (the pose puts it in).
    Refuses before changing anything."""
    new: list = []
    known: dict[int, tuple] = {}  # id -> (handle, in the flow), where the chain says so
    writes: list = []  # (the call's keywords, their checked form)
    items = held(container)  # its resolved direct children: a collection's members included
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
    if new:
        before = list(container.submobjects)
        had = [(m, None if m.node.layout_item is None else dict(m.node.layout_item)) for m in new]  # untouched yet
        _ADOPTING.append(container)
        try:
            container.add(*new)
            for m in new:
                m.node.set_layout_item(in_flow=False)
        finally:
            _ADOPTING.pop()
        _ADOPTIONS.setdefault(container, []).append(_Adoption(before, list(container.submobjects), had))


# -- an adoption, undone ---------------------------------------------------------------------------------
# V3's builder undoes the hand-over of a compile that failed by setting the container's
# members back to what they were before it (`AnimationBuilder._unadopt`, through
# `_set_members`): the adoption's record gives each item it brought in the item members its
# node had before anything of the adoption touched it. A record lives for its transaction:
# made at the hand-over, consumed by its undo, sealed at the container's hand-over of handles
# in the same `to_wire()` and dropped at the next one; any other change of the container's
# members ends every record, restoring nothing.
class _Adoption:
    def __init__(self, before: list, after: list, had: list):
        self.before, self.after, self.had, self.sealed = before, after, had, False


_ADOPTIONS: weakref.WeakKeyDictionary = weakref.WeakKeyDictionary()
_ADOPTING: list = []  # the containers whose hand-over is adopting now (its own `add`)


def _same(xs, ys) -> bool:
    return len(xs) == len(ys) and all(x is y for x, y in zip(xs, ys, strict=True))


def members_set(container, old: list, new: list) -> None:
    """The container's members went from `old` to `new`: the undo of its latest adoption
    restores what that adoption wrote on its items; any other change ends the records."""
    records = _ADOPTIONS.get(container)
    if not records or any(c is container for c in _ADOPTING) or _same(old, new):
        return
    last = records[-1]
    if _same(old, last.after) and _same(new, last.before):
        records.pop()
        for m, had in last.had:
            m.node.layout_item = had
    else:
        records.clear()


def handed_over(container) -> None:
    """The container's hand-over of handles, after the adoptions of a `to_wire()`: the
    records of an earlier one are over (its build succeeded, or it was undone)."""
    records = _ADOPTIONS.get(container)
    if records:
        records[:] = [r for r in records if not r.sealed]
        for r in records:
            r.sealed = True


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
                    no_base_slot(m, call + where)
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
    return out + [(h.node, m) for h, m in stated.values()]


def sort_key(point_to_num_func, submob_func, call: str):
    """Manim's sort key (`Mobject.sort`), run once on base values: each item's centre from
    the finished layout, unless `submob_func` is given."""
    if submob_func is not None:
        return submob_func
    from palladion.mobject.values import constant

    return lambda m: constant(point_to_num_func(m.get_center()), "sort")


def no_base_slot(m, call: str) -> None:
    """In a pose, the default sort key cannot read an item with no slot on the base (it
    joins the flow by a pose)."""
    if not flowing(m.node):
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
    scene.layout_pose(container.node, dict(sets), **pose)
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

"""A container's family methods on `.animate`: one key pose per animation (C3 V8, M3; Z6).

`row.animate.remove(b)`, `row.animate(run_time=0.5).reorder(d, a, c)`,
`card.animate.layout(width=5.0)`: V3's builder keeps the calls a container names
(`_layout_method`) in chain order and hands them back three times. At the hand-over
(`adopt`) a member the calls bring in becomes one of the container's items for the
whole scene, out of the flow on the base: the tree does not change in time. For
presence (`presence`) `add`, `insert` and `add_to_back` introduce their item at the
animation's end and `remove` removes it there. At the compile (`plan`) the chain is one
set of members per node, declared as one `LayoutPose` whose span is the animation's
interval and whose rate is its rate function (`Scene.layout_pose`); nothing is a clip.

**Order is absolute.** The flow at a pose's start is the base's with every pose of the
container declared before it applied, in declaration order, which is the timeline's
order as written. A pose that reorders (`insert`, `add_to_back`, `reorder`, `sort`,
`invert`, `shuffle`, or an `add` or `in_flow=True` whose item would not fall where the
author put it) sets `order` on every item then in the flow, so the sequence after it is
the one written whatever came before. The one case where the order written is not the
order of effect: two poses in different branches of a `Parallel` are applied by the
build in the order their spans end.
"""

from __future__ import annotations

import random
import weakref

from palladion.mobject.handle import Mobject
from palladion.mobject.membership import held

from . import members as _members
from .measure import flowing

METHODS = ("add", "insert", "remove", "add_to_back", "sort", "invert", "shuffle", "layout", "reorder")
_JOINING = ("add", "insert", "add_to_back")
_ORDERING = ("insert", "add_to_back", "reorder", "sort", "invert", "shuffle")


# Each method's arguments as the base method takes them, bound the same way.
def _handles(*mobjects):
    return {"mobjects": mobjects}


def _insert(index, mobject):
    return {"index": index, "mobjects": (mobject,)}


def _sort(point_to_num_func=lambda p: p[0], submob_func=None):
    return {"point_to_num_func": point_to_num_func, "submob_func": submob_func}


def _invert(recursive=False):
    return {"recursive": recursive}


def _shuffle(recursive=False, *, seed=0):
    return {"recursive": recursive, "seed": seed}


def _layout(item=None, /, **members):
    return {"item": item, "members": members}


_BIND = {"add": _handles, "add_to_back": _handles, "remove": _handles, "reorder": _handles, "insert": _insert,
         "sort": _sort, "invert": _invert, "shuffle": _shuffle, "layout": _layout}


def _call(container, name: str) -> str:
    return f"{_members.var(container)}.animate.{name}(...)"


def bind(container, name: str, args, kwargs) -> dict:
    """The call's arguments by name, refusing what the method does not take."""
    try:
        b = _BIND[name](*args, **kwargs)
    except TypeError as e:
        raise TypeError(f"{_call(container, name)}: {str(e).replace(_BIND[name].__name__ + '()', name + '()')}") \
            from None
    if b.get("recursive"):
        raise ValueError(f"{_call(container, name)}: recursive=True would change other containers' flows in this "
                         "pose: a pose is one container's, so write the method on each nested container's .animate")
    if name == "shuffle":
        seeded(b["seed"])
    for m in (*b.get("mobjects", ()), *([b["item"]] if b.get("item") is not None else [])):
        if not isinstance(m, Mobject) or m.node is None:
            what = "has no node of its own" if isinstance(m, Mobject) else f"is a {type(m).__name__}"
            raise TypeError(f"{_call(container, name)}: {m!r} {what}: an item of a pose is a handle with a node of "
                            "its own (name each member of a collection)")
    return b


def presence(container, name: str, args, kwargs) -> tuple[list, list]:
    """`_layout_presence`: what the call introduces at the animation's end, and what it
    removes there."""
    b = bind(container, name, args, kwargs)
    if name in _JOINING:
        return list(b["mobjects"]), []
    if name == "remove":
        return [], list(b["mobjects"])
    return [], []


def adopt(container, calls) -> None:
    """`_layout_adopt`: checks every call, then makes each member a joining call names an
    item of the container for the whole scene, out of the flow on the base (the pose puts
    it in). Raises before changing anything."""
    new = []
    for name, args, kwargs in calls:
        b = bind(container, name, args, kwargs)
        if name == "layout":
            if b["item"] is None:
                _members.container_members(container.node.TABLE, b["members"], _call(container, name),
                                           _members.var(container))
            else:
                _members.item_members(container, b["item"], b["members"], _call(container, name))
        if name in _JOINING:
            new.extend(m for m in b["mobjects"] if not any(m is s for s in container.submobjects + new))
    if new:
        container.add(*new)
        for m in new:
            m.node.set_layout_item(in_flow=False)


# The poses each container has declared in the compile running now: (the scene's timeline,
# the sets of each pose in declaration order). A compile builds its timeline anew, so a
# record of another timeline is an earlier compile's, rolled back with it.
_DECLARED: weakref.WeakKeyDictionary = weakref.WeakKeyDictionary()


def declared(container, scene) -> list[dict]:
    """The sets of the poses `container` declared before, in this compile of `scene`."""
    record = _DECLARED.get(container)
    return record[1] if record is not None and record[0] is scene.timeline else []


def declare(container, scene, sets: dict, **pose) -> None:
    """Declares the pose on `scene` and records it for the poses after it."""
    scene.layout_pose(container.node, sets, **pose)
    before = declared(container, scene)
    _DECLARED[container] = (scene.timeline, [*before, sets])


class _Flow:
    """A container's items at a pose's start: each one's place in the flow and `order` in
    force (the base's, then each pose of the container declared before)."""

    def __init__(self, container, scene):
        self.container = container
        self.items = held(container)  # node order
        self.index = {id(h): i for i, h in enumerate(self.items)}
        self.in_flow = {id(h): flowing(h.node) for h in self.items}
        self.order = {id(h): (h.node.layout_item or {}).get("order", 0) for h in self.items}
        by_node = {id(h.node): h for h in self.items}
        for sets in declared(container, scene):
            for node, members in sets.items():
                h = by_node.get(id(node))
                if h is None:  # the container's own members
                    continue
                if "in_flow" in members:
                    self.in_flow[id(h)] = members["in_flow"]
                if "order" in members:
                    self.order[id(h)] = members["order"]

    def key(self, h) -> tuple:
        return self.order[id(h)], self.index[id(h)]

    def sequence(self) -> list:
        return sorted((h for h in self.items if self.in_flow[id(h)]), key=self.key)

    def item(self, m, call: str, where: str):
        if not any(m is h for h in self.items):
            raise ValueError(f"{call}{where}: {_members.label(m)} is not an item of {_members.label(self.container)} "
                             f"at this pose: add it to the container (before the timeline, or with "
                             f"`{_members.var(self.container)}.animate.add(item)`), or write the pose on the "
                             "container it is an item of")
        return m


def plan(container, calls, scene, site) -> dict:
    """The pose the chain `calls` makes, as `Scene.layout_pose` takes its sets: node ->
    members by the schema's names."""
    flow = _Flow(container, scene)
    where = f" (at {site[0]}:{site[1]})" if site and site[1] > 0 else ""
    seq = flow.sequence()
    own: dict = {}
    stated: dict[int, tuple] = {}  # id(handle) -> (handle, members)
    ordering = False

    def state(h) -> dict:
        return stated.setdefault(id(h), (h, {}))[1]

    for name, args, kwargs in calls:
        call = _call(container, name)
        b = bind(container, name, args, kwargs)
        if name in _JOINING or name == "remove":
            xs = [flow.item(m, call, where) for m in b["mobjects"]]
            seq = [h for h in seq if not any(h is x for x in xs)]
            if name == "add":
                seq += xs
            elif name == "add_to_back":
                seq = xs + seq
            elif name == "insert":
                seq.insert(b["index"], xs[0])
            for x in xs:
                state(x)["in_flow"] = name != "remove"
        elif name == "reorder":
            check_reorder(container, seq, b["mobjects"], call + where)
            seq = list(b["mobjects"])
        elif name == "sort":
            seq = sorted(seq, key=_sort_key(b["point_to_num_func"], b["submob_func"]))
        elif name == "invert":
            seq = seq[::-1]
        elif name == "shuffle":
            seq = list(seq)
            seeded(b["seed"]).shuffle(seq)
        elif b["item"] is None:
            own.update(_members.container_members(container.node.TABLE, b["members"], call + where,
                                                  _members.var(container)))
        else:
            x = flow.item(b["item"], call, where)
            m = _members.item_members(container, x, b["members"], call + where)
            state(x).update(m)
            if m.get("in_flow") is False:
                seq = [h for h in seq if h is not x]
            elif m.get("in_flow") and not any(h is x for h in seq):
                at = next((i for i, h in enumerate(seq) if flow.key(h) > flow.key(x)), len(seq))
                seq.insert(at, x)
        ordering = ordering or name in _ORDERING
    if ordering or seq != sorted(seq, key=flow.key):
        for i, h in enumerate(seq):
            state(h)["order"] = i
    sets = {container.node: own} if own else {}
    sets.update((h.node, m) for h, m in stated.values())
    return sets


def _sort_key(point_to_num_func, submob_func):
    """Manim's sort key (`Mobject.sort`), run once on base values: each item's centre from
    the finished layout, unless `submob_func` is given."""
    if submob_func is not None:
        return submob_func
    from palladion.mobject.values import constant

    return lambda m: constant(point_to_num_func(m.get_center()), "sort")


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

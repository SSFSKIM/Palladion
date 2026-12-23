"""The room of an item that changes with a value (C3 AD11, "An item that changes").

A layout is solved once, before any value is known, and the build measures an item over everything
it can show. A number with a `value_range`, and a `P.Readout` of such numbers, keep a room that no
value changes: the item is that room. In the package the item is a small layout of its own
(`containers._ItemRoom`), stated as large as the room, and what is drawn stands out of its flow, where
nothing measures it. What the layout measures is no box of anything (`Line`): the boxes that are read,
followed and moved are of what is drawn, a `Readout` by the room in it and a number by its `NumberRoom`,
which goes where a play takes the number."""

from __future__ import annotations

import operator

import numpy as np

from palladion.core import ExprPath
from palladion.core import Flex as _CoreFlex
from palladion.core import Group as _CoreGroup
from palladion.core.nodes import Glyph
from palladion.expr import lift
from palladion.ir.schema_fb import PathVerb
from palladion.mobject.frame import frame_of
from palladion.mobject.handle import Mobject
from palladion.mobject.membership import _PROBE, held, last_held, members_now, owner_of, reachable
from palladion.mobject.typeset import Typeset, current_measure_provider
from palladion.mobject.vmobject import VMobject

from . import measure


class Room(VMobject):
    """The corners of a room, a path nothing draws: the engine's box of a node takes in what is not
    visible (package.fbs, `ReadChannel.AnchorBox`). Its owner places it, and it is no member the author has."""

    def __init__(self) -> None:
        super().__init__(stroke_width=0., stroke_opacity=0., fill_opacity=0.)
        self.node.visible = 0.
        self.box = np.zeros(4)

    def hold(self, box) -> None:
        if len(self._points) and np.array_equal(box, self.box):
            return
        self.box = np.asarray(box, dtype=float)
        a = corners(*self.box)
        b = np.roll(a, -1, axis=0)
        self._set_points(np.stack([a, a + (b - a) / 3, a + 2 * (b - a) / 3, b], axis=1).reshape(-1, 3))

    def _reveal(self, start, end) -> list:
        return []


class Line(Mobject):
    """What the layout measures of an item that changes: from its top to its baseline, over the room its
    small layout states. It draws nothing and has no box."""

    def __init__(self) -> None:
        super().__init__(_CoreGroup(type_name="Room"))

    def _point_groups(self, anchors: bool) -> list:
        return []

    def _reveal(self, start, end) -> list:
        return []


class NumberRoom(Mobject):
    """The room of a number that is an item of a layout, or in one: a path nothing draws, for the boxes of
    what holds the number. Its corners are fixed in the number's own coordinates and go where the number is
    drawn in the item, at each instant, whatever moves it. The box of the number itself is of its digits."""

    VERBS = np.array([PathVerb.MoveTo, *[PathVerb.LineTo] * 3], dtype=np.uint8)

    def __init__(self, number, item) -> None:
        super().__init__(ExprPath([], [], type_name="Room"))
        self.node.visible = self.node.stroke_opacity = 0.
        self.node.set_layout_item(in_flow=False)
        self._number, self._item = number, item
        self._corners = np.zeros((0, 3))

    @property
    def number(self):
        return self._number

    def hold(self, box) -> None:
        """The room is `box`, in the item's coordinates, where the number stands now."""
        a, _ = self._in_item(_PROBE.copy())
        at = np.linalg.solve((a[1:] - a[0]).T, (corners(*box) - a[0]).T).T
        if len(self._corners) and np.allclose(at, self._corners, rtol=0., atol=1e-12):
            return
        self._corners, n, frame = at, self._number.node, self._item.node
        M = [[n.read_world(i + 4 * j, frame=frame) for j in (0, 1, 3)] for i in (0, 1)]
        self.node.verbs = self.VERBS
        self.node.points = tuple(lift(m[0] * x + m[1] * y + m[2]) for x, y, _ in at.tolist() for m in M)

    def _in_item(self, points) -> tuple:
        """Points in the number's coordinates, where the item has them: an array and an offset, as a point group."""
        groups, h = self._number._typeset_frame().map_groups([(points, (None, None, None))]), self._number
        while (o := owner_of(h)) is not None and o is not self._item:
            groups, h = o._member_groups(h, groups), o
        return groups[0]

    def _point_groups(self, anchors: bool) -> list:
        return [self._in_item(self._corners.copy())] if len(self._corners) else []

    def _reveal(self, start, end) -> list:
        return []


def corners(x0, y0, x1, y1) -> np.ndarray:
    return np.array([[x0, y0, 0.], [x1, y0, 0.], [x1, y1, 0.], [x0, y1, 0.]])


def changing(item) -> list:
    """What in `item` changes with a value: each number that does, and each `Readout` of one."""
    return _changing([item], members_now)


def _changing(stack: list, below) -> list:
    """`changing` of the handles `stack`; `below` gives what one holds."""
    from palladion.tex.numbers import DecimalNumber

    out, seen = [], set()
    while stack:
        h = stack.pop()
        if id(h) in seen:
            continue
        seen.add(id(h))
        if getattr(h, "KEEPS_ROOM", False):
            if any(isinstance(m, DecimalNumber) and m.value_tracker is not None for m in held(h)):
                out.append(h)
        elif isinstance(h, DecimalNumber) and h.value_tracker is not None:
            out.append(h)
        elif isinstance(h, Typeset):
            stack += [m for m in below(h) if not isinstance(m.node, Glyph)]  # what was added to it
        elif not measure.is_container(h):
            stack += below(h)
    return out


def set_evenly(item) -> None:
    """Gives the digits of each number in `item` that changes one width, so that nothing in its room moves
    but with the count of its digits (`DecimalNumber._set_evenly`)."""
    for h in changing(item):
        if not getattr(h, "KEEPS_ROOM", False) and h.value_range is not None:  # a `Readout` has set its own
            h._set_evenly()


def as_large(item, side: float | None = None):
    """What a matrix or a table arranges and stands beside for its entry `item`: the entry; where a number in it
    changes and says how far, a box as large as its room, which nothing draws. `side`, of -1 to 1, is the edge the
    entry is aligned by, which the number then keeps, as what stands above and below it does."""
    live = [h for h in numbers(item) if h.value_range is not None]
    if not live:
        return item
    from .fitting import _kept_room, check_start

    for h in live:
        check_start(h, "a number in a matrix or a table")
        if side is not None:
            h._set_evenly(side=side)
    room = Room()
    room.hold(_kept_room(item))
    return room


def rooms_of(group):
    """The collection `group` of entries with each that changes `as_large` as it can be; itself where none does."""
    rooms = [as_large(m) for m in group]
    return group if all(a is b for a, b in zip(rooms, group, strict=True)) else type(group)(*rooms)


def needs_room(item) -> bool:
    """Whether `item` changes and says how far: a number without a `value_range` has no room to
    keep, and is refused as it is measured (`DecimalNumber._check_layout_item`)."""
    return any(getattr(h, "KEEPS_ROOM", False) or h.value_range is not None for h in changing(item))


def numbers(item) -> list:
    """The numbers in `item` that change, but for those of a `Readout`, which has their room."""
    return [h for h in changing(item) if not getattr(h, "KEEPS_ROOM", False)]


def _beside(owner) -> set:
    """The nodes beside the item in the node of `owner` (ids), now and as the tree last held them."""
    return {id(h.node) for h in (*owner.extras(), *last_held(owner)) if isinstance(h, (Line, NumberRoom))}


def room_of(owner, container) -> tuple[tuple, float | None]:
    """The box (left, bottom, right, top) of all that the item of `owner` can draw, in the
    coordinates of `owner`, which stands on its own for the while, and the height of its baseline
    where it is one line. It goes by what the tree holds, which as a part comes or goes is what was drawn.
    What does not change in it is measured as in any group item: the build's own layout says how large it is.
    Each number's own room is written on the way (`NumberRoom`)."""
    from .fitting import _box, _grown, check_start

    (item,) = owner._submobjects
    boxes, skip = [], _beside(owner)
    rooms = {id(r.number): r for r in owner.rooms}
    for h in _changing(last_held(owner), last_held):
        if getattr(h, "KEEPS_ROOM", False):
            boxes.append(_box(h))
        else:
            if h.value_range is None:
                raise h._unplaceable(measure.label(container))
            check_start(h, f"{measure.label(container)}")
            boxes.append(_grown(h))
            if (r := rooms.get(id(h))) is not None:
                r.hold(boxes[-1])
        skip.add(id(h.node))
    still = _still(owner, container, skip)
    if still is not None:
        boxes.append(still)
    a = np.array(boxes)
    box = (*a[:, :2].min(axis=0), *a[:, 2:].max(axis=0))
    return tuple(float(v) for v in box), _baseline(item)


def _still(owner, container, skip: set):
    """The box of what does not change in the item, without the nodes `skip`; None for nothing."""
    from .projection import still_group

    handles = {id(h.node): h for h in [*reachable([owner]), *last_held(owner)] if isinstance(h, Typeset)}
    extent = measure._group_extent(owner.node, container, lambda: handles, skip)
    if not extent.typeset:
        return extent.bounds
    request = measure.LayoutRequest((measure.LayoutNode(None, container=measure.FlexLayout()),
                                     measure.LayoutNode(0, group=extent)))
    provider, request = measure._prepared(request, [_CoreFlex(), still_group(owner.node, skip)])
    asked = owner.__dict__.get("_asked")
    if asked is None or asked[0] is not provider or asked[1] != request:
        b = measure._ask(provider, request, owner, f"the size of {measure.label(owner.node)}").boxes[1]
        owner._asked = asked = provider, request, (b.x0 - b.origin_x, b.y0 - b.origin_y, b.x1 - b.origin_x,
                                                   b.y1 - b.origin_y)
    return asked[2]


def _baseline(item) -> float | None:
    """The height of the line `item` is, where it stands upright: a readout's, or a number's digits."""
    line = getattr(item, "_line_base", None)
    if line is None:
        return None
    f = frame_of(item)
    if measure.uniform_scale(f.M) is None:
        return None
    return float(f.M[1, 1] * line() + f.t[1])


# -- what a room depends on ---------------------------------------------------------------------------------
def state_of(owner, outside: list) -> list:
    """The objects that hold all the room of `owner`'s item is worked out from: what its nodes say, and those
    of `outside`, the nodes that expressions in it read; its numbers' handles; and what measures type. Every
    edit puts another object in the place of one, so a list that is the same objects says the same room."""
    out: list = [current_measure_provider(), *owner._submobjects]
    extras = _beside(owner)
    stack = [owner.node]
    while stack:
        n = stack.pop()
        out += vars(n).values()
        out += n._props.values()
        below = [c for c in n.children if id(c) not in extras]
        out += below
        stack += below
    for n in outside:
        out += vars(n).values()
        out += n._props.values()
    for h in changing(owner._submobjects[0]):
        out += (h, *[vars(h).get(k) for k in ("value_range", "edge_to_fix", "number", "_follow")])
    return out


def same(a: list, b: list) -> bool:
    return len(a) == len(b) and all(map(operator.is_, a, b))


def outside_of(owner) -> list | None:
    """The nodes that expressions in `owner`'s item read, and those that theirs do; None where one is read by
    where or how large it is drawn, which more than its own node says."""
    from palladion.timeline.presence import _read_targets, _stated_exprs

    extras = _beside(owner)
    exprs, stack, seen, walked, out = [], [owner.node], set(), set(), []
    while stack:
        n = stack.pop()
        exprs += _stated_exprs(n)
        stack += [c for c in n.children if id(c) not in extras]
    while exprs:
        found, exprs = _read_targets(exprs, walked), []
        for t in found:
            if t.channel != "property":
                return None
            if id(t.node) not in seen:
                seen.add(id(t.node))
                out.append(t.node)
                exprs += _stated_exprs(t.node)
    return out


__all__ = ["Line", "NumberRoom", "Room", "as_large", "changing", "corners", "needs_room", "numbers", "outside_of", "room_of",
           "rooms_of", "same", "set_evenly", "state_of"]

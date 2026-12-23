"""The room of an item that changes with a value (C3 AD11, "An item that changes").

A layout is solved once, before any value is known, and the build measures an item over everything
it can show. A number with a `value_range`, and a `P.Readout` of such numbers, keep a room that no
value changes: the item is that room. In the package the item is a small layout of its own
(`containers._ItemRoom`), as large as the room: two undrawn boxes in its flow, above and below the
baseline, are what is measured, and what is drawn stands out of the flow, where nothing measures it."""

from __future__ import annotations

import numpy as np

from palladion.core import Flex as _CoreFlex
from palladion.core.nodes import Glyph
from palladion.mobject.frame import frame_of
from palladion.mobject.membership import held, last_held, members_now, reachable
from palladion.mobject.typeset import Typeset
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


def needs_room(item) -> bool:
    """Whether `item` changes and says how far: a number without a `value_range` has no room to
    keep, and is refused as it is measured (`DecimalNumber._check_layout_item`)."""
    return any(getattr(h, "KEEPS_ROOM", False) or h.value_range is not None for h in changing(item))


def room_of(owner, container) -> tuple[tuple, float | None]:
    """The box (left, bottom, right, top) of all that the item of `owner` can draw, in the
    coordinates of `owner`, which stands on its own for the while, and the height of its baseline
    where it is one line. It goes by what the tree holds, which as a part comes or goes is what was drawn.
    What does not change in it is measured as in any group item: the build's own layout says how large it is."""
    from .fitting import _box, _grown, check_start

    (item,) = owner._submobjects
    boxes, skip = [], {id(h.node) for h in owner.struts}
    for h in _changing(last_held(owner), last_held):
        if getattr(h, "KEEPS_ROOM", False):
            boxes.append(_box(h))
        else:
            if h.value_range is None:
                raise h._unplaceable(measure.label(container))
            check_start(h, f"{measure.label(container)}")
            boxes.append(_grown(h))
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


__all__ = ["Room", "changing", "corners", "needs_room", "room_of", "set_evenly"]

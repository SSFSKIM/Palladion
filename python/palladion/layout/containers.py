"""Flex and grid containers, laid out at build (C3 AD3, AD11, AD12; V8 owns layout).

A container owns its items (a layout owner): its node is the core container and
theirs are its children. Gaps, padding and sizes are in units.

**Members.** The constructor's keywords are the container's own members:
`Flex(direction, wrap, align, justify, gap, padding, width, height)`;
`Grid(columns, rows, column_gap, row_gap, width, height, padding, areas, align,
justify)`, where `columns=` and `rows=` take a count or the tracks (`"auto"`, a length,
`"1fr"`, `"min"`, `"max"`), `areas` one string per row as CSS's grid-template-areas,
and `justify` aligns the items in their cells (CSS justify-items). `width` and `height`
absent size the container to its items. `layout(**members)` sets them later;
`layout(item, **members)` sets an item's (`grow`, `shrink`, `basis`, `align`, `justify`,
`area`, `column`, `row`, `column_span`, `row_span`, `width`, `height`, `in_flow`).

**The flow is the family.** The items are laid out in the order of the members; Manim's
family methods edit it (`add`, `insert`, `remove`, `add_to_back`, `sort`, `invert`,
`shuffle`), with `reorder(*items)`, which names every item of the flow once in its new
order. `layout(item, in_flow=False)` takes an item out of the flow (it has no slot, and
stays a member). Named differences from Manim: `shuffle` takes a seed, default 0, so
every build gives the same order where Manim draws a new one each run; and `sort`'s key
runs once, in Python, on base values (the default reads each item's centre from the
finished layout), on the base and on `.animate` alike.

**Open and finished.** A container is open inside `with Flex(...) as row:` (and
`Grid`), where the author adds its items, and finished when that block ends; built
without `with`, it is finished when the constructor returns. While a container is open,
a read of a bound it places (an item's centre, width or edge, a placement against an
item, the container's own extent, an item of a container nested in it) raises
`UNFINISHED_LAYOUT_READ` at the author's line (AD3's guard); so does a read of anything
in a layout tree any container of which is open, since the tree is measured whole. A
`with` block re-entered on the same container keeps it open until the outermost one ends. A shift of an item reads
nothing: a slot is a translation (`LayoutOwner._member_linear`).

**The control.** Once finished, the same read asks the layout measurement for the
item's whole layout tree (`measure.py`), once per state of the tree: an item's point
groups are its own plus its slot's origin, and the container's own points are the
corners of its solved box; the walk up the owners (`membership.to_scene`) carries them
on through the container's transform and the owners above.
"""

from __future__ import annotations

import weakref

import numpy as np

from palladion.core import Flex as _CoreFlex
from palladion.core import Grid as _CoreGrid
from palladion.mobject import guards
from palladion.mobject.frame import frame_of
from palladion.mobject.handle import Mobject, _guard_edit
from palladion.mobject.membership import held
from palladion.mobject.owner import LayoutOwner

from . import measure
from . import members as _members

_CASE = guards.register(guards.Case(
    "UNFINISHED_LAYOUT_READ", lambda component: False,  # held by the SDK: the container raises it itself
    "is a bound placed by a container that is still open",
    "finish the container (end its `with` block) and read it then, or express what depends on it as a live read: "
    "`item.live` reads it through the engine, and `a.always.next_to(item, ...)` keeps `a` beside it on every frame"))

# The containers whose `with` block is running, with how many of their blocks are (a
# block re-entered on the same container keeps it open until the outermost one ends).
_OPEN: weakref.WeakKeyDictionary = weakref.WeakKeyDictionary()


class _Container(LayoutOwner):
    """What `Flex` and `Grid` share: the open state, the guard, and reads through the layout."""

    def __enter__(self):
        _OPEN[self] = _OPEN.get(self, 0) + 1
        return self

    def __exit__(self, *exc) -> bool:
        depth = _OPEN.pop(self) - 1
        if depth:
            _OPEN[self] = depth
        return False

    def _guard(self, subject: str) -> None:
        """Raises the container guard when a container anywhere in this one's layout tree is
        still open: the tree is measured whole, so every container in it must be finished.
        Names this container when it is open, else the innermost open one above it, else an
        open one below or beside it."""
        ancestors = measure.chain(self)
        root = ancestors[-1]
        opened = [c for c in list(_OPEN) if measure.in_tree(c, root)]
        if not opened:
            return
        c = next((a for a in ancestors if a in _OPEN), opened[0])
        if c is self:
            needs = f"the layout of {measure.label(c.node)}, which is still open"
        else:
            needs = (f"the layout of the tree {measure.label(self.node)} is in, and {measure.label(c.node)} in it "
                     "is still open")
        guards.raise_case(_CASE, f"reading {subject} needs {needs}: the tree is solved once the `with` block "
                                 f"that builds {measure.label(c.node)} ends: {_CASE.reactive}.")

    def _box(self, node, subject: str) -> measure.LayoutBox:
        b = measure.solve(self, subject).get(id(node))
        if b is None:  # out of the flow, or inside a container that is
            raise measure.out_of_flow(node, subject)
        return b

    def _member_read(self, member: Mobject) -> None:
        """Before a read evaluates `member`'s own geometry (V3's hook, asked up the chain):
        the guard, so a typeset item in an open container raises it before asking for its ink."""
        self._guard(f"where {member!r} is")

    def _member_groups(self, member: Mobject, groups: list) -> list:
        """A member is drawn at its slot: its groups plus the slot's origin, then through
        this container's transform."""
        subject = f"where {member!r} is"
        self._guard(subject)
        b = self._box(member.node, subject)
        o = np.array([b.origin_x, b.origin_y, 0.0])
        return frame_of(self).map_groups([(a + o, off) for a, off in groups])

    def _point_groups(self, anchors: bool) -> list:
        """The corners of the solved box, in this container's own coordinates (the box
        less its origin), through its transform."""
        subject = f"the extent of {measure.label(self.node)}"
        self._guard(subject)
        for member in held(self):  # V3's hook is the one way in to a member, the extent's included
            self._member_read(member)
        b = self._box(self.node, subject)
        x0, y0 = b.x0 - b.origin_x, b.y0 - b.origin_y
        x1, y1 = b.x1 - b.origin_x, b.y1 - b.origin_y
        corners = np.array([[x0, y0, 0.0], [x1, y0, 0.0], [x1, y1, 0.0], [x0, y1, 0.0]])
        return frame_of(self).map_groups([(corners, (None, None, None))])

    # -- the author's members (M2) ---------------------------------------------------------
    def layout(self, item=None, /, **members) -> _Container:
        """`layout(**members)` sets this container's own members, the constructor's names;
        `layout(item, **members)` sets what `item`, one of its items, states: `grow`,
        `shrink`, `basis`, `align`, `justify` (its own alignment across and along the
        flow), `area`, `column`, `row`, `column_span`, `row_span`, `width`, `height` (its
        own border box; a text wraps at its width) and `in_flow`. None makes a member that
        may be absent absent again (`width=None`: sized to the items). Returns the
        container, so calls chain. On `.animate` the same call is a key pose."""
        _guard_edit(self)
        call = f"{_members.var(self)}.layout(...)"
        if item is None:
            self.node.set_layout(**_members.container_members(self.node.TABLE, members, call, _members.var(self)))
        else:
            self._item(item, call)
            item.node.set_layout_item(**_members.item_members(self, item, members, call))
        return self

    def _item(self, item, call: str) -> None:
        """Refuses, naming the form to write, what is not one of this container's items."""
        if not isinstance(item, Mobject):
            raise TypeError(f"{call}: an item is a handle of this container, not {type(item).__name__}; "
                            f"its own members are given without one, `{_members.var(self)}.layout(gap=...)`")
        if item.node is None:
            raise TypeError(f"{call}: {item!r} has no node of its own, so it is no one item: name each of its "
                            "members, or put them in a container of their own")
        if item.node.parent is not self.node:
            raise ValueError(f"{call}: {_members.label(item)} is not an item of {_members.label(self)}: add it first "
                             f"(`{_members.var(self)}.add(item)`), or call `layout` on the container it is an item of")

    # -- the flow: the family methods edit it (M2) -----------------------------------------
    def _flowing(self, m) -> bool:
        """Whether member `m` is in the flow on the base (a member with no node of its own
        flows with its members)."""
        item = None if m.node is None else m.node.layout_item
        return item is None or item.get("in_flow", True)

    def reorder(self, *members) -> _Container:
        """Puts the items of the flow in the order given: every item in the flow named once
        (an item out of the flow keeps its place among the members). Returns the container.
        On `.animate` it is a key pose: the items travel to their new slots."""
        _guard_edit(self)
        flow = [m for m in self.submobjects if self._flowing(m)]
        _check_reorder(self, flow, members, f"{_members.var(self)}.reorder(...)")
        rest = iter(members)
        self.submobjects = [next(rest) if self._flowing(m) else m for m in self.submobjects]
        return self

    def shuffle(self, recursive: bool = False, *, seed: int = 0) -> None:
        """Manim's `shuffle`, with a seed (default 0): the same order in every build, where
        Manim draws a new one each run. `recursive` shuffles each member's members too
        (a container among them with the same seed)."""
        if recursive:
            for m in self.submobjects:
                if isinstance(m, _Container):
                    m.shuffle(recursive=True, seed=seed)
                else:
                    m.shuffle(recursive=True)
        members = list(self.submobjects)
        _random(seed).shuffle(members)
        self.submobjects = members


class Flex(_Container):
    def __init__(self, *children: Mobject, direction: str = "row", wrap: bool = False, align: str = "start",
                 justify: str = "start", gap=0.0, padding=0.0, width=None, height=None, key: str | None = None):
        members = _members.container_members("FlexContainer", dict(
            direction=direction, wrap=wrap, align=align, justify=justify, gap=gap, padding=padding, width=width,
            height=height), "Flex(...)", key or "flex")
        super().__init__(_CoreFlex(key=key).set_layout(**members), *children)  # refused before it owns anything


class Grid(_Container):
    def __init__(self, *children: Mobject, columns, rows=0, column_gap=0.0, row_gap=0.0, width=None, height=None,
                 padding=None, areas=None, align=None, justify=None, key: str | None = None):
        given = dict(columns=columns, rows=rows, column_gap=column_gap, row_gap=row_gap, width=width, height=height,
                     padding=padding, areas=areas)
        given.update({k: v for k, v in (("align", align), ("justify", justify)) if v is not None})
        members = _members.container_members("GridContainer", given, "Grid(...)", key or "grid")
        super().__init__(_CoreGrid(columns=0, key=key).set_layout(**members), *children)



def _random(seed):
    import random

    if isinstance(seed, bool) or not isinstance(seed, int):
        raise TypeError(f"shuffle(seed=...): a seed is a whole number, not {seed!r}")
    return random.Random(seed)


def _check_reorder(container, flow: list, members, call: str) -> None:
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

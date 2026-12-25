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
order. `layout(item, in_flow=False)` takes an item out of the flow: it has no slot, stays
a member and keeps its place among them, and `in_flow=True` puts it back there. The
methods act on the flow (`relayout.Flow`, the one model a pose uses too): `insert`'s index
counts the items in the flow; `reorder`, `sort`, `invert` and `shuffle` permute the items
in the flow and leave one out of it at its index among the members, where `in_flow=True`
finds it again; `add`, `add_to_back` and `insert` put their items in the flow. Each of them,
and `remove`, takes items: a piece of an item (a member of a group the container holds) is
refused, naming the item, and so is an item that a container inside this one owns, since the
tree keeps it there. Named differences from Manim: `shuffle` takes
a seed, default 0, so every build gives the same order where Manim draws a new one each
run; and `sort`'s key runs once, in Python, on base values (the default reads each item's
centre from the finished layout), on the base and on `.animate` alike.

**One member, one item** (C3 AD11). Whatever is given to a container is one item of it: a
path or a text by its own node; a collection (a `Group` or `VGroup`, a table, a matrix, a
brace label) and a path with its parts (an arrow and its tip) by a grouping owner the
container makes over it (`_ItemGroup`: a plain `Group` node at the identity, named after the
object's class and keyed by its key), which the build lays out as one item over its subtree.
So what an author arranged in a group stays arranged, and `Flex(*group)` gives the members one
by one. Outside a container a collection has no node, and nothing changes there. The author's
view stays the object's: `submobjects`, indexing, iteration, `len`, `remove` and the family
name the object, never the group; `layout(obj, ...)`, a pose naming it, `insert`, `reorder` and
`sort` count it once, as one item. Its members are the group's: one added to the object
later is laid out with it, one removed leaves it, and an empty one is an item of no size. What
settlement places (`_placed_members`) lists the group in the object's place. A shift of the
object, once it is an item, moves the group: an offset from its slot, as any item's. A text in
it keeps its lines: a width reaches the container's own items only.

An item that changes with a value and says how far (a number with a `value_range`, a `Readout`, a
collection that holds one) is the room of its widest value: the owner over it is an `_ItemRoom`, a
container as large as the room (`rooms.py`), and what is drawn is out of its flow.

A handle has one place, so a member that is also a piece of another member is refused, and so
is a piece two members share. An object another container holds is refused, naming it; one another
owner holds, by the kernel's one-parent rule; so is `scene.add(obj)` while its container
is not on that scene (beside it, the object is drawn once, with the container, as any
owner's member is). A layout inside such a group is refused: the build measures a group item
over the paths, texts and groups in it, and a layout has no size before it is solved.

**On `.animate`** the same methods, `layout` and `reorder` are a key pose of the
container whose span is the animation's interval and whose rate is its rate function
(`run_time=0`: a pose that steps); chained methods are one pose, and a chain may mix them
with property changes, which are clips as ever. The items travel from their slots to the
new ones; nothing is a tween. The tree does not change in time: `.animate.add(x)` (and
`insert`, `add_to_back`) makes `x` the container's child from the hand-over on (the first
`scene.to_wire()`), out of the flow until the pose, and introduces it at the animation's
end; `.animate.remove(x)` takes it out of the
flow there and removes it from the screen, and it stays an item. `in_flow` changes the
flow without presence. In one chain each item's last membership call wins, and the pose
is the chain's net effect on the flow (`remove(a).add(a)` puts `a` back, at the end). A
call's arguments are refused where it is written; the chain's values, and what a
`reorder` must name given the chain before it, at the hand-over, which then changes
nothing; what depends on the poses before it (an item that is not the container's at
that pose, a `reorder` that is not the flow then), at the compile, and V3's builder then
undoes the hand-over's adoption, leaving no trace of it. Order in a pose is absolute
(`relayout.py`), and poses apply in the order written, save two in different branches of
a `Parallel`, which the build applies in the order their spans end.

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
on through the container's transform and the owners above. A read is of the base state:
a pose on the timeline changes what the engine draws from its time on, never what
`row[1].get_center()` returns (the timed value is `row[1].live`'s). An item out of the
flow has no slot, and its read is refused.
"""

from __future__ import annotations

import contextlib
import random
import weakref

import numpy as np

from palladion.core import Flex as _CoreFlex
from palladion.core import Grid as _CoreGrid
from palladion.core import Group as _CoreGroup
from palladion.mobject import guards
from palladion.mobject import manim_math as mm
from palladion.mobject.copying import SHADOW, _bake, copy_handle, shadowing
from palladion.mobject.frame import add, authored, frame_of
from palladion.mobject.handle import Mobject, _guard_edit, is_view
from palladion.mobject.membership import (
    follow, held, last_held, members_now, owner_of, reachable, reading, register_owner, scene_edits, undone)
from palladion.mobject.owner import LayoutOwner, Owner
from palladion.mobject.handle import settling
from palladion.mobject.placement import OWN_READS_LIVE
from palladion.mobject.plain_reads import Off
from palladion.mobject.slots import from_slot, note_shift, shifted, to_slot
from palladion.mobject.stepping import CALL, register as _hook
from palladion.mobject.values import fold, is_expr
from palladion.rate import linear

from . import item_checks as _item_checks
from . import measure
from .areas import Area, page_area
from . import members as _members
from . import reach as _reach
from . import relayout as _relayout
from . import rooms as _rooms

_IN_CALL = False  # this module's hint that a stepped bake's call is active (`stepping.register`)
_hook(globals())

_CASE = guards.register(guards.Case(
    "UNFINISHED_LAYOUT_READ", lambda component: False,  # held by the SDK: the container raises it itself
    "is a bound placed by a container that is still open",
    "finish the container (end its `with` block) and read it then, or express what depends on it as a live read: "
    "`item.live` reads it through the engine, and `a.always.next_to(item, ...)` keeps `a` beside it on every frame"))

# The containers whose `with` block is running, with how many of their blocks are (a
# block re-entered on the same container keeps it open until the outermost one ends).
_OPEN: weakref.WeakKeyDictionary = weakref.WeakKeyDictionary()


class _ItemGroup(Owner):
    """The grouping owner a container makes over a member of several nodes (C3 AD11):
    a plain `Group` node at the identity, named after the object's class and keyed by its
    key, holding the object's pieces, which the build lays out as one item. The author never
    names it: the container's members name the object, and what settlement places
    (`_Container._placed_members`) names this in its place."""

    RIGID = False
    LAYS_OUT = True
    KEEPS_MEMBERS_PLACED = True

    def __init__(self, obj: Mobject, container: _Container):
        # No settlement here: the container's, which reaches this through `_placed_members`,
        # places the object's pieces under it with everything else, or refuses before any
        # link changes.
        Mobject.__init__(self, self._made(obj))
        register_owner(self)
        self._submobjects = [obj]
        obj._parents[id(self)] = weakref.ref(self)
        self._parents[id(container)] = weakref.ref(container)

    @staticmethod
    def _made(obj):
        return _CoreGroup(type_name=type(obj).__name__, key=getattr(obj, "key", None))

    def off_slot(self) -> tuple:
        """What `offset` has moved it by."""
        return authored(self.node, "translation")

    def offset(self, v) -> None:
        """The object moved whole, by `v` in the scene: its offset from the slot, which its
        pieces' own places are not (the slot boxes them wherever they are)."""
        v = self._shift_in(v)
        self.node.translation = tuple(add(t, v[i]) for i, t in enumerate(authored(self.node, "translation")))

    def _member_read(self, member: Mobject) -> None:
        if isinstance(box := owner_of(self), _Container):
            box._refit()

    @contextlib.contextmanager
    def apart(self):
        """The group on its own, for the while: what is read and moved in it is in its own
        coordinates, which no slot changes, and a move of the whole says nothing."""
        node = self.node
        held_by, stated = node.parent, node.stated_properties()
        node.parent = None
        try:
            yield
        finally:
            node.parent = held_by
            node.replace_stated_properties(stated)

    def _members_moving(self, entering: list, leaving: list):
        """What joins the object once the layout has placed it stays where it was drawn, and so
        does what leaves it, as in Manim, whose points are absolute: `lines.add(c.next_to(lines,
        DOWN))` puts `c` below the lines. The object itself comes and goes as it is, and while
        nothing places it (its container is open, or it is out of the flow) its members' places are
        those they have to one another."""
        from palladion.glyphs.typeset import _apply, _between, _chain, _converted, _snapshot, _undo

        box = owner_of(self)
        if not self._submobjects or not last_held(self) or not isinstance(box, _Container) or not box._places(self):
            return None
        moves = [(h, src, self) for h, src in entering if not getattr(src, "KEEPS_MEMBERS_PLACED", False)]
        moves += [(h, self, dst) for h, dst in leaving if not isinstance(dst, LayoutOwner)]
        edits, saved = [], []
        for h, src, dst in moves:
            edit = _between(None if src is None else _chain(src, h), None if dst is None else _chain(dst, h))
            if edit is None or (dst is self and any(is_expr(fold(v)) for v in edit[1])):
                raise ValueError(
                    f"{_members.label(self._submobjects[0])}, an item of {_members.label(box)}: {_members.label(h)} "
                    "cannot be kept where it is drawn as it " + ("joins" if dst is self else "leaves") + ", since "
                    + (f"{_members.label(box)} follows a value or is" if edit else "one of them is")
                    + " turned out of the picture plane: change the members before the layout is moved")
            edits.append((h, edit))
        try:
            for h, (L, t) in edits:
                for c in _converted(h):
                    saved.append(_snapshot(c))
                    _apply(c, L, t)
                    note_shift(c)
        except BaseException:
            _undo(saved)
            raise
        return lambda: _undo(saved)

    def _member_groups(self, member: Mobject, groups: list) -> list:
        return groups if authored(self.node, "translation") == (0.0, 0.0, 0.0) else frame_of(self).map_groups(groups)

    def __repr__(self) -> str:
        return f"<item group of {self._submobjects[0]!r}>" if self._submobjects else "<item group>"


class _ItemRoom(_ItemGroup):
    """The group over an item that changes with a value and keeps a room that no value changes
    (`rooms.py`). Its node is a small container that states the size of the room. A `Line` in its flow
    ends at the item's baseline (the first baseline of a column is the bottom of what is first in it), and
    the item's nodes are out of its flow, so the build measures the room and draws the item over it. The
    build centres a container on its own origin, so the node is moved by the middle of the room, which the
    item's nodes need not be about. Beside the item's nodes are the rooms of the numbers in it, which move
    with them."""

    KEEPS_ROOM = True

    def __init__(self, obj: Mobject, container: _Container):
        self.line, self.rooms = _rooms.Line(), []
        self._room = self._middle = self._seen = None
        self._in_slot = True
        super().__init__(obj, container)
        self.line._parents[id(self)] = weakref.ref(self)

    def extras(self) -> list:
        """What stands in its node beside the item."""
        return [*self.rooms, self.line]

    @staticmethod
    def _made(obj):
        # An object with a node of its own keeps its key: this one is between it and the layout.
        return _CoreFlex(direction="column", type_name=type(obj).__name__,
                         key=getattr(obj, "key", None) if obj.node is None else None)

    def off_slot(self) -> tuple:
        x, y = self._middle if self._in_slot and self._middle is not None else (0., 0.)
        t = authored(self.node, "translation")
        return (add(t[0], x), add(t[1], y), t[2])

    def in_slot(self, there: bool) -> bool:
        """Whether its container says where it stands. Out of the flow, the item is drawn where its own
        nodes are. Returns what held before."""
        was = self._in_slot
        if there is not was:
            t = self.off_slot()
            self._in_slot = there
            self._stand(t)
        return was

    def _stand(self, off) -> None:
        x, y = self._middle if self._in_slot and self._middle is not None else (0., 0.)
        self.node.translation = add(off[0], -x), add(off[1], -y), off[2]

    def keep_room(self) -> None:
        """Writes the room the item needs now. The copy that stands for it after a play keeps the one it was
        laid out in, whatever the plays moved in it."""
        box = owner_of(self)
        if self.__dict__.get("_keeping") or self.__dict__.get("_played") or not self._submobjects or box is None:
            return
        if self._seen is not None and _rooms.same(_rooms.state_of(self, self._seen[0]), self._seen[1]):
            return  # nothing it is worked out from was edited since
        self._keeping, self._seen = True, None
        reads = OWN_READS_LIVE.set(False)  # the room stands still, whatever the placement that asks follows
        try:
            with settling(), Off():
                _item_checks.refuse_unmeasured(box, self._submobjects[0])
                with self.apart():
                    self.node.translation = (0., 0., 0.)
                    (x0, y0, x1, y1), base = _rooms.room_of(self, box.node)
                y0 = y0 if base is None else min(y0, base)
                room = x0, y0, x1, y1, y0 if base is None else min(base, y1)
                if room != self._room:
                    off = self.off_slot()
                    self._room, self._middle = room, ((x0 + x1) / 2, (y0 + y1) / 2)
                    self.line.node.set_layout_item(height=y1 - room[4])
                    self.node.set_layout(width=x1 - x0, height=y1 - y0)
                    self._stand(off)
            if (outside := _rooms.outside_of(self)) is not None:
                self._seen = outside, _rooms.state_of(self, outside)
        finally:
            OWN_READS_LIVE.reset(reads)
            del self._keeping

    def _placed_members(self) -> list:
        now = _rooms.numbers(self._submobjects[0]) if self._submobjects else []
        if len(now) != len(self.rooms) or any(r.number is not n for r, n in zip(self.rooms, now, strict=True)):
            kept = {id(r.number): r for r in self.rooms}
            self.rooms, self._seen = [kept.get(id(n)) or _rooms.NumberRoom(n, self) for n in now], None
            for r in self.rooms:
                r._parents[id(self)] = weakref.ref(self)
        return [*self._submobjects, *self.extras()]

    def _members_moving(self, entering: list, leaving: list):
        entering, leaving = ([(h, o) for h, o in side if not isinstance(h, (_rooms.Line, _rooms.NumberRoom))]
                             for side in (entering, leaving))
        undos = [super()._members_moving(entering, leaving)]
        for h, there in [*((h, False) for h, _ in entering), *((h, None) for h, _ in leaving)]:
            node, was = h.node, h.node.layout_item
            undos.append(lambda node=node, was=was: setattr(node, "layout_item", was))
            node.layout_item = None if there is None else {"in_flow": there}

        def undo() -> None:
            for one in reversed(undos):
                if one is not None:
                    one()

        return undo

    def _member_groups(self, member: Mobject, groups: list) -> list:
        self.keep_room()
        return super()._member_groups(member, groups)

    def _hand_over(self) -> None:
        super()._hand_over()
        self.keep_room()

    def _copied(self) -> None:
        super()._copied()
        for h in self.extras():
            h._parents[id(self)] = weakref.ref(self)
        self._seen = None
        self._played = SHADOW[0] > 0


def redraw(was, new) -> None:
    """In the script's copy: `new`, as a play or a line drew `was` anew, stands where it is seen. Where a layout holds
    `was`, by itself or in an item, `new` takes its place there and goes where the layout goes. The layout stays as it
    was made, since no play makes one lay out its items again: the item is laid out as it was before this."""
    old = _tops(was)
    at = old[0] if old else None
    while at is not None and not isinstance(box := owner_of(at), _Container):
        at = box
    if at is None:
        return
    if any(h.node.parent is not old[0].node.parent for h in old):
        raise ValueError(f"{_members.label(was)} is drawn in several places")
    edits, parent, item = undone(scene_edits(old[0])), old[0].node.parent, old[0].node.layout_item
    if not isinstance(at, _ItemGroup):  # an item of one node, `was` itself
        group = _ItemGroup(was, box)
        measure.stand_in(group.node, at)
        group.node.layout_item, item, group.node.parent = item, None, parent
        parent.children[next(i for i, c in enumerate(parent.children) if c is at.node)] = group.node
        box._item_groups = [*box.__dict__.get("_item_groups", ()), (was, group)]
        at.node.parent, parent, k = None, group.node, 0
    else:
        group = at
        if measure.stands_in(at.node) is None:
            with shadowing():
                measure.stand_in(at.node, copy_handle(at, {}))
        k = next(i for i, c in enumerate(parent.children) if c is old[0].node)
        for h in old:
            h.node.parent = None
            parent.children = [c for c in parent.children if c is not h.node]
    group._submobjects = [new if m is was else m for m in group._submobjects]
    box._submobjects = [new if m is was else m for m in box._submobjects]
    box._item_groups = [(new if m is was else m, g) for m, g in box._item_groups]
    drawn = _tops(new)
    parent.children[k:k] = [h.node for h in drawn]
    for h in drawn:
        h.node.parent, h.node.layout_item = parent, item
        _bake(h, {id(h): h}, edits, held)


def _tops(handle) -> list:
    """What `handle` draws, each part that no other of its parts holds."""
    nodes = {id(h.node): h for h in reachable([handle]) if h.node is not None}
    return [h for h in nodes.values() if h.node.parent is None or id(h.node.parent) not in nodes]


class _Container(LayoutOwner):
    """What `Flex` and `Grid` share: the open state, the guard, and reads through the layout."""

    # -- one member, one item (AD11): the groups over the members of several nodes -------------
    def _placed_members(self) -> list:
        """The members, each of several nodes replaced by its group (V3's hook). Every
        settlement of this container asks it before any link changes, whatever changed (a
        member of a group held here included), so it refuses there what cannot be placed
        (`_check_placement`)."""
        groups = self.__dict__.get("_item_groups") or ()
        self._check_placement(groups)
        if not groups:
            return self._submobjects
        return [next((g for o, g in groups if o is m), m) for m in self._submobjects]

    def _members_moving(self, entering: list, leaving: list):
        """Where an item was put before it joined is not an offset from the slot it gets now, and
        one that leaves has no slot (`mobject/slots.py`)."""
        undos = [from_slot(h, back=not getattr(dst, "KEEPS_MEMBERS_PLACED", False))
                 for h, dst in leaving if not isinstance(dst, _Container)]
        undos += [to_slot(h) for h, _ in entering if measure.flowing(h.node)]
        undos = [one for one in undos if one is not None]

        def undo() -> None:
            for one in reversed(undos):
                one()

        return undo

    def _check_placement(self, groups) -> None:
        """Refuses a layout inside an item that is a group, a part given to an item that is one
        path, and a handle with two places: a piece of two items, or an item that is a piece of
        another."""
        me, call = _members.label(self), f"{_members.var(self)}'s members"

        def two_places(m, o) -> ValueError:
            return ValueError(
                f"{call}: {_members.label(m)} is an item of {me} and a piece of {_members.label(o)}, which {me} lays "
                f"out as one item: a handle has one place, so take it out of one of them (`{_members.var(self)}"
                f".remove(...)`, or `{type(o).__name__.lower()}.remove(...)` on the object)")

        # Every handle of a group, and every node (an alias stands for the same drawing), by id -> its item
        whole: dict[int, Mobject] = {id(o): o for o, _ in groups}
        for o, _ in groups:
            for h in _relayout.pieces(o):
                for k in (h, h.node):
                    if k is None or (other := whole.setdefault(id(k), o)) is o:
                        continue
                    if other is h:
                        raise two_places(h, o)
                    raise ValueError(
                        f"{call}: {_members.label(h)} is a piece of {_members.label(other)} and of {_members.label(o)}, "
                        f"and {me} lays out each as one item: a handle has one place, so give it to one of them, and a "
                        "copy (`.copy()`) to the other")
                if measure.is_container(h):
                    raise TypeError(
                        f"{call}: {_members.label(o)} holds {_members.label(h)}, and {me} lays a group out as one item, "
                        "which cannot hold a layout: write a layout in place of the group, "
                        "`P.Flex(*group, direction=\"column\")`, which is one item too, or give the members one by one, "
                        "`*group`")
        for m in self._submobjects:
            if any(m is o for o, _ in groups):
                continue
            if _relayout.is_one_object(m):
                raise ValueError(
                    f"{call}: {_members.label(m)} got a part, {_members.label(members_now(m)[0])}, once it was an item "
                    f"of {me}, which placed it as one drawing: give it its parts before it goes into the layout, or "
                    "put the two in a group, which is one item, `P.VGroup(item, part)`")
            if (o := whole.get(id(m)) or whole.get(id(m.node))) is not None:
                raise two_places(m, o)

    def _set_members(self, members: list) -> None:
        """Every change of the members, as one reversible change: each member of several
        nodes that joins is checked first (the whole batch, before any link), then gets a
        group of its own, whose node is born under this container's (so a settlement adopting
        the object's pieces from this container's scene sees it there); each object that
        leaves has its group released (V3's second rule: emptied, so the object's nodes are
        free) before the settlement, which then detaches the group's node. A refused change
        leaves the members, the groups and every link as they were."""
        if not _IN_CALL or CALL.get() is None:  # in a baked call, `Mobject._set_members` says what cannot change there
            _guard_edit(self, membership=True)
        before = list(self.__dict__.get("_item_groups", ()))
        held_now = self._submobjects
        keep: list = []
        joining: list = []
        for m in members:
            if any(m is o for o, _ in keep) or any(m is o for o in joining):
                continue
            g, room = next((g for o, g in before if o is m), None), _rooms.needs_room(m)
            if g is not None and isinstance(g, _ItemRoom) is room:  # one that stays keeps its group, even with one piece left
                keep.append((m, g))
            elif g is not None or room or _relayout.is_one_object(m):
                joining.append(m)
        for m in joining:  # the whole batch, before anything is made
            self._check_one_owner(m)
        stale = [(o, g) for o, g in before if not any(o is k for k, _ in keep)]
        made: list = []
        released: list = []
        try:
            for m in joining:
                g = (_ItemRoom if _rooms.needs_room(m) else _ItemGroup)(m, self)
                g.node.parent = self.node  # born under this container; the settlement adds the child link
                if any(m is h for h in held_now):  # an item already, which now changes with a value or no longer does
                    old = next((g for o, g in before if o is m), None)
                    g.node.layout_item = (m if old is None else old).node.layout_item
                    offset = shifted(m) if old is None else old.off_slot()
                    g.node.translation = tuple(offset)
                made.append((m, g))
            by_obj = {id(o): g for o, g in [*keep, *made]}
            self._item_groups = list({id(m): (m, by_obj[id(m)]) for m in members if id(m) in by_obj}.values())
            for o, g in stale:
                g._parents.pop(id(self), None)
                released.append((o, g))
                g.remove(o)  # settles the group alone: the object's pieces are detached
            super()._set_members(members)
            for o, g in released:  # the group's offset from its slot stays with the object, as a path's does
                if not any(o is m for m in members) and (offset := g.off_slot()) != (0.0, 0.0, 0.0):
                    o._put(offset)
            for m, g in made:
                if isinstance(g, _ItemRoom):
                    _rooms.set_evenly(m)
        except BaseException:
            self._item_groups = before
            for o, g in made:
                o._parents.pop(id(g), None)
                g._submobjects = []
                if g.node.parent is self.node and not any(c is g.node for c in self.node.children):
                    g.node.parent = None
            for o, g in reversed(released):  # the group takes its object back, under this container
                g._parents[id(self)] = weakref.ref(self)
                if not any(x is o for x in g._submobjects):
                    g.add(o)
            raise

    def _check_one_owner(self, m) -> None:
        """Refuses an object another container lays out as one item, naming that container:
        the object's own grouping owner is read directly from the handles whose member it is
        (the group is not the author's to name)."""
        for ref in list(m._parents.values()):
            g = ref()
            if not isinstance(g, _ItemGroup) or not any(x is m for x in g._submobjects):
                continue
            for cref in list(g._parents.values()):
                c = cref()
                if c is not None and c is not self and c._group_of(m) is g:
                    raise ValueError(
                        f"{type(self).__name__}: {_members.label(m)} is an item of {measure.label(c.node)}, which is "
                        f"not added with it: add the {c.node.type_name} instead, or remove it from there first "
                        f"(`{_members.var(c)}.remove(...)`)")

    def _group_of(self, m):
        """The group standing for `m` as an item, or None."""
        return next((g for o, g in self.__dict__.get("_item_groups", ()) if o is m), None)

    def _item_node(self, m):
        """The node that stands for `m` as an item: its group's for an object, else its own."""
        g = self._group_of(m)
        return g.node if g is not None else m.node

    def _items(self) -> list:
        """The handles whose nodes this container's node holds (`held`), each group named
        by its object: the items in the author's view."""
        return [item for item, node in self._held_items()]

    def _held_items(self):
        objects = {id(g): o for o, g in self.__dict__.get("_item_groups", ())}
        for h in held(self):
            yield objects.get(id(h), h), h.node

    def _copied(self) -> None:
        """A copy's groups (copied through the memo) record the copy as their container."""
        super()._copied()
        for _, g in self.__dict__.get("_item_groups", ()):
            g._parents[id(self)] = weakref.ref(self)

    def __setstate__(self, state) -> None:
        super().__setstate__(state)
        for _, g in self.__dict__.get("_item_groups", ()):
            g.__dict__.setdefault("_parents", {})[id(self)] = weakref.ref(self)

    def __enter__(self):
        _OPEN[self] = _OPEN.get(self, 0) + 1
        return self

    def __exit__(self, *exc) -> bool:
        depth = _OPEN.pop(self) - 1
        if depth:
            _OPEN[self] = depth
        return False

    def _hand_over(self) -> None:
        """A hand-over starts a build: the poses the last compile declared no longer count
        for `reach.width_reaches` (this build's compile declares its own), and what no layout
        can measure is refused."""
        super()._hand_over()
        self._refit()
        self._keep_rooms()
        _reach.begin_build(self)
        _item_checks.check(self)

    def _refit(self) -> bool:
        """Before a read of the tree this is in begins, and as it is handed over: an item that began to
        change with a value since it joined (a number animated, a part added to a group) gets the group
        that keeps its room, and one that no longer does gives it up. Whether any did."""
        root = measure.chain(self)[-1]
        if reading.trees and id(root) in reading.trees:
            return False  # done as this read, or an earlier one of those it is part of, began
        changed, stack = False, [root]
        while stack:
            c = stack.pop()
            if any(_rooms.needs_room(m) is not isinstance(g := c._group_of(m), _ItemRoom) and (
                    g is None or measure.stands_in(g.node) is None) for m in c._submobjects):
                changed = True
                with settling():
                    c._set_members(list(c._submobjects))
            for m in c._submobjects:  # a second number a group got
                if isinstance(c._group_of(m), _ItemRoom):
                    _rooms.set_evenly(m)
            for _, g in c.__dict__.get("_item_groups", ()):  # another number in it began to change, or no longer does
                if isinstance(g, _ItemRoom) and any(h.node.parent is not g.node for h in g._placed_members()[1:]):
                    changed = True
                    follow(g)
            stack += [m for m in c._submobjects if isinstance(m, _Container)]
        return changed

    def _keep_rooms(self) -> None:
        """Before its layout is asked for: each item that changes with a value has the room it needs now."""
        for _, g in self.__dict__.get("_item_groups", ()):
            if isinstance(g, _ItemRoom):
                g.keep_room()
        for m in self._submobjects:
            if isinstance(m, _Container):
                m._keep_rooms()

    def _opened(self) -> list:
        """The containers of this one's layout tree that are still open."""
        root = measure.chain(self)[-1]
        return [c for c in list(_OPEN) if measure.in_tree(c, root)]

    def _places(self, item) -> bool:
        """Whether the layout says where `item`, one it holds, stands: its tree is finished, and it
        is in the flow, as every container around it is."""
        return not self._opened() and all(measure.flowing(h.node) for h in (item, *measure.chain(self)[:-1]))

    def _guard(self, subject: str) -> None:
        """Raises the container guard when a container anywhere in this one's layout tree is
        still open: the tree is measured whole, so every container in it must be finished.
        Names this container when it is open, else the innermost open one above it, else an
        open one below or beside it."""
        ancestors = measure.chain(self)
        if reading.trees and id(ancestors[-1]) in reading.trees:
            return  # solved in this read, so finished
        opened = self._opened()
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

    def base_slots(self) -> tuple[tuple[Mobject, measure.LayoutBox], ...]:
        """Snapshot the direct, in-flow (item, slot) pairs in member order.

        Each slot is a border box in this container's local coordinates, before
        timeline edits or the item's extra translation. It is not an ink bound.
        Read the whole grid once, e.g. to place a backdrop behind each item.
        After an edit take another snapshot; the handles persist but the boxes
        returned here never change.
        """
        if is_view(self):
            raise TypeError("a live or captured view has no static slots: use the original container's "
                            "base_slots() for its initial layout")
        self._refit()
        subject = f"the base slots of {measure.label(self.node)}"
        self._guard(subject)
        measure.check_flow(self.node, subject)
        boxes = measure.solve(self, subject)
        return tuple((item, boxes[id(node)]) for item, node in self._held_items() if measure.flowing(node))

    def _box(self, node, subject: str) -> measure.LayoutBox:
        b = measure.solve(self, subject).get(id(node))
        if b is None:  # out of the flow, or inside a container that is
            raise measure.out_of_flow(node, subject)
        return b

    def _member_read(self, member: Mobject) -> None:
        """Before a read evaluates `member`'s own geometry (V3's hook, asked up the chain):
        the guard, so a typeset item in an open container raises it before asking for its ink;
        then the member's slot, refused when it or a container it is inside is out of the
        flow, before its ink or the layout is asked for."""
        if self._refit():
            member = next((g for o, g in self._item_groups if o is member), member)
        subject = f"where {member!r} is"
        self._guard(subject)
        measure.check_flow(member.node, subject)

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
        less its origin, and for a nested one its measured scale), through its transform."""
        self._refit()
        subject = f"the extent of {measure.label(self.node)}"
        self._guard(subject)
        measure.check_flow(self.node, subject)
        for member in held(self):  # V3's hook is the one way in to a member, the extent's included
            if measure.flowing(member.node):  # one out of the flow is not measured
                self._member_read(member)
        x0, y0, x1, y1 = self._own_box(self._box(self.node, subject))
        corners = np.array([[x0, y0, 0.0], [x1, y0, 0.0], [x1, y1, 0.0], [x0, y1, 0.0]])
        return frame_of(self).map_groups([(corners, (None, None, None))])

    def _own_box(self, b: measure.LayoutBox) -> tuple[float, float, float, float]:
        """Its solved box `b` in its own coordinates, where its items' boxes are."""
        x0, y0 = b.x0 - b.origin_x, b.y0 - b.origin_y
        x1, y1 = b.x1 - b.origin_x, b.y1 - b.origin_y
        if measure.is_container(owner_of(self)):
            # A nested container's box is in its parent's coordinates, under the constant
            # scale the stage measured it at (it lays one out only under a uniform one):
            # its transform maps the corners, so take that scale out first.
            k = measure.uniform_scale(measure.measured_linear(self.node))
            if k is not None:
                x0, y0, x1, y1 = x0 / k, y0 / k, x1 / k, y1 / k
        return x0, y0, x1, y1

    # -- the author's members (M2) ---------------------------------------------------------
    def layout(self, item=_relayout.OMITTED, /, **members) -> _Container:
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
            raise _relayout.no_item(call, self)
        if item is _relayout.OMITTED:
            self.node.set_layout(**_members.container_members(self.node.TABLE, members, call, _members.var(self)))
        else:
            self._item(item, call)
            _guard_edit(item)  # its own node is written: a handle the timeline has taken is not edited
            node = self._item_node(item)
            node.set_layout_item(**_members.item_members(self, item, members, call))
            self._slotted(item, measure.flowing(node))
        return self

    def _item(self, item, call: str) -> None:
        """Refuses, naming the form to write, what is not one of this container's items."""
        if not isinstance(item, Mobject):
            raise TypeError(f"{call}: an item is a handle of this container, not {type(item).__name__}; "
                            f"its own members are given without one, `{_members.var(self)}.layout(gap=...)`")
        node = self._item_node(item)
        _relayout.refuse_piece(self, call, item)
        if node is None or node.parent is not self.node:
            raise ValueError(f"{call}: {_members.label(item)} is not an item of {_members.label(self)}: add it first "
                             f"(`{_members.var(self)}.add(item)`), or call `layout` on the container it is an item of")

    # -- the flow: the family methods edit it (M2; `relayout.Flow`, the model a pose uses too) ----
    def _slotted(self, item, there: bool):
        """`item` has a slot from now on, or has none. Returns the undo, or None."""
        group = self._group_of(item)
        if isinstance(group, _ItemRoom):
            was = group.in_slot(there)
            return None if was is there else lambda: group.in_slot(was)
        return (to_slot if there else from_slot)(item)

    def _set_flow(self, flow: _relayout.Flow) -> None:
        """The members as `flow` orders them; an item it puts back in the flow states so."""
        joining = [m for m in flow.seq if (n := self._item_node(m)) is not None and flow.on[id(m)]
                   and not measure.flowing(n)]
        self.submobjects = flow.seq
        for m in joining:
            self._item_node(m).set_layout_item(in_flow=True)
            self._slotted(m, True)

    def add(self, *mobjects) -> _Container:
        """Manim's `add`: the items go to the end, in the flow."""
        if not (parts := self._own_values(mobjects)) and mobjects:
            return self
        mobjects = parts
        self._assert_valid_submobjects(mobjects)
        _relayout.check_held(self, "add", f"{_members.var(self)}.add(...)", mobjects)
        flow = _relayout.Flow.base(self)
        flow.add(mm.remove_list_redundancies(list(mobjects)))
        self._set_flow(flow)
        return self

    def add_to_back(self, *mobjects) -> _Container:
        """Manim's `add_to_back`: the items go to the front, in the flow."""
        mobjects = self._own_values(mobjects)
        self._assert_valid_submobjects(mobjects)
        _relayout.check_held(self, "add_to_back", f"{_members.var(self)}.add_to_back(...)", mobjects)
        flow = _relayout.Flow.base(self)
        flow.add_to_back(_relayout.first_wins(mobjects))
        self._set_flow(flow)
        return self

    def insert(self, index: int, mobject) -> None:
        """Manim's `insert`, the index counting the items in the flow: `mobject` joins the
        flow at that place."""
        call = f"{_members.var(self)}.insert(...)"
        index = _relayout.index(index, call)
        self._assert_valid_submobjects([mobject])
        _relayout.check_held(self, "insert", call, [mobject])
        flow = _relayout.Flow.base(self)
        flow.insert(index, mobject)
        self._set_flow(flow)

    def remove(self, *mobjects) -> _Container:
        """Manim's `remove`: the members named leave the container."""
        _relayout.check_held(self, "remove", f"{_members.var(self)}.remove(...)", mobjects)
        return super().remove(*mobjects)

    def reorder(self, *members) -> _Container:
        """Puts the items of the flow in the order given: every item in the flow named once
        (an item out of the flow keeps its place among the members). Returns the container.
        On `.animate` it is a key pose: the items travel to their new slots."""
        _guard_edit(self)
        call = f"{_members.var(self)}.reorder(...)"
        flow = _relayout.Flow.base(self)
        flow.reorder(members, call)
        self._set_flow(flow)
        return self

    def sort(self, point_to_num_func=lambda p: p[0], submob_func=None) -> _Container:
        """Manim's `sort`, of the items in the flow (an item out of it keeps its place and is
        not read): the key runs once, now, on base values."""
        call = f"{_members.var(self)}.sort(...)"
        flow = _relayout.Flow.base(self)
        flow.sort(_relayout.sort_key(point_to_num_func, submob_func, call))
        self._set_flow(flow)
        return self

    def invert(self, recursive: bool = False) -> None:
        """Manim's `invert`, of the items in the flow."""
        if recursive:
            for m in self.submobjects:
                m.invert(recursive=True)
        flow = _relayout.Flow.base(self)
        flow.invert()
        self._set_flow(flow)

    def shuffle(self, recursive: bool = False, *, seed: int = 0) -> None:
        """Manim's `shuffle` of the items in the flow, with a seed (default 0): the same
        order in every build, where Manim draws a new one each run. `recursive` shuffles
        each member's members too (a container among them with the same seed; any other
        member by its own `shuffle`, drawing from a generator seeded from this one, so the
        seed decides the whole edit and the process's own generator is left as it was)."""
        rng = _relayout.seeded(seed)
        if recursive:
            for m in self.submobjects:
                if isinstance(m, _Container):
                    m.shuffle(recursive=True, seed=seed)
                else:
                    state = random.getstate()  # Mobject.shuffle draws from the module's generator
                    random.seed(rng.getrandbits(64))
                    try:
                        m.shuffle(recursive=True)
                    finally:
                        random.setstate(state)
        flow = _relayout.Flow.base(self)
        flow.shuffle(rng)
        self._set_flow(flow)

    # -- on `.animate`: one key pose per animation (M3; V3's seam) ---------------------------
    def _layout_method(self, name: str) -> bool:
        return name in _relayout.METHODS

    def _layout_presence(self, name: str, args, kwargs) -> tuple[list, list]:
        return _relayout.presence(self, name, args, kwargs)

    def _layout_adopt(self, calls):
        return _relayout.adopt(self, calls)

    def _layout_pose(self, calls, *, interval, rate_func, site, scene) -> None:
        sets = _relayout.plan(self, calls, scene, site)
        still = interval.max == 0  # a pose that steps: no span, no rate
        _relayout.declare(self, scene, sets, during=interval,
                          rate=None if still or rate_func is linear else rate_func, site=site)


class Flex(_Container):
    """A row or column of items, laid out at build (CSS flexbox): `direction`, `wrap`,
    `align`, `justify`, `gap`, `padding`, and its own `width` and `height` (absent: sized
    to its items). `align` is "start", "center", "end", "stretch" or "baseline"; `justify` is
    "start", "center", "end", "space_between", "space_around" or "space_evenly". Its flow is its family (the module's documentation): Manim's family
    methods edit it, with `reorder`, and on `.animate` each is a key pose. Named
    differences from Manim: `shuffle(seed=0)` is seeded, so every build gives one order;
    `sort`'s key runs once in Python on base values; and a read is the base layout's,
    whatever poses the timeline declares (the timed place is `item.live`'s).

    Each thing given to it is one item, a `VGroup` or a `Group` too: its members keep the
    places they have to one another, and the texts in it their lines. `Flex(*group)` gives the
    members one by one, each with a gap and a slot of its own. A layout goes in another as it
    is, not inside a group.

    An item is animated as any object is (`item.animate.scale(1.2)`, `Indicate(item)`), about
    its own centre, and is shown before the others by `scene.play(P.Add(item))`. The other items keep their slots: give the room it needs in `gap`, or in
    a pose played with it (`self.animate.layout(gap=...)`).

    A named limit, CSS's own: a text stretched (`align="stretch"`) in a wrapping column
    keeps the height of the lines it was measured on at the column's width when another
    item of its flex line is wider than the column, which leaves a gap below it; give it
    a `width`, or an alignment other than stretch.

    Stricter than before V8 for today's keywords: `wrap` is a bool (no truthy value), and a
    length (`gap`, `padding`) is one number or expression, never `FROM_CURRENT`."""

    def __init__(self, *children: Mobject, direction: str = "row", wrap: bool = False, align: str = "start",
                 justify: str = "start", gap=0.0, padding=0.0, width=None, height=None, key: str | None = None):
        members = _members.container_members("FlexContainer", dict(
            direction=direction, wrap=wrap, align=align, justify=justify, gap=gap, padding=padding, width=width,
            height=height), "Flex(...)", key or "flex")
        super().__init__(_CoreFlex(key=key).set_layout(**members), *children)  # refused before it owns anything


def _named_columns(areas) -> int:
    """How many columns the rows of `areas` name."""
    if not isinstance(areas, (list, tuple)) or not areas or not isinstance(areas[0], str):
        raise TypeError("Grid(...): say how many columns it has: `columns=2`, the columns themselves, "
                        "`columns=(5, \"1fr\")`, or its areas by name, `areas=[\"math plot\"]`, one string per row")
    counts = [len(row.split()) if isinstance(row, str) else None for row in areas]
    if len(set(counts)) > 1:
        raise ValueError(f"Grid(...): areas={list(areas)!r}: every row names every column, a name across several of "
                         "them once for each and \".\" where none is, as [\"title title\", \"math plot\"]")
    return counts[0]


class Grid(_Container):
    """Items in cells, laid out at build (CSS grid): `columns=` and `rows=` a count or the
    tracks (`"auto"`, a length, `"1fr"`, `"min"`, `"max"`), `column_gap`, `row_gap`,
    `areas` (one string per row, CSS's grid-template-areas), `padding`, `align` and
    `justify` (the items in their cells), and its own `width` and `height`. `columns` left
    out is as many as the rows of `areas` name. A bare count of columns or rows is of auto
    tracks, as large as what they hold; in a page that holds nothing when an `area` of it is
    asked for, they share its stated width or height equally. `within=` an area is a page inside
    that area, of its size and in its place. An item is placed by `layout(item, area=...)` or by its lines (`column`, `row`, spans). Its flow
    and the named differences from Manim are `Flex`'s.

    Stricter than before V8 for today's keywords: `columns` and `rows` are a whole number
    or the tracks as a list or tuple (`2.0` and `"2"` are refused), and a length
    (`column_gap`, `row_gap`) is one number or expression, never `FROM_CURRENT`."""

    def __init__(self, *children: Mobject, columns=None, rows=0, column_gap=0.0, row_gap=0.0, width=None, height=None,
                 padding=None, areas=None, align=None, justify=None, within: Area | None = None, key: str | None = None):
        if within is not None:
            if not isinstance(within, Area):
                raise TypeError(f"Grid(within={within!r}): an area, as `page.area(\"plot\")` or `P.Area(x0, y0, x1, y1)`")
            if children:
                raise ValueError("Grid(..., within=area) is a page to divide the area by, and holds nothing when it is made: "
                                 "things laid out in the area are placed there, `area.place(P.Grid(a, b, columns=2))`")
            if (width, height) != (None, None):
                raise ValueError("Grid(within=area) is as large as the area: leave out `width` and `height`")
            width, height = within.width, within.height
        if columns is None:
            columns = _named_columns(areas)
        given = dict(columns=columns, rows=rows, column_gap=column_gap, row_gap=row_gap, width=width, height=height,
                     padding=padding, areas=areas)
        given.update({k: v for k, v in (("align", align), ("justify", justify)) if v is not None})
        members = _members.container_members("GridContainer", given, "Grid(...)", key or "grid")
        super().__init__(_CoreGrid(columns=0, key=key).set_layout(**members), *children)
        self._within = within
        if within is not None:
            self.node.translation = ((within.x0 + within.x1) / 2, (within.y0 + within.y1) / 2, 0.)

    def area(self, name: str, *, type_scale: float | None = None) -> Area:
        """The rectangle of one of its `areas`, to place content in (`Area.place`) or to give
        axes (`within=`), before anything is in the grid or in the scene. It is where the
        grid stands now, so move the grid first. Its columns and rows are lengths, `fr`
        shares of a stated `width` and `height`, or a count of equal shares.

        `type_scale` sets how large type is in the area, of the size its author gave it;
        left out, it is what the area it is `within` has stated, or the first text or equation placed
        there settles it. Asking again for a name
        gives the same area while the grid stands where it did."""
        return page_area(self, name, type_scale)



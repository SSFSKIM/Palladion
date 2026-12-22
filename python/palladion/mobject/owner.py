"""Owners: a node whose children are its members' nodes (C3 AD2; Z4).

An owner is what the engine must treat as a unit: a layout container and its items,
an in-world plane and its content, and (with V2's glyph nodes) a typeset node and its
glyphs. The owner's node is a core group; its members' nodes are that group's
children, so `scene.add(owner)` brings them with it and an id under it is scoped to
it (FD5). The members' nodes follow the members (`membership.py`): a collection
given as a member stays one, live, as in Manim, and its nodes are settled again
whenever the owner's members change, at every `scene.add` and at the hand-over.

A **rigid** owner is placed by its node's transform: a base edit composes onto it, as
for a typeset node, and the members, drawn in its coordinates, follow. Reads map its
members' points through that transform. A layout container's members are placed at
build (AD11), so its extent is read from the finished container (V8).

A **grouping** owner (`rigid=False`) keeps its node's transform at the identity and
passes every edit to its members, as a Manim `VGroup` does: the axes and their
number lines, whose node only scopes their identities.

Whatever an owner is, its members are read and edited in scene coordinates through one
method, `_member_groups(member, groups)`: every read of a member (and of the owner's
own extent) maps the member's groups through it, and an edit's about-point comes back
through the affine map it defines (`membership.scene_affine`).
"""

from __future__ import annotations

import numpy as np

from palladion.core import Node

from .frame import add, authored, frame_of
from .handle import Mobject
from .membership import _PROBE, drawn_through, held, register_owner

_CONTAINERS = ("FlexContainer", "GridContainer")


class Owner(Mobject):
    RIGID = True
    # Manim's VGroup (Axes, a MathTex): placement reduces its members' anchors, and a view of
    # it reads its node's anchor box, as the engine's (a curved member's handles stay out).
    _BOUNDARY_ANCHORS = True
    # Set by an owner whose members stay where they were drawn as they come and go (a
    # Manim mobject's points are absolute): it converts them in `_members_moving`.
    KEEPS_MEMBERS_PLACED = False
    # Set by an owner whose node draws nothing and only says where what it holds stands: a
    # layout container, and the group it makes over an item of several nodes.
    LAYS_OUT = False

    def __init__(self, node: Node, *members: Mobject):
        super().__init__(node)
        register_owner(self)
        self.add(*members)

    def _member_groups(self, member: Mobject, groups: list) -> list:
        """Maps `groups`, point groups of `member` (a handle whose node this owner's node
        holds) in this owner's coordinates, to the coordinates this owner's node is drawn
        in: a list of `(array, offset)` as `_point_groups` gives, an offset's components
        `None` or expressions.

        The one place an owner says where its members are: every read of a member, of a
        collection of members and of this owner's own extent goes through it, and an
        edit's vectors and about-points are mapped back through the affine map it defines.
        A rigid owner maps through its node's transform; a grouping owner, whose node holds
        no transform, returns `groups` as they are. An owner whose members' places are not
        known in Python yet raises here, naming when they will be."""
        return frame_of(self).map_groups(groups) if self.RIGID else groups

    def _member_read(self, member: Mobject) -> None:
        """Called before any read of `member` (a handle whose node this owner's node holds)
        evaluates its own geometry, owner by owner up the chain; not for a vector edit (a
        shift). An owner whose members cannot be read yet raises here, so the refusal
        comes before a member asks for what it cannot have (a typeset member's ink)."""

    def _members_moving(self, entering: list, leaving: list):
        """Called by a settlement that changes which nodes this owner's node holds
        directly, however it came (this owner's members, a collection among them, or an
        owner above), after the settlement is validated and before any link changes, so
        `to_scene`, `owner_of` and `_member_groups` read the tree as it was. `entering` is
        `(handle, from_owner)` and `leaving` `(handle, to_owner)`, the other owner None
        for the scene's root, detached, or not yet placed; a reorder alone does not call
        it. Owners are asked outermost first.

        It may edit the moving handles' own geometry (not `follow` or `settle`) and returns
        None or an undo; raising aborts the settlement, undoing the hooks already run, and
        nothing changes. For an owner that `KEEPS_MEMBERS_PLACED`, a node moving between
        two such owners is converted once, by the owner it leaves, into the coordinates of
        the owner it goes to; the owner it enters converts only one coming from an owner
        that does not keep its members placed."""
        return None

    def _member_linear(self, member: Mobject) -> np.ndarray:
        """The linear part of `_member_groups` for `member`, read through it: what a
        vector (a shift) needs."""
        (a, _), = self._member_groups(member, [(_PROBE.copy(), (None, None, None))])
        return (a[1:] - a[0]).T

    # A change of the members settles this owner and those above it (`Mobject._members_changed`):
    # the node's children are the members' nodes, in paint order, whichever of `add`,
    # `insert`, `add_to_back`, an assignment or a reorder made it, and a node is detached
    # only when no member stands for it.
    def _owns_members(self) -> bool:
        return True

    def _carries(self) -> bool:
        return self.RIGID

    def _geometry_children(self) -> list:
        """What a base edit reaches through its own geometry: nothing for a rigid owner
        (its node's transform carries its members), else its members, walked as Manim
        walks a VGroup's family (`_geo_skip` leaves out what an inner rigid owner draws)."""
        return [] if self.RIGID else self._submobjects

    def _geo_skip(self, skip: frozenset) -> frozenset:
        """A walk of a grouping owner's family leaves out each handle whose node a rigid
        owner below it holds (by `membership.drawn_through`, the rule that places the
        nodes): that owner reads and moves it, through its transform."""
        return skip if self.RIGID else skip | drawn_through(self)

    def _drawn_groups(self, anchors: bool, placed: bool = False) -> list:
        """The point groups of what this owner's node holds, each mapped through
        `_member_groups`: in the coordinates this owner is drawn in. `placed`: as
        placement reads take them, a member that gives a box (`_base_box`) by its box."""
        out = []
        for h in held(self):
            if not (h._owns_members() and not h.RIGID) and not (h._reads_own(anchors) if placed else h._carries()):
                continue
            out.extend(self._read_member(h, anchors, placed))
        return out

    def _read_member(self, member: Mobject, anchors: bool, placed: bool = False) -> list:
        """The guarded read of a member's geometry this owner draws: `_member_read` first,
        then its point groups (a grouping owner's, what it draws; `placed`, as placement
        reads take them), through `_member_groups`."""
        from .typeset import refuse_bent_read

        refuse_bent_read(member)
        self._member_read(member)
        if member._owns_members() and not member.RIGID:
            groups = member._drawn_groups(anchors, placed)
            if placed and member._base_box("anchor" if anchors else "points") is not None:
                groups = Mobject._placed_local_groups(member, anchors) + groups  # its own box, and what it draws
        else:
            groups = member._placed_local_groups(anchors) if placed else member._point_groups(anchors)
        return self._member_groups(member, groups)

    def _point_groups(self, anchors: bool) -> list:
        return self._drawn_groups(anchors) if self.RIGID else []

    def _placed_local_groups(self, anchors: bool) -> list:
        if self._base_box("anchor" if anchors else "points") is not None:
            return super()._placed_local_groups(anchors)
        return self._drawn_groups(anchors, placed=True) if self.RIGID else []

    def _gives_boxes(self) -> bool:
        """Its own box, or one a member it draws gives (through grouping owners)."""
        return super()._gives_boxes() or any(h._gives_boxes() for h in held(self))

    def _has_own_points(self) -> bool:
        return self.RIGID and any(h._carriers() for h in held(self))


class LayoutOwner(Owner):
    """A layout container: its items are placed at build, each in a slot the layout
    translates it to."""

    LAYS_OUT = True

    def _member_groups(self, member: Mobject, groups: list) -> list:
        raise TypeError(f"{member!r} is an item of a layout container, which places it at build: read where it is "
                        f"from the finished container (V8's layout measurement)")

    def _member_read(self, member: Mobject) -> None:
        """Called before any read of `member` (a handle whose node this owner's node holds)
        evaluates its own geometry, owner by owner up the chain; not for a vector edit (a
        shift). An owner whose members cannot be read yet raises here, so the refusal
        comes before a member asks for what it cannot have (a typeset member's ink)."""

    def _member_linear(self, member: Mobject) -> np.ndarray:
        """A slot is a translation: a vector maps through the container's node alone."""
        return frame_of(self).M

    def _has_own_points(self) -> bool:
        return bool(self._submobjects)


def note_place(handle, v) -> None:
    """Records that `v` of where `handle` stands was given to it as a place (an area's, the
    place of the item it copies, one beside another object: `Placement._put`), not written by
    its author as a move. A path needs no record: a container boxes its points wherever they are."""
    from .typeset import Typeset

    if isinstance(handle, Typeset) or (handle._owns_members() and handle.RIGID):
        old = handle.__dict__.get("_place_given", (0.0, 0.0, 0.0))
        handle._place_given = tuple(add(a, b) for a, b in zip(old, v, strict=True))


def take_place_off(handle):
    """Takes off the place `note_place` recorded, for a container that is about to say where
    `handle` stands: what is left is its author's own offset. Returns the undo, or None."""
    v = handle.__dict__.pop("_place_given", None)
    if v is None:
        return None
    from .typeset import Typeset

    node, typeset = handle.node, isinstance(handle, Typeset)
    t, centring = authored(node, "translation"), handle._correction_now() if typeset else None

    def put(translation) -> None:
        node.translation = translation
        if centring is not None:
            handle._correction = (centring, handle._mark())

    def undo() -> None:
        if lines is not None:
            lines()
        put(t)
        handle._place_given = v

    put(tuple(add(a, -b) for a, b in zip(t, v, strict=True)))
    lines = handle._join_container() if typeset else None
    return undo


__all__ = ["Owner", "LayoutOwner"]

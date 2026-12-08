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
"""

from __future__ import annotations

from palladion.core import Node

from .frame import frame_of
from .handle import Mobject
from .membership import drawn_through, held, settle

_CONTAINERS = ("FlexContainer", "GridContainer")


class Owner(Mobject):
    RIGID = True

    def __init__(self, node: Node, *members: Mobject):
        super().__init__(node)
        self.add(*members)

    def _members_changed(self) -> None:
        """The node's children are the members' nodes, in paint order (`membership.settle`):
        a member added by any of `add`, `insert`, `add_to_back`, an assignment or a
        reorder is attached, and a node is detached only when no member stands for it."""
        settle([self], what=type(self).__name__)

    def _owns_members(self) -> bool:
        return True

    def _carries(self) -> bool:
        return self.RIGID

    def _geometry_children(self) -> list:
        """What a base edit reaches through its own geometry: nothing for a rigid owner
        (its node's transform carries its members), else its members, walked as Manim
        walks a VGroup's family (`_geo_skip` leaves out what an inner rigid owner draws)."""
        return [] if self.RIGID else self.submobjects

    def _geo_skip(self, skip: frozenset) -> frozenset:
        """A walk of a grouping owner's family leaves out each handle whose node a rigid
        owner below it holds (by `membership.drawn_through`, the rule that places the
        nodes): that owner reads and moves it, through its transform."""
        return skip if self.RIGID else skip | drawn_through(self)

    def _held_groups(self, anchors: bool) -> list:
        """The point groups of what this owner's node holds, in its own coordinates."""
        out = []
        for h in held(self):
            if h._owns_members() and not h.RIGID:
                out.extend(h._held_groups(anchors))
            elif h._carries():
                out.extend(h._point_groups(anchors))
        return out

    def _point_groups(self, anchors: bool) -> list:
        if not self.RIGID:
            return []
        return frame_of(self).map_groups(self._held_groups(anchors))

    def _has_own_points(self) -> bool:
        return self.RIGID and any(h._carriers() for h in held(self))


class LayoutOwner(Owner):
    """A layout container: its items are placed at build."""

    def _point_groups(self, anchors: bool) -> list:
        raise TypeError(f"{type(self).__name__}: a container's extent is solved at build; read it from the finished "
                        "container (V8's layout measurement)")

    def _has_own_points(self) -> bool:
        return bool(self.submobjects)


__all__ = ["Owner", "LayoutOwner"]

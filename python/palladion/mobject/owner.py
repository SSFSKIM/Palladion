"""Owners: a node whose children are its members' nodes (C3 AD2; Z4).

An owner is what the engine must treat as a unit: a layout container and its items,
an in-world plane and its content, and (with V2's glyph nodes) a typeset node and its
glyphs. The owner's node is a core group; its members' nodes are that group's
children, so `scene.add(owner)` brings them with it and an id under it is scoped to
it (FD5). The members' nodes follow the members (`handle.expand`): a collection
given as a member stays one, live, as in Manim, and its nodes are attached again
whenever the owner's members change and at the hand-over.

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
from .handle import Mobject, expand, set_children

_CONTAINERS = ("FlexContainer", "GridContainer")


class Owner(Mobject):
    RIGID = True

    def __init__(self, node: Node, *members: Mobject):
        super().__init__(node)
        self.add(*members)

    def _members_changed(self) -> None:
        """The node's children are the members' nodes (`expand`), in paint order: a member
        added by any of `add`, `insert`, `add_to_back`, an assignment or a reorder is
        attached, and a node is detached only when no member stands for it any more."""
        set_children(self.node, expand(self._submobjects, self.node, type(self).__name__))

    def _hand_over(self) -> None:
        self._members_changed()  # a collection among the members may have changed since

    def _owns_members(self) -> bool:
        return True

    def _carries(self) -> bool:
        return self.RIGID

    def _geometry_children(self) -> list:
        return [] if self.RIGID else self.submobjects

    def _point_groups(self, anchors: bool) -> list:
        if not self.RIGID:
            return []
        groups = [g for m in self.submobjects for c in m._carriers() for g in c._point_groups(anchors)]
        return frame_of(self).map_groups(groups)

    def _has_own_points(self) -> bool:
        return self.RIGID and any(m._carriers() for m in self.submobjects)


class LayoutOwner(Owner):
    """A layout container: its items are placed at build."""

    def _point_groups(self, anchors: bool) -> list:
        raise TypeError(f"{type(self).__name__}: a container's extent is solved at build; read it from the finished "
                        "container (V8's layout measurement)")

    def _has_own_points(self) -> bool:
        return bool(self.submobjects)


__all__ = ["Owner", "LayoutOwner"]

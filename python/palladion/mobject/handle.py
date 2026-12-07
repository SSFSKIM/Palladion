"""The handle: a Python object standing for nodes of the scene (C3 AD2, contract Z4).

A handle holds its core node as `handle.node`, made when the handle is constructed,
and stands for that node for the whole scene. Manim's names live on the handle and
the core's on the node, so neither shadows the other: `mob.scale(2)` is Manim's
method, `mob.node.scale` the core's property. A collection (`Group`, `VGroup`) has no
node (`node` is `None`): it is an ordered set of handles that owns nothing.

**Family.** Every handle has Manim's family: `submobjects`, the handles it was given
with `add`, and recursively theirs. As in Manim (`Mobject.get_family`), the family is
live: a handle added to a group that is itself a member is in the outer family from
then on. Family is a matter of handles; the nodes of a family stay where they are, so
one node may be in several groups. An **owner** (`owner.py`) is the exception the
engine needs: its node is a core group whose children are its members' nodes.

**One expansion rule** (`expand`) says which nodes a list of handles puts under a
holder (an owner's node, or the scene's root): their families' nodes in Manim's
paint order (`extract_mobject_family_members`: family by family, a node reached
twice at its last place), less the nodes that come with an owner among them or
already under the holder. A node another owner holds, whose owner is not among them,
is refused at the author's line. Owners apply it on every change of their members and
at the hand-over; the scene applies it on every `add` and at the hand-over, so a
member added to a handle after `scene.add` is drawn, and one removed is not.

Placement and reads are `placement.py`, style `style.py`; each kind of handle supplies
four primitives (Z4):

- `_point_groups(anchors)`: its own points in scene coordinates, as a list of
  `(array, offset)`: a constant n×3 array plus a translation whose components are
  `None` or expressions. `anchors=True` gives the points Manim's placement reduces
  (a path's anchors), `False` every point (widths, heights).
- `_shift_own(v)` and `_affine_own(func, L, about)`: a base edit of its own geometry,
  `func` being Manim's function of the points and `L` its constant linear part.
- `_geometry_children()`: the members a base edit reaches through their own geometry
  (an owner whose node's transform carries its members has none).
"""

from __future__ import annotations

import random

import numpy as np

from palladion.core import Node

from . import manim_math as mm
from .placement import Placement
from .style import StyleMixin


class Mobject(Placement, StyleMixin):
    """A handle standing for one node; `Mobject(node)` wraps a core node.

    A wrapped node's geometry is the build's: Python edits its transform (a shift
    moves its translation) and cannot read its extent.
    """

    _BOUNDARY_ANCHORS = False  # Manim's Mobject: get_points_defining_boundary is every point
    _VECTOR = False  # a VMobject in Manim's sense: a VGroup may hold it
    _VECTOR_MEMBERS = False  # a VGroup: its submobjects are VMobjects

    def __init__(self, node: Node | None):
        if not isinstance(node, Node):
            raise TypeError(f"a handle stands for a core node, not {type(node).__name__}")
        self.node = node
        self._init_family()

    def _init_family(self) -> None:
        self._submobjects: list[Mobject] = []
        self._style_init()

    @property
    def key(self) -> str | None:
        return None if self.node is None else self.node.key

    def __repr__(self) -> str:
        k = f" key={self.key!r}" if self.key is not None else ""
        return f"<{type(self).__name__}{k}>"

    # -- the four primitives (Z4) ------------------------------------------------------
    def _point_groups(self, anchors: bool) -> list:
        raise TypeError(f"{type(self).__name__} wraps a {self.node.type_name} node whose extent is the build's: "
                        "Python cannot read it")

    def _has_own_points(self) -> bool:
        if type(self)._point_groups is Mobject._point_groups:  # a wrapped node has geometry, the build's
            return True
        return super()._has_own_points()

    def _carries(self) -> bool:
        """Whether a base edit of the family reaches this handle's own geometry."""
        return self.node is not None

    def _shift_own(self, v) -> None:
        self._frame_edit(np.identity(3), None, v)

    def _affine_own(self, func, L, about) -> None:
        self._frame_edit(L, about, None)

    def _geometry_children(self) -> list:
        return self.submobjects

    # A wrapped node: its transform holds the edits.
    def _frame_edit(self, L, about, v) -> None:
        from .frame import frame_of

        frame_of(self).edit(L, about, v)

    # -- family ------------------------------------------------------------------------
    @property
    def submobjects(self) -> list:
        return self._submobjects

    @submobjects.setter
    def submobjects(self, value) -> None:
        value = list(value)
        self._assert_valid_submobjects(value)
        self._set_members(value)

    def _set_members(self, members: list) -> None:
        """Every change of membership or order comes here: an owner's node follows it,
        and a change the owner refuses leaves the members as they were."""
        old, self._submobjects = self._submobjects, members
        try:
            self._members_changed()
        except BaseException:
            self._submobjects = old
            raise

    def _members_changed(self) -> None:
        """What follows a change of the members (an owner re-attaches its members' nodes)."""

    def _assert_valid_submobjects(self, mobjects) -> None:
        for i, m in enumerate(mobjects):
            if not isinstance(m, Mobject) or (self._VECTOR_MEMBERS and not m._VECTOR):
                if isinstance(m, Node):
                    raise TypeError(f"{type(self).__name__} takes handles, not core nodes: wrap it as Mobject(node)")
                need = "VMobject" if self._VECTOR_MEMBERS else "Mobject"
                hint = " You can try adding this value into a Group instead." if isinstance(m, Mobject) else ""
                raise TypeError(f"Only values of type {need} can be added as submobjects of {type(self).__name__}, "
                                f"but the value {m!r} (at index {i}) is of type {type(m).__name__}.{hint}")
            if m is self:
                raise ValueError(f"Cannot add {type(self).__name__} as a submobject of itself (at index {i}).")

    def add(self, *mobjects) -> Mobject:
        self._assert_valid_submobjects(mobjects)
        self._set_members(mm.list_update(self._submobjects, mm.remove_list_redundancies(list(mobjects))))
        return self

    def insert(self, index: int, mobject) -> None:
        self._assert_valid_submobjects([mobject])
        members = list(self._submobjects)
        members.insert(index, mobject)
        self._set_members(members)

    def add_to_back(self, *mobjects) -> Mobject:
        self._assert_valid_submobjects(mobjects)
        self._set_members(list(dict.fromkeys(mobjects)) + _without(self._submobjects, mobjects))
        return self

    def remove(self, *mobjects) -> Mobject:
        self._set_members(_without(self._submobjects, mobjects))
        return self

    def split(self) -> list:
        return ([self] if self._has_own_points() else []) + list(self._submobjects)

    def __getitem__(self, value):
        parts = self.split()
        if isinstance(value, slice):
            return self.get_group_class()(*parts[value])
        return parts[value]

    def __iter__(self):
        return iter(self.split())

    def __len__(self) -> int:
        return len(self.split())

    def get_group_class(self):
        from .collection import Group

        return Group

    def get_family(self, recurse: bool = True) -> list:
        return mm.remove_list_redundancies([self] + [m for s in self._submobjects for m in s.get_family()])

    def family_members_with_points(self) -> list:
        return [m for m in self.get_family() if m._has_own_points()]

    def sort(self, point_to_num_func=lambda p: p[0], submob_func=None) -> Mobject:
        if submob_func is None:
            from .values import constant

            def submob_func(m):
                return constant(point_to_num_func(m.get_center()), "sort")
        self._set_members(sorted(self._submobjects, key=submob_func))
        return self

    def shuffle(self, recursive: bool = False) -> None:
        if recursive:
            for s in self._submobjects:
                s.shuffle(recursive=True)
        members = list(self._submobjects)
        random.shuffle(members)
        self._set_members(members)

    def invert(self, recursive: bool = False) -> None:
        if recursive:
            for s in self._submobjects:
                s.invert(recursive=True)
        self._set_members(self._submobjects[::-1])

    def arrange_submobjects(self, *args, **kwargs) -> Mobject:
        return self.arrange(*args, **kwargs)

    def sort_submobjects(self, *args, **kwargs) -> Mobject:
        return self.sort(*args, **kwargs)

    def shuffle_submobjects(self, *args, **kwargs) -> None:
        return self.shuffle(*args, **kwargs)

    def family_nodes(self) -> list[Node]:
        """The nodes this handle stands for, in Manim's paint order: its family's,
        a node reached twice at its last place (an owner's members come with its node)."""
        return family_nodes([self], type(self).__name__)

    def _owns_members(self) -> bool:
        """An owner's members' nodes are its node's children: they come with it."""
        return False

    def _hand_over(self) -> None:
        """Settles, before the scene is compiled, what this handle left until needed."""

    # -- copy ----------------------------------------------------------------------------
    def copy(self) -> Mobject:
        """A new handle, and a new node with the same values, for this one and each of its
        family; identities are new (a copy is unkeyed) and the family's sharing is kept."""
        from .copying import copy_handle

        return copy_handle(self, {})

    def deepcopy(self) -> Mobject:
        return self.copy()

    def __deepcopy__(self, memo):
        from .copying import copy_handle

        return copy_handle(self, memo)


def _without(members: list, mobjects) -> list:
    """Manim's `remove`: the first occurrence of each of `mobjects` taken out."""
    members = list(members)
    for m in mobjects:
        if any(s is m for s in members):
            members.remove(m)
    return members


def _walk(m: Mobject, out: list) -> None:
    if m.node is not None:
        out.append(m.node)
    if not m._owns_members():
        for s in m._submobjects:
            _walk(s, out)


def family_nodes(mobjects, what: str) -> list[Node]:
    """The nodes `mobjects` stand for, in Manim's paint order: each one's family in
    turn (an owner's members come with its node), a node reached twice at its last
    place, as `extract_mobject_family_members` orders them. A TypeError at the author's
    line names that `what` takes handles."""
    out: list[Node] = []
    for m in mobjects:
        if not isinstance(m, Mobject):
            if isinstance(m, Node):
                raise TypeError(f"{what} takes handles, not core nodes: wrap it as Mobject(node)")
            raise TypeError(f"{what}: {type(m).__name__} is not a mobject")
        _walk(m, out)
    seen: set[int] = set()
    kept = []
    for n in reversed(out):
        if id(n) not in seen:
            seen.add(id(n))
            kept.append(n)
    return kept[::-1]


def _label(n: Node) -> str:
    return n.type_name if n.key is None else f"{n.type_name} {n.key!r}"


def _is_root(n: Node) -> bool:
    return n.parent is None and n.type_name == "Scene"


def expand(mobjects, holder: Node, what: str) -> list[Node]:
    """The nodes `mobjects` put directly under `holder` (an owner's node or the scene's
    root), in paint order: their families' nodes, less each node that comes with an
    owner among them or already under `holder`. A node held by an owner that is
    neither is refused, naming that owner."""
    nodes = family_nodes(mobjects, what)
    ids = {id(n) for n in nodes}
    out = []
    for n in nodes:
        if n.parent is None or n.parent is holder:
            out.append(n)
            continue
        a = n.parent
        while a is not None and a is not holder and id(a) not in ids:
            a = a.parent
        if a is None and _is_root(n.parent):
            if _is_root(holder):
                raise ValueError(f"{what}: {_label(n)} is on another scene")
            raise ValueError(f"{what}: {_label(n)} is on a scene already (scene.add): give it to the "
                             f"{holder.type_name} before adding the {holder.type_name} to the scene")
        if a is None:
            raise ValueError(f"{what}: {_label(n)} is a member of {_label(n.parent)}, which is not added with it: "
                             f"add the {n.parent.type_name} instead, or remove the member from it first")
    return out


def set_children(holder: Node, nodes: list[Node], managed=None) -> None:
    """Makes `nodes` the children of `holder` that `managed` (a set of node ids, or all
    of them) covers, in that order after the others; detaches the rest of those."""
    keep = set(map(id, nodes))
    for c in holder.children:
        if (managed is None or id(c) in managed) and id(c) not in keep:
            c.parent = None
    for n in nodes:
        a = holder
        while a is not None:
            if a is n:
                raise ValueError(f"adding {_label(n)} under {_label(holder)} would make a cycle")
            a = a.parent
    others = [c for c in holder.children if id(c) not in keep and managed is not None and id(c) not in managed]
    for n in nodes:
        n.parent = holder
    holder.children[:] = others + list(nodes)


__all__ = ["Mobject", "family_nodes", "expand", "set_children"]

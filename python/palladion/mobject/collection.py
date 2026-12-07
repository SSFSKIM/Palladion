"""Collections: `Group` and `VGroup` (C3 AD2, the `group` family).

A collection is an ordered set of handles that owns nothing: it has no node, a handle
may be in several, and what it is told its members do, with Manim's arithmetic (one box
over the family, one about-point for all). Ported from `manim/mobject/mobject.py`
(`Group`) and `manim/mobject/types/vectorized_mobject.py` (`VGroup`) of Manim CE 0.20.1
(MIT: the licences of 3Blue1Brown and of the Manim Community developers,
MANIM-LICENSE.txt and MANIM-LICENSE.community.txt beside this file). As in Manim, a
`VGroup` places by the anchors of its family and a `Group` by every point (AD4), and a
`VGroup` holds only what Manim calls a `VMobject` (paths, typeset text, other
`VGroup`s). Like Manim's, a `VGroup` has the operations a `VMobject` applies to its
family (`vector.py`): `scale(..., scale_stroke=True)`, `make_smooth`, ...
Changed from Manim's code: a collection has no node and no points of its own, and every
change of its members goes through `membership.py`.
"""

from __future__ import annotations

from collections.abc import Iterable

from .handle import Mobject
from .vector import VectorFamily


class Group(Mobject):
    def __init__(self, *mobjects):
        self.node = None
        self._init_family()
        self.add(*mobjects)

    def _carries(self) -> bool:
        return False

    def _point_groups(self, anchors: bool) -> list:
        return []

    def __repr__(self) -> str:
        return f"{type(self).__name__}({', '.join(repr(m) for m in self.submobjects)})"


class VGroup(VectorFamily, Group):
    _BOUNDARY_ANCHORS = True
    _VECTOR = True
    _VECTOR_MEMBERS = True

    def __init__(self, *vmobjects):
        super().__init__(*vmobjects)

    def add(self, *vmobjects) -> VGroup:
        flat = []
        for v in vmobjects:
            if isinstance(v, Iterable) and not isinstance(v, Mobject):
                flat.extend(v)
            else:
                flat.append(v)
        return super().add(*flat)

    def get_group_class(self):
        return VGroup

    def __add__(self, vmobject) -> VGroup:
        return VGroup(*self.submobjects, vmobject)

    def __iadd__(self, vmobject) -> VGroup:
        return self.add(vmobject)

    def __sub__(self, vmobject) -> VGroup:
        out = VGroup(*self.submobjects)
        out.remove(vmobject)
        return out

    def __isub__(self, vmobject) -> VGroup:
        return self.remove(vmobject)

    def __setitem__(self, key: int, value) -> None:
        self._assert_valid_submobjects(value if isinstance(value, (list, tuple)) else (value,))
        members = list(self._submobjects)
        members[key] = value
        self._set_members(members)


__all__ = ["Group", "VGroup"]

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

`VDict` and `CurvesAsSubmobjects` are ported from the same file. Changed: `VDict` is a
`VGroup` (Manim's is a `VMobject` with no points of its own, which places as one), and
its `show_keys` labels need `Tex` (V6).
"""

from __future__ import annotations

from collections.abc import Hashable, Iterable, Mapping

from palladion.expr import call_site

from .handle import Mobject
from .in_frame import goes_with
from .making_order import SEQ
from .vector import VectorFamily
from .vmobject import VMobject


class Group(Mobject):
    def __init__(self, *mobjects):
        self.node = None
        self._made_at = call_site()  # the line that made it, which a message names it by (a group has no node)
        self._made_turn = next(SEQ)  # and when: a member given to it is a name by then (`timeline.members`)
        self._init_family()
        if mobjects:
            self.add(*mobjects)

    def _carries(self) -> bool:
        return self.node is not None  # the frame of one that is bent (`bending.py`): it goes where the members are taken

    def _shaped(self) -> bool:
        return False

    def _point_groups(self, anchors: bool) -> list:
        return []

    def __repr__(self) -> str:
        return f"{type(self).__name__}({', '.join(repr(m) for m in self._submobjects)})"

    @property
    def clear(self):
        """What the solids in it are as clear ones (`P.Clear`), or None: `lamp.made_of("glass").set(clear="glass")` says it of all of them.
        Of drawings, how much of a lamp's light goes through them."""
        from palladion.three_d.clear import clear_of_parts, holds_solids

        return clear_of_parts(self) if holds_solids(self) else super().clear

    @clear.setter
    def clear(self, value) -> None:
        from palladion.three_d.clear import holds_solids, set_clear_of_parts

        if holds_solids(self) or isinstance(value, str) or value is None:
            set_clear_of_parts(self, value)
        else:
            super(Group, type(self)).clear.fset(self, value)


class VGroup(VectorFamily, Group):
    """Objects moved, sized, coloured and shown as one: `VGroup(a, b).arrange(P.DOWN)`, `group[0]`.

    It holds paths, text and equations; a layout goes beside them in a `Group`. What it is told its
    members do, so each is still an object of its own, and may be in several groups. Given to a
    `Flex` or a `Grid` it is one item, arranged as it is; `Flex(*group)` gives its members."""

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
        return VGroup(*self._submobjects, vmobject)

    def __iadd__(self, vmobject) -> VGroup:
        return self.add(vmobject)

    def __sub__(self, vmobject) -> VGroup:
        out = VGroup(*self._submobjects)
        out.remove(vmobject)
        return out

    def __isub__(self, vmobject) -> VGroup:
        return self.remove(vmobject)

    def __setitem__(self, key: int, value) -> None:
        self._assert_valid_submobjects(value if isinstance(value, (list, tuple)) else (value,))
        members = list(self._submobjects)
        members[key] = value
        self._set_members(members)


def projection(original, children):
    # A projection, not a newly authored group: do not register as a parent of
    # an original, which would change membership.follow on the next export.
    group = VGroup() if original._VECTOR else Group()
    group._submobjects = list(children)
    kind = vars(original).get("_projected", type(original))
    if hasattr(kind, "_correspond"):  # what a morph asks of its class (`morph.family`)
        group._projected = kind
    return group


class VDict(VGroup):
    """A collection whose members are reached by key: `d["a"]`, `d["a"] = m`, `"a" in d`,
    `d.add({...})` and `d.remove("a")`, as Manim's."""

    def __init__(self, mapping_or_iterable: Mapping[Hashable, VMobject] | Iterable = {}, show_keys: bool = False):
        super().__init__()
        self.show_keys = show_keys
        self.submob_dict: dict = {}
        self.add(mapping_or_iterable)

    def __repr__(self) -> str:
        return f"{self.__class__.__name__}({self.submob_dict!r})"

    def add(self, mapping_or_iterable) -> VDict:
        for key, value in dict(mapping_or_iterable).items():
            self.add_key_value_pair(key, value)
        return self

    def remove(self, key: Hashable) -> VDict:
        if key not in self.submob_dict:
            raise KeyError(f"The given key '{key!s}' is not present in the VDict")
        super().remove(self.submob_dict[key])
        del self.submob_dict[key]
        return self

    def __getitem__(self, key: Hashable):
        return self.submob_dict[key]

    def __setitem__(self, key: Hashable, value) -> None:
        old = self.submob_dict.get(key)
        self.add([(key, value)])
        if old is not None and old is not value:  # after it: a layout moves what is left when a member goes
            super().remove(old)

    def __delitem__(self, key: Hashable) -> None:
        del self.submob_dict[key]  # Manim's: the member stays in the family

    def __contains__(self, key: Hashable) -> bool:
        return key in self.submob_dict

    def get_all_submobjects(self):
        return self.submob_dict.values()

    def add_key_value_pair(self, key: Hashable, value) -> None:
        self._assert_valid_submobjects([value])
        if self.show_keys:
            import palladion

            if not hasattr(palladion, "Tex"):
                raise NotImplementedError("VDict(show_keys=True) labels its keys with Tex, which is not in the "
                                          "package yet (V6)")
            value.add(palladion.Tex(str(key)).next_to(value, (-1.0, 0.0, 0.0)))
        self.submob_dict[key] = value
        super().add(value)


class CurvesAsSubmobjects(VGroup):
    """A path's curves as members: one path per cubic curve, in the path's style."""

    def __init__(self, vmobject: VMobject):
        super().__init__()
        for tup in vmobject.get_cubic_bezier_tuples():
            part = VMobject(expression_points=vmobject._expression_path)  # the source's node class (AD6)
            part._set_points(tup)
            part.match_style(vmobject)
            self.add(part)
        goes_with(self, vmobject)

    def point_from_proportion(self, alpha: float):
        """The point at proportion `alpha` of the parts' total arc length."""
        if alpha < 0 or alpha > 1:
            raise ValueError(f"Alpha {alpha} not between 0 and 1.")
        if len(self._submobjects) == 0:
            raise Exception("Cannot call CurvesAsSubmobjects.point_from_proportion for a CurvesAsSubmobject with no "
                            "submobjects")
        parts = tuple(p for p in self._submobjects if len(p.points) > 0)
        if not parts:
            raise Exception("Cannot call CurvesAsSubmobjects.point_from_proportion for a CurvesAsSubmobject whose "
                            "submobjects have no points")
        if alpha == 1:
            return parts[-1].points[-1]
        lengths = tuple(p.get_arc_length() for p in parts)
        target, current = alpha * sum(lengths), 0
        for part, length in zip(parts, lengths, strict=True):
            if current + length >= target:
                return part.point_from_proportion((target - current) / length)
            current += length


__all__ = ["Group", "VGroup", "VDict", "CurvesAsSubmobjects"]

"""Glyphs and selections of an equation (C3 AD2, AD9, AD10; V6).

**A glyph** (`TexGlyph`) is a handle for one typeset item of its equation, whose node
is a core `Glyph` keyed by the item's source range and ordinal (AD9), a child of the
equation's node. The item's ink box is the typesetter's, in the equation's
coordinates; the glyph's own node transform composes about the item's placed origin,
as the evaluator draws it (`glyph_nodes.h`: world = equation · T(origin) · local ·
outline). The equation is its owner (Z4): its own groups and edits are in the
equation's coordinates, and like every handle it reads and takes base edits in scene
coordinates through the owners above it, as Manim's glyphs live in the scene: a part
placed next to something, braced or moved is where the author sees it. Its points are
its ink box's corners, so a read that reduces them refuses, with the kernel's test and
message (`refuse_turned`, naming the equation), when the box is turned to the scene off a
quarter turn: the same refusal an equation gives before its glyphs are declared. A rule
(a fraction bar, an overline) answers: its ink box is its outline.

**A selection** (`TexSelection`) is a collection of an equation's glyphs: a part
(string argument i), the glyphs a TeX substring holds, or the glyphs under a syntax
node. It is lazy: it says which items it takes, and its members are resolved at the
first need of them (any read, edit, iteration or family walk, at the latest the
scene's hand-over), from the structure the provider gives at that point. It never
holds a glyph index, so an edit of the equation's source does not shift what it
means.
"""

from __future__ import annotations

import numpy as np

from palladion.core import Glyph
from palladion.core.properties import P
from palladion.expr import call_site
from palladion.mobject.collection import VGroup
from palladion.mobject.frame import frame_of
from palladion.mobject.handle import Mobject, is_taken, settling, take_with
from palladion.mobject.typeset import refuse_turned
from palladion.mobject.values import fold
from palladion.mobject.vector import VectorFamily

from .structure import Item

# What a glyph takes from its equation when declared: the paint and the z-index.
_PAINT = (P.FillColor, P.FillOpacity, P.StrokeColor, P.StrokeOpacity, P.StrokeWidth, P.ZIndex)


class TexGlyph(VectorFamily, Mobject):
    """One typeset item of an equation, as a node (AD9). `index` is the item's index
    in the structure (the typesetter's order, not the order it is handed out in)."""

    _BOUNDARY_ANCHORS = True
    _VECTOR = True

    def __init__(self, equation, index: int, item: Item, key: tuple[int, int, int]):
        super().__init__(Glyph(item.source, key[2]))
        self._equation = equation
        self.index = index
        self.item = item
        node = equation.node
        for pid in _PAINT:
            if pid in node._props:
                self.node._props[pid] = node._props[pid]
        self._z_index = equation._z_index
        self.sheen_direction = np.array(equation.sheen_direction)
        self._background = dict(equation._background)
        # The source it was typeset from (a number's set_value replaces it): one string,
        # shared by every glyph of the declaration, cut only when the glyph is named.
        self._typeset_from = node.source

    def __repr__(self) -> str:
        r = self.item.source
        text = repr(self._typeset_from.encode()[r[0]:r[1]].decode()) if r else "(no source)"
        return f"<TexGlyph {self.index} {text} of {type(self._equation).__name__}>"

    def _hand_over(self) -> None:
        """A glyph its equation no longer has (replaced by a number's `set_value`) is never
        handed over: its node would stand under an owner that is not its equation."""
        super()._hand_over()
        eq, glyphs = self._equation, self._equation._glyphs
        if glyphs is None or not 0 <= self.index < len(glyphs) or glyphs[self.index] is not self:
            raise ValueError(f"{self!r} was replaced when its {type(eq).__name__}'s value was set (set_value): "
                             "take a part or glyph from the number after setting its value")

    def _em(self) -> float:
        return self._equation.node.style.font_size

    def _local_groups(self) -> list:
        """Its ink box's corners in the equation's coordinates, its own transform applied."""
        em, it = self._em(), self.item
        x0, y0, x1, y1 = (v * em for v in it.ink)
        o = np.array([it.origin[0] * em, it.origin[1] * em, 0.0])
        corners = np.array([[x0, y0, 0.0], [x1, y0, 0.0], [x1, y1, 0.0], [x0, y1, 0.0]]) - o
        out = []
        for a, off in frame_of(self).map_groups([(corners, (None, None, None))]):
            out.append((a + o, off))
        return out

    # -- the four primitives (Z4) -------------------------------------------------------
    # Its owner is its equation (Z4): its groups and edits are in the equation's
    # coordinates, which the kernel maps to and from the scene's.
    def _point_groups(self, anchors: bool) -> list:
        """Its ink box's corners: refused, as the whole equation's are, when the box is
        turned to the scene off a quarter turn (the corners stick out past the outline)."""
        if self.item.ink is None:
            return []
        eq = self._equation
        if not self.item.rule:  # a rule's ink box is its outline: its turned corners are its extent
            refuse_turned(self, frame_of(self).M, lambda: f"{type(eq).__name__} {eq.node.source!r}")
        return self._local_groups()

    def _has_own_points(self) -> bool:
        return self.item.ink is not None

    def get_num_points(self) -> int:
        return 4 if self.item.ink is not None else 0

    def _shift_own(self, v) -> None:
        frame_of(self).edit(np.identity(3), None, v)

    def _affine_own(self, func, L, about) -> None:
        if L is None:
            raise TypeError("TexGlyph: a map that is not linear bends the glyph's outline: a warp does (C3 AD8)")
        em, o = self._em(), self.item.origin
        about_x = [fold(about[0] - o[0] * em), fold(about[1] - o[1] * em), about[2]]
        frame_of(self).edit(np.asarray(L, dtype=float), about_x, None)

    def _geometry_children(self) -> list:
        return []

    def _assert_valid_submobjects(self, mobjects) -> None:
        super()._assert_valid_submobjects(mobjects)
        if mobjects:
            raise TypeError(f"{self!r} holds nothing: a glyph and other mobjects are one collection as "
                            f"VGroup(part, mobject), and a mobject drawn with the equation is added to the equation "
                            f"itself")


class TexSelection(VGroup):
    """A collection of an equation's glyphs, resolved at the first need of its members.

    `find(equation)` gives the item indices it takes once the equation has its
    structure. A part carries Manim's `tex_string`.

    **Its own paint** is a record of its own, as a Manim part's is (a group with no
    points, made after the constructor painted the glyphs): it starts as the
    equation's record for its selections (`SingleStringMathTex._selection_paint`: an
    empty group's paint, then whatever was set on the whole equation since) and hears
    every later paint set on the whole equation, whether or not its glyphs are declared
    (`SingleStringMathTex._paint_selections`). Reading it never resolves the members.

    **When the equation's source changes** (a number's `set_value`), a selection made by
    a query (`requery`: TeX, a term) selects again in the new source, and holds nothing
    where the new source has no match; one that cannot (a part of the old value) raises
    naming the change. Neither applies what it took from the old source."""

    def __init__(self, equation, find, *, tex_string: str | None = None, what: str = "", requery=None):
        self.node = None
        self.__dict__["_lazy"] = False
        self._init_family()
        record = equation._selection_paint
        self._style, self._background = dict(record._style), dict(record._background)
        equation._register(self)
        self._equation = equation
        self._find = find
        self._requery = requery
        self._revision = equation._revision
        self._made_of = equation._describe()
        self.tex_string = tex_string
        self._what = what or repr(tex_string)
        self._site = call_site()
        self.__dict__["_lazy"] = True
        take_with(equation, self)  # a selection of a taken equation is the timeline's too

    @property
    def _submobjects(self) -> list:
        eq = self._equation
        if self.__dict__.get("_revision", eq._revision) != eq._revision:
            if self._requery is None:
                raise ValueError(f"{self._what} of {type(eq).__name__} was taken when it showed {self._made_of}, and "
                                 f"was replaced when its value was set (set_value; it shows {eq._describe()} now): "
                                 "take a part or glyph from the number after setting its value")
            self._find, self._revision = self._requery(eq), eq._revision
            self.__dict__["_lazy"] = True
        if self.__dict__.get("_lazy"):
            # Declaring the equation's glyphs walks its parts, this one among them: the
            # walk resolves it in a nested call, and this call then stores the same members.
            with settling():  # resolving declares; it edits nothing the author drew
                members = self._equation._select(self)
            self.__dict__["_members"], self.__dict__["_lazy"] = members, False
            # One loaded beside its equation and held outside it comes back lazy and
            # unregistered: it is the equation's selection from here, and the timeline's if
            # the equation is.
            self._equation._register(self)
            take_with(self._equation, self)
            take_with(self, *members)  # taken while lazy: its glyphs are taken with it
            self._sync_members_view()  # a list taken from `submobjects` holds them too
        return self.__dict__["_members"]

    def _taken_with(self) -> list:
        """Resolved, its members. Unresolved, its query is evaluated here only when the
        timeline took it on its own and its equation's glyphs exist (no provider is
        asked): it then passes its mark to the glyphs it selects, and when they do not
        exist yet the equation's declaration passes it. Taken with its equation it passes
        nothing, since every glyph of the equation is taken; and one that is not taken
        answers nothing, so a view of the equation never evaluates a selection that was
        never used (it may name what the equation does not hold)."""
        if not self.__dict__.get("_lazy"):
            return list(self._submobjects)
        if not is_taken(self) or is_taken(self._equation) or self._equation._glyphs is None:
            return []
        return list(self._submobjects)

    def _resolve_for_view(self) -> None:
        """A view of a selection copies its members: they are resolved first, on the
        real selection, so the view never resolves against the real equation."""
        self._submobjects

    @property
    def submobjects(self) -> list:
        """The kernel's bound list, read after the members: after a change of the
        equation's source it holds what the selection selects now (or the read raises).
        One copied or loaded beside its equation, already resolved, becomes the equation's
        selection here, so the list it hands out follows a later change of the source."""
        self._submobjects
        # Only the selection itself: a view of it (`.animate`, `.live`) reads its members
        # through the kernel's descriptor, not this class's, and is no selection of the equation.
        if type(self)._submobjects is TexSelection._submobjects:
            self._equation._register(self)
        return super().submobjects

    @submobjects.setter
    def submobjects(self, value) -> None:
        VGroup.submobjects.fset(self, value)

    @_submobjects.setter
    def _submobjects(self, members) -> None:
        self.__dict__["_lazy"] = False
        self.__dict__["_members"] = members

    def _assert_valid_submobjects(self, mobjects) -> None:
        super()._assert_valid_submobjects(mobjects)
        for m in mobjects:
            if not (isinstance(m, TexGlyph) and m._equation is self._equation):
                raise TypeError(f"{self!r} holds only glyphs of its equation, not {m!r}: a part's glyphs and other "
                                f"mobjects are one collection as VGroup(part, mobject), and a mobject drawn with the "
                                f"equation is added to the equation itself")

    def _replaced(self) -> bool:
        """Whether it is a part of a value its number no longer shows: it selects nothing
        and cannot select again, so it is no longer one of the equation's selections."""
        return self._requery is None and self.__dict__.get("_revision", self._equation._revision) != self._equation._revision

    @property
    def resolved(self) -> bool:
        """Whether its members are taken in the equation's source as it is now."""
        return not self.__dict__.get("_lazy") and self.__dict__.get("_revision") == self._equation._revision

    def get_tex_string(self) -> str | None:
        return self.tex_string

    def __repr__(self) -> str:
        return f"TexSelection({self._what} of {type(self._equation).__name__})"


__all__ = ["TexGlyph", "TexSelection"]

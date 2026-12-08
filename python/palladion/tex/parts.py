"""Glyphs and selections of an equation (C3 AD2, AD9, AD10; V6).

**A glyph** (`TexGlyph`) is a handle for one typeset item of its equation, whose node
is a core `Glyph` keyed by the item's source range and ordinal (AD9), a child of the
equation's node. The item's ink box is the typesetter's, in the equation's
coordinates; the glyph's own node transform composes about the item's placed origin,
as the evaluator draws it (`glyph_nodes.h`: world = equation · T(origin) · local ·
outline). Unlike other members of a rigid owner, a glyph reads and takes base edits
in the equation's parent's coordinates, as Manim's glyphs live in the scene: a part
placed next to something, braced or moved is where the author sees it.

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
from palladion.mobject.frame import affine_vector, frame_of
from palladion.mobject.handle import Mobject
from palladion.mobject.values import fold
from palladion.mobject.vector import VectorFamily

from .structure import Item

# What a glyph takes from its equation when declared: the paint and the z-index.
_PAINT = (P.FillColor, P.FillOpacity, P.StrokeColor, P.StrokeOpacity, P.StrokeWidth, P.ZIndex)


def _to_local(frame, v):
    """`M⁻¹ v`: a vector of the equation's parent space in the equation's coordinates."""
    return affine_vector(np.linalg.inv(frame.M), list(v), [0.0, 0.0, 0.0])


class TexGlyph(VectorFamily, Mobject):
    """One typeset item of an equation, as a node (AD9)."""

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

    def __repr__(self) -> str:
        r = self.item.source
        text = repr(self._equation.node.source.encode()[r[0]:r[1]].decode()) if r else "(no source)"
        return f"<TexGlyph {self.index} {text} of {type(self._equation).__name__}>"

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
    def _point_groups(self, anchors: bool) -> list:
        if self.item.ink is None:
            return []
        return self._equation._typeset_frame(reading=True).map_groups(self._local_groups())

    def _has_own_points(self) -> bool:
        return self.item.ink is not None

    def get_num_points(self) -> int:
        return 4 if self.item.ink is not None else 0

    def _shift_own(self, v) -> None:
        E = self._equation._typeset_frame()
        frame_of(self).edit(np.identity(3), None, _to_local(E, v))

    def _affine_own(self, func, L, about) -> None:
        if L is None:
            raise TypeError("TexGlyph: a map that is not linear bends the glyph's outline: a warp does (C3 AD8)")
        E = self._equation._typeset_frame()
        Minv = np.linalg.inv(E.M)
        L_local = Minv @ np.asarray(L, dtype=float) @ E.M
        about_local = _to_local(E, [fold(about[i] - E.t[i]) for i in range(3)])
        em, o = self._em(), self.item.origin
        about_x = [fold(about_local[0] - o[0] * em), fold(about_local[1] - o[1] * em), about_local[2]]
        frame_of(self).edit(L_local, about_x, None)

    def _geometry_children(self) -> list:
        return []


class TexSelection(VGroup):
    """A collection of an equation's glyphs, resolved at the first need of its members.

    `find(equation)` gives the item indices it takes once the equation has its
    structure. A part carries Manim's `tex_string`.

    **Its own paint** is a record of its own, as a Manim part's is (a group with no
    points, made after the constructor painted the glyphs): an empty group's paint, then
    every paint set on the whole equation since its constructor, whether or not its
    glyphs are declared. The equation logs those paints (`_paint_log`) and the record
    applies what it has not yet applied whenever it is read or set, so a selection made
    later, or copied with its equation, hears its own equation's paints, and the
    equation keeps no reference to its selections. Reading it never resolves the
    members.

    **When the equation's source changes** (a number's `set_value`), a selection made by
    a query (`requery`: TeX, a term) selects again in the new source, and holds nothing
    where the new source has no match; one that cannot (a part of the old value) raises
    naming the change. Neither applies what it took from the old source."""

    def __init__(self, equation, find, *, tex_string: str | None = None, what: str = "", requery=None):
        self.node = None
        self.__dict__["_lazy"] = False
        self.__dict__["_applied"] = 0
        self._init_family()
        self._equation = equation
        self._find = find
        self._requery = requery
        self._revision = equation._revision
        self._made_of = equation._describe()
        self.tex_string = tex_string
        self._what = what or repr(tex_string)
        self._site = call_site()
        self.__dict__["_lazy"] = True

    # -- its own paint: the equation's logged paints, applied when read or set ---------------
    @property
    def _style(self) -> dict:
        self._catch_up()
        return self.__dict__["_style_record"]

    @_style.setter
    def _style(self, value) -> None:
        self.__dict__["_style_record"] = value

    @property
    def _background(self) -> dict:
        self._catch_up()
        return self.__dict__["_background_record"]

    @_background.setter
    def _background(self, value) -> None:
        self.__dict__["_background_record"] = value

    def _catch_up(self) -> None:
        eq = self.__dict__.get("_equation")
        if eq is None:
            return
        log = eq._paint_log
        while self.__dict__["_applied"] < len(log):
            method, args = log[self.__dict__["_applied"]]
            self.__dict__["_applied"] += 1
            getattr(self, method)(*args, family=False)

    @property
    def _submobjects(self) -> list:
        eq = self._equation
        if self.__dict__.get("_revision", eq._revision) != eq._revision:
            if self._requery is None:
                raise ValueError(f"{self._what} of {type(eq).__name__} was taken when it showed {self._made_of}; it "
                                 f"shows {eq._describe()} now: take it again from the new value")
            self._find, self._revision = self._requery(eq), eq._revision
            self.__dict__["_lazy"] = True
        if self.__dict__.get("_lazy"):
            # Declaring the equation's glyphs walks its parts, this one among them: the
            # walk resolves it in a nested call, and this call then stores the same members.
            members = self._equation._select(self)
            self.__dict__["_members"], self.__dict__["_lazy"] = members, False
        return self.__dict__["_members"]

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

    @property
    def resolved(self) -> bool:
        """Whether its members are taken in the equation's source as it is now."""
        return not self.__dict__.get("_lazy") and self.__dict__.get("_revision") == self._equation._revision

    def get_tex_string(self) -> str | None:
        return self.tex_string

    def __repr__(self) -> str:
        return f"TexSelection({self._what} of {type(self._equation).__name__})"


__all__ = ["TexGlyph", "TexSelection"]

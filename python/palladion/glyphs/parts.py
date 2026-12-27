"""The glyphs and selections of a typeset (C3 AD2, AD9, AD10; V6): an equation's or a text's.

**A glyph** (`TypesetGlyph`) is a handle for one typeset item of its typeset (an
equation, `palladion.tex.TexGlyph`, or a text, `palladion.text.TextGlyph`), whose node
is a core `Glyph` keyed by the item's source range and ordinal (AD9), a child of the
typeset's node. The item's ink box is the typesetter's, in the typeset's coordinates;
the glyph's own node transform composes about the item's placed origin, as the
evaluator draws it (`glyph_nodes.h`: world = typeset · T(origin) · local · outline).
The typeset is its owner (Z4): its own groups and edits are in the typeset's
coordinates, and like every handle it reads and takes base edits in scene coordinates
through the owners above it, as Manim's glyphs live in the scene: a glyph placed next to
something, braced or moved is where the author sees it. Its points are its ink box's
corners, so a read that reduces them refuses, with the kernel's test and message
(`refuse_turned`, naming the typeset), when the box is turned to the scene off a quarter
turn: the same refusal a typeset gives before its glyphs are declared. A rule (a
fraction bar, an overline) answers: its ink box is its outline.

**A selection** (`GlyphSelection`; an equation's is `palladion.tex.TexSelection`) is a
collection of a typeset's glyphs: an equation's part (string argument i), the glyphs a
TeX substring holds, or the glyphs under a syntax node; a text's letters (`Text.chars`).
It is lazy: it says which items it takes, and its members are resolved at the first need
of them (any read, edit, iteration or family walk, at the latest the scene's hand-over),
from the structure the provider gives at that point. It never holds a glyph index, so an
edit of the source does not shift what it means.

The attribute naming a glyph's or a selection's typeset is `_equation` for either kind
(the name other code reads).
"""

from __future__ import annotations

import numpy as np

from palladion.core import Glyph
from palladion.core.properties import P
from palladion.expr import call_site
from palladion.mobject.collection import VGroup
from palladion.mobject.frame import frame_of
from palladion.mobject.handle import Mobject, is_taken, is_view, settling, take_with
from palladion.mobject.membership import scene_linear
from palladion.mobject.typeset import refuse_turned
from palladion.mobject.values import fold
from palladion.mobject.vector import VectorFamily

from .structure import Item
from palladion.timeline.animation import Change


class Ref:
    """A weak reference that a copy shares and a pickle drops (it restores dead), so a
    handle can name another without keeping it alive or carrying it across a pickle."""

    __slots__ = ("_ref", "__weakref__")

    def __init__(self, obj=None):
        import weakref

        self._ref = None if obj is None else weakref.ref(obj)

    def __call__(self):
        return None if self._ref is None else self._ref()

    def __reduce__(self):
        return (Ref, ())


def copy_ran(handle) -> bool:
    """Whether `handle`'s own copy hook has run for it (a copy is marked as its hook runs;
    the mark a copy inherits names the handle it was copied from, so it does not count)."""
    return handle.__dict__.get("_copy_ran", Ref())() is handle

# What a glyph takes from its typeset when declared: the paint and the z-index.
_PAINT = (P.FillColor, P.FillOpacity, P.StrokeColor, P.StrokeOpacity, P.StrokeWidth, P.ZIndex)
# The same properties by name, as a node's stated properties give them.
_PAINT_NAMES = ("fill_color", "fill_opacity", "stroke_color", "stroke_opacity", "stroke_width", "z_index")


class TypesetGlyph(VectorFamily, Mobject):
    """One typeset item of a typeset, as a node (AD9). `index` is the item's index
    in the structure (the typesetter's order, not the order it is handed out in)."""

    _BOUNDARY_ANCHORS = True
    _VECTOR = True

    def __init__(self, equation, index: int, item: Item, key: tuple[int, int, int]):
        super().__init__(Glyph(item.source, key[2], trim_mode=equation._glyph_trim_mode))
        self._equation = equation
        self.index = index
        self.item = item
        node = equation.node
        stated = node.stated_properties()
        own = self.node.stated_properties()
        own.update({name: stated[name] for name in _PAINT_NAMES if name in stated})
        self.node.replace_stated_properties(own)
        self._z_index = equation._z_index
        self.sheen_direction = np.array(equation.sheen_direction)
        self._background = equation._glyph_background()
        # The source it was typeset from (a number's set_value replaces it): one string,
        # shared by every glyph of the declaration, cut only when the glyph is named.
        self._typeset_from = node.source

    def __repr__(self) -> str:
        r = self.item.source
        text = repr(self._typeset_from.encode()[r[0]:r[1]].decode()) if r else "(no source)"
        return f"<{type(self).__name__} {self.index} {text} of {type(self._equation).__name__}>"

    def _hand_over(self) -> None:
        """A glyph its equation no longer has (replaced by a number's `set_value`) is never
        handed over: its node would stand under an owner that is not its equation."""
        super()._hand_over()
        eq, glyphs = self._equation, self._equation._glyphs
        if glyphs is None or not 0 <= self.index < len(glyphs) or glyphs[self.index] is not self:
            raise ValueError(f"{self!r} was replaced when its {type(eq).__name__}'s value was set (set_value): "
                             "take a part or glyph from the number after setting its value")

    def _copied(self) -> None:
        super()._copied()
        self.__dict__["_copy_ran"] = Ref(self)  # its typeset's copy hook tells who the copy began with

    def _copy_companions(self) -> list:
        """Its typeset, which a copy of it copies with it: placed where it is drawn."""
        return [self._equation]

    def _em(self) -> float:
        return self._equation.node.style.font_size

    def _set_at(self) -> tuple:
        """Where its typeset sets it, in that one's coordinates: its node is moved, turned and sized from there."""
        em, (x, y) = self._em(), self.item.origin
        return x * em, y * em, 0.0

    def _local_groups(self, frame=None) -> list:
        """Its ink box's corners in the equation's coordinates, its own transform (`frame`,
        where the caller has read it) applied."""
        em, it = self._em(), self.item
        x0, y0, x1, y1 = (v * em for v in it.ink)
        o = np.array([it.origin[0] * em, it.origin[1] * em, 0.0])
        corners = np.array([[x0, y0, 0.0], [x1, y0, 0.0], [x1, y1, 0.0], [x0, y1, 0.0]]) - o
        out = []
        for a, off in (frame or frame_of(self)).map_groups([(corners, (None, None, None))]):
            out.append((a + o, off))
        return out

    # -- the four primitives (Z4) -------------------------------------------------------
    # Its owner is its equation (Z4): its groups and edits are in the equation's
    # coordinates, which the kernel maps to and from the scene's.
    def _point_groups(self, anchors: bool) -> list:
        """A read of this glyph's own geometry (its typeset's whole read takes `_ink_groups`)."""
        return self._ink_groups(anchors)

    def _ink_groups(self, anchors: bool, above: list | None = None) -> list:
        """Its ink box's corners: refused, as the whole equation's are, when the box is
        turned to the scene off a quarter turn (the corners stick out past the outline).
        `above`: a list that a read of all the glyphs gives to each, to hold the `scene_linear` they share."""
        if self.item.ink is None:
            return []
        eq, frame = self._equation, frame_of(self)
        if not self.item.rule:  # a rule's ink box is its outline: its turned corners are its extent
            above = [] if above is None else above
            if not above:
                above.append(scene_linear(self))
            refuse_turned(self, frame.M, lambda: f"{type(eq).__name__} {eq.node.source!r}", above[0])
        return self._local_groups(frame)

    def _has_own_points(self) -> bool:
        return self.item.ink is not None

    def _drawn_keys(self, memo: dict | None = None) -> list:
        """`glyphs.typeset.drawn_keys` of it: its typeset's key for its item, when it has ink."""
        return [self._equation._glyph_key(self.index)] if self.item.ink is not None else []

    def get_num_points(self) -> int:
        return 4 if self.item.ink is not None else 0

    def _reveal(self, start, end) -> list:
        """A glyph shows a part of itself by its node's visible range (`Mobject._reveal`):
        the trim of its chosen outline in the declared metric. A glyph with no ink is no drawn member
        (`_has_own_points`), as Manim's has no points, so a reveal never asks it."""
        ends = (("trim_start", start), ("trim_end", end))
        return [Change(self.node, prop, lambda p, cur, f=f: (f(p),)) for prop, f in ends if f is not None]

    def _shift_own(self, v) -> None:
        frame_of(self).edit(None, None, v)

    def _affine_own(self, func, L, about) -> None:
        if L is None:
            raise TypeError(f"{type(self).__name__}: a map that is not linear bends the glyph's outline: a warp does "
                            "(C3 AD8)")
        em, o = self._em(), self.item.origin
        about_x = [fold(about[0] - o[0] * em), fold(about[1] - o[1] * em), about[2]]
        frame_of(self).edit(L, about_x, None)

    def _geometry_children(self) -> list:
        return []

    def _assert_valid_submobjects(self, mobjects) -> None:
        super()._assert_valid_submobjects(mobjects)
        if mobjects:
            noun = self._equation._NOUN
            raise TypeError(f"{self!r} holds nothing: a glyph and other mobjects are one collection as "
                            f"VGroup(part, mobject), and a mobject drawn with the {noun} is added to the {noun} "
                            f"itself")


class GlyphSelection(VGroup):
    """A collection of a typeset's glyphs, resolved at the first need of its members.

    `find(typeset)` gives the item indices it takes once the typeset has its
    structure.

    **Its own paint** is a record of its own, as a Manim part's is (a group with no
    points, made after the constructor painted the glyphs): it starts as the
    equation's record for its selections (`GlyphTypeset._selection_paint`: an
    empty group's paint, then whatever was set on the whole equation since) and hears
    every later paint set on the whole equation, whether or not its glyphs are declared
    (`GlyphTypeset._paint_selections`). Reading it never resolves the members.

    **When the equation's source changes** (a number's `set_value`), a selection made by
    a query (`requery`: TeX, a term) selects again in the new source, and holds nothing
    where the new source has no match; one that cannot (a part of the old value) raises
    naming the change. Neither applies what it took from the old source."""

    def __init__(self, equation, find, *, what: str = "", requery=None):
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
        self._what = what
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

    def _copied(self) -> None:
        super()._copied()
        self.__dict__["_copy_ran"] = Ref(self)  # its typeset's copy hook tells who the copy began with

    def _copy_companions(self) -> list:
        """Its typeset, which a copy of it copies with it: placed where it is drawn."""
        return [self._equation]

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

    def _drawn_count(self) -> int:
        """How many members with points a walk of it has once resolved (its glyphs with
        ink), declaring nothing."""
        return len(self._drawn_keys())

    def _drawn_keys(self, memo: dict | None = None) -> list:
        """`glyphs.typeset.drawn_keys` of it: an unresolved selection of an undeclared
        typeset gives the items with ink its query takes in the provider's structure
        (asked once in one count's `memo`)."""
        from .typeset import drawn_keys

        memo = {} if memo is None else memo
        eq = self._equation
        eq._check_source()
        lazy = self.__dict__.get("_lazy") or self.__dict__.get("_revision", eq._revision) != eq._revision
        if not lazy or eq._glyphs is not None:
            return drawn_keys(self._submobjects, memo)
        find = self._find
        if self.__dict__.get("_revision", eq._revision) != eq._revision:
            if self._requery is None:
                self._submobjects  # refused, naming the change of value
            find = self._requery(eq)
        items = eq._found(find, memo)
        structure = eq._counted_structure(memo)
        return [eq._glyph_key(i) for i in items if structure.items[i].ink is not None]

    @property
    def submobjects(self) -> list:
        """The kernel's bound list, read after the members: after a change of the
        equation's source it holds what the selection selects now (or the read raises).
        One copied or loaded beside its equation, already resolved, becomes the equation's
        selection here, so the list it hands out follows a later change of the source."""
        self._submobjects
        # Only the selection itself: a view of it (`.animate`, `.live`) is no selection of the equation.
        if not is_view(self):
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
            if not (isinstance(m, TypesetGlyph) and m._equation is self._equation):
                noun = self._equation._NOUN
                raise TypeError(f"{self!r} holds only glyphs of its {noun}, not {m!r}: a part's glyphs and other "
                                f"mobjects are one collection as VGroup(part, mobject), and a mobject drawn with the "
                                f"{noun} is added to the {noun} itself")

    def _replaced(self) -> bool:
        """Whether it is a part of a value its number no longer shows: it selects nothing
        and cannot select again, so it is no longer one of the equation's selections."""
        return self._requery is None and self.__dict__.get("_revision", self._equation._revision) != self._equation._revision

    @property
    def resolved(self) -> bool:
        """Whether its members are taken in the equation's source as it is now."""
        return not self.__dict__.get("_lazy") and self.__dict__.get("_revision") == self._equation._revision

    def __repr__(self) -> str:
        return f"{type(self).__name__}({self._what} of {type(self._equation).__name__})"


__all__ = ["TypesetGlyph", "GlyphSelection"]

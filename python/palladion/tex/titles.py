"""`Title` and `BulletedList` (C3 V6; K3 2b), ported from `manim/mobject/text/tex_mobject.py`
of Manim CE 0.20.1 (MIT, licence in MANIM-LICENSE.txt beside this file).

A title is a `Tex` moved to the top edge with Manim's underline, a line drawn in the
title's frame (`mathtex.py`, a mobject added to an equation). A bulleted list is a `Tex`
paragraph of its items, each followed by `\\\\`, set with `tex_environment=None`; its
members are its items (`BulletedItem`), each its bullet first and then its part's glyphs,
arranged down the left edge with Manim's arithmetic.

**The bullet is its own equation**, as Manim 0.20.1 makes one per part (`dot =
MathTex("\\cdot")`, then `part.add_to_back(dot)`): a `MathTex(r"\\cdot")` at Manim's
default size times `dot_scale_factor`, white, opaque and with no stroke whatever the
list's own size and paint, `SMALL_BUFF` left of its item's first glyph. Its glyph's key is
in its own source and its own result holds it, so no key of the paragraph moves or is
shared. `lst[i][0]` is the dot, and indexing, `Write` and `fade_all_but` walk it first.
"""

from __future__ import annotations

from palladion.mobject.collection import VGroup
from palladion.mobject.vmobject import VMobject
from palladion.theme.constants import DOWN, LEFT, MED_LARGE_BUFF, MED_SMALL_BUFF, RIGHT, SMALL_BUFF, UP
from palladion.theme.default import current_theme

from .mathtex import MathTex, Tex


class BulletedItem(VGroup):
    """One item of a `BulletedList`, Manim's `MathTexPart` with its dot added to the back: its
    bullet (a `MathTex` of its own) first, then the glyphs of its part of the list's
    paragraph (`part`, the list's selection of that argument), in TeX's order. It is a
    collection of its own type, distinct from a part (`TexSelection`, which holds only its
    equation's glyphs); like Manim's part it carries the item's `tex_string`."""

    def __init__(self, dot, part):
        self.tex_string = part.tex_string
        self.part = part
        self.dot = dot
        super().__init__(dot, *part.submobjects)

    def get_tex_string(self) -> str:
        return self.tex_string


class BulletedList(Tex):
    def __init__(self, *items: str, buff: float = MED_LARGE_BUFF, dot_scale_factor: float = 2,
                 tex_environment: str | None = None, **kwargs):
        self.buff = buff
        self.dot_scale_factor = dot_scale_factor
        super().__init__(*[s + "\\\\" for s in items], tex_environment=tex_environment, **kwargs)
        self._resolve_for_view()
        added = [m for m in self._submobjects if not self._is_own(m)]
        bullets = []
        for part in self._parts:
            # Manim's dot: made after the list is sized and transformed, at its own default size
            dot = MathTex("\\cdot").scale(self.dot_scale_factor)
            glyphs = part.submobjects
            if glyphs:
                dot.next_to(glyphs[0], LEFT, SMALL_BUFF)
            bullets.append(BulletedItem(dot, part))
        self.__dict__["_bullets"] = bullets
        self.submobjects = bullets + added
        self.arrange(DOWN, aligned_edge=LEFT, buff=self.buff)

    def _keeps_its_own(self, proposed: list) -> None:
        """Its own members are its items (each its dot and its part's glyphs) once made."""
        bullets = self.__dict__.get("_bullets")
        if bullets is None:
            return super()._keeps_its_own(proposed)
        gone = next((m for m in bullets if not any(p is m for p in proposed)), None)
        if gone is not None:
            raise ValueError(f"{self._typeset_label()}: its item {gone.tex_string!r} is its own, " + self._KEEP_ALL)

    def fade_all_but(self, index_or_string, opacity: float = 0.5) -> None:
        arg = index_or_string
        if isinstance(arg, str):
            # The part whose item holds the string: Manim 0.20.1's exact match of
            # `get_part_by_tex` never meets an item, which ends in its line break.
            part = next((p for p in self.submobjects if arg in (getattr(p, "tex_string", None) or "")), None)
            if part is None:
                raise Exception(f"Could not locate part by provided tex string '{arg}'.")
        elif isinstance(arg, int):
            part = self.submobjects[arg]
        else:
            raise TypeError(f"Expected int or string, got {arg}")
        for other_part in self.submobjects:
            if other_part is part:
                other_part.set_fill(opacity=1)
            else:
                other_part.set_fill(opacity=opacity)


class Title(Tex):
    def __init__(self, *text_parts: str, include_underline: bool = True, match_underline_width_to_text: bool = False,
                 underline_buff: float = MED_SMALL_BUFF, **kwargs):
        self.include_underline = include_underline
        self.match_underline_width_to_text = match_underline_width_to_text
        self.underline_buff = underline_buff
        super().__init__(*text_parts, **kwargs)
        self.to_edge(UP)
        if self.include_underline:
            underline = VMobject().set_points_as_corners([LEFT, RIGHT])  # Manim's Line(LEFT, RIGHT)
            underline.next_to(self, DOWN, buff=self.underline_buff)
            if self.match_underline_width_to_text:
                underline.match_width(self)
            else:
                underline.width = current_theme().frame_width - 2
            self.add(underline)
            self.underline = underline


__all__ = ["Title", "BulletedList", "BulletedItem"]

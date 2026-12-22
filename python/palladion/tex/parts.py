"""Glyphs and selections of an equation (C3 AD2, AD9, AD10; V6).

An equation's glyph (`TexGlyph`) and selection (`TexSelection`) are the typeset glyph
and the lazy selection of `palladion.glyphs.parts`, which states what they are; a
selection of an equation carries Manim's `tex_string`. They are their own classes, so a
dispatch on type tells an equation's glyphs and selections from a text's.
"""

from __future__ import annotations

from palladion.glyphs.parts import _PAINT, GlyphSelection, TypesetGlyph  # noqa: F401


class TexGlyph(TypesetGlyph):
    """One typeset item of an equation, as a node (AD9). `index` is the item's index
    in the structure (the typesetter's order, not the order it is handed out in)."""


class TexSelection(GlyphSelection):
    """A collection of an equation's glyphs, resolved at the first need of its members
    (`palladion.glyphs.parts.GlyphSelection`). `find(equation)` gives the item indices
    it takes once the equation has its structure. A part carries Manim's `tex_string`."""

    def __init__(self, equation, find, *, tex_string: str | None = None, what: str = "", requery=None):
        self.tex_string = tex_string
        super().__init__(equation, find, what=what or repr(tex_string), requery=requery)

    # Check public reads of cached members, not the kernel's private walk:
    # hand-over collects members before it binds their external pages.
    def split(self):
        self._equation._check_structure()
        return super().split()

    def get_family(self, recurse=True):
        self._equation._check_structure()
        return super().get_family(recurse)

    def _prepare_family_paint(self):
        self._equation._check_structure()
        self._resolve_for_view()

    @GlyphSelection.submobjects.getter
    def submobjects(self):
        self._equation._check_structure()
        return super().submobjects

    def get_tex_string(self) -> str | None:
        return self.tex_string


__all__ = ["TexGlyph", "TexSelection"]

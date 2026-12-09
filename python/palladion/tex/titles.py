"""`Title` and `BulletedList` (C3 V6), ported from `manim/mobject/text/tex_mobject.py` of
Manim CE 0.20.1 (MIT, licence in MANIM-LICENSE.txt beside this file).

A title is a `Tex` moved to the top edge with Manim's underline, a line drawn in the
title's frame (`mathtex.py`, a mobject added to an equation). A bulleted list is a
`Tex` whose parts are its items, each led by a bullet and arranged down the left
edge with Manim's arithmetic; the bullet is a `\\cdot` of the list's own source at the
size of Manim's (a `MathTex("\\cdot")` at the default font size, scaled by
`dot_scale_factor`, whatever the list's own size and transform), the first glyph of its
item's part, as Manim adds it to the back of the part, painted as Manim's independent
dot (white, opaque, no stroke) rather than in the list's colours.
"""

from __future__ import annotations

import numpy as np

from palladion.mobject.collection import VGroup
from palladion.mobject.frame import frame_of
from palladion.mobject.vmobject import VMobject
from palladion.theme.constants import (DEFAULT_FONT_SIZE, DOWN, LEFT, MED_LARGE_BUFF, MED_SMALL_BUFF, RIGHT, SMALL_BUFF,
                                       UP)
from palladion.theme.colors import WHITE
from palladion.theme.default import current_theme

from .mathtex import Tex

BULLET = r"{\cdot}"


class BulletedList(Tex):
    def __init__(self, *items: str, buff: float = MED_LARGE_BUFF, dot_scale_factor: float = 2,
                 tex_environment: str | None = None, **kwargs):
        self.buff = buff
        self.dot_scale_factor = dot_scale_factor
        super().__init__(*[s + "\\\\" for s in items], tex_environment=tex_environment, **kwargs)
        self._resolve_for_view()
        # Manim's dot is made after the list is sized and transformed, so it keeps its own
        # size: undo the list's font size and the scale its constructor applied.
        frame_scale = float(np.linalg.norm(frame_of(self).M[:, 1]))
        size = dot_scale_factor * DEFAULT_FONT_SIZE / self._font_size / frame_scale
        for i, part in enumerate(self._parts):
            span = self._source.inserted[i]
            dots = [g for g in part.submobjects if g.item.source is not None and span.holds(g.item.source)]
            rest = [g for g in part.submobjects if not any(g is d for d in dots)]
            if dots:
                bullet = VGroup(*dots).scale(size).set_fill(WHITE, opacity=1).set_stroke(width=0)
                if rest:
                    bullet.next_to(rest[0], LEFT, SMALL_BUFF)
        self.arrange(DOWN, aligned_edge=LEFT, buff=self.buff)

    def _prefixes(self, strings: list[str]):
        return [BULLET] * len(strings)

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


__all__ = ["Title", "BulletedList"]

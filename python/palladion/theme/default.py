"""The default theme: what Manim CE 0.20.1 gives a scene and a shape it is not told (C3 AD1, AD4, AD6).

A `Theme` is plain values. `DEFAULT_THEME` is Manim's at its default configuration:
a black background; a frame 8 units high at 16:9, its width computed as Manim's
`config` computes it (from 1920 by 1080 pixels); white paint with no fill and strokes
of width 4 (`w · 0.01` units, AD4); Cairo's stroke defaults as Manim leaves them
(miter joins limited at 10, butt caps, which every path the vocabulary builds states;
the core's own default limit is SVG's 4).

The current theme is one source, as Manim's `config` is: placement reads its frame
(`to_edge`, `to_corner`, `align_on_border`), a new path and a new collection take
its paint when not told theirs, and a `Scene` takes its frame (and, when not told
another, its background). A `Scene` given a frame other than the theme's is refused
at the author's line, so what is rendered is the frame placement reads. Set the
theme before building the objects it should reach. `MathTex` and `Text` take their
sizes and colours from their constructors (AD12).

`font` is the family a `Text` (Manim's text set through Pango: `Text`, and the
`MarkupText` and `Paragraph` that set text the same way) is set in when its own `font`
is empty. Manim's is whatever the machine's Pango resolves an unnamed family to; the
owner's videos were rendered where that is Noto Serif (Debian's fonts-noto-core), so
that is the default, and translated scenes set their text as the videos do. A scene or a
film that wants another face states it once, `set_theme(font="fonts/Recoleta.otf")` (what
`Text` takes: `fonts.py`), before its texts are built; a text given `font=` keeps its own. Equations
(`MathTex`, `Tex`) are not Pango's text: they keep the LaTeX faces whatever this is, `\text{}` included.
Numbers (`DecimalNumber`, `Integer`, an axis's) are an equation's too, unless `number_font` gives them a face.
"""

from __future__ import annotations

from dataclasses import dataclass, replace

from .colors import BLACK, WHITE, Color, color
from .fonts import Font, font_of


@dataclass(frozen=True)
class Theme:
    background: Color = BLACK
    frame_height: float = 8.0
    pixel_width: int = 1920
    pixel_height: int = 1080
    color: Color = WHITE
    fill_opacity: float = 0.0
    stroke_width: float = 4.0
    stroke_opacity: float = 1.0
    line_join: str = "miter"
    miter_limit: float = 10.0
    line_cap: str = "butt"
    font: str | Font = "Noto Serif"
    number_font: str | Font | None = None

    def __post_init__(self) -> None:
        for name in ("font", "number_font"):  # found and read here, so that what is wrong with it is said at this line
            if (given := getattr(self, name)) is not None and not (font := font_of(given)).is_linked:
                object.__setattr__(self, name, font)
        # An author's paint, checked and coerced as a style keyword is (`color()`): a number
        # tuple outside [0, 1] is refused here, not read back later as a computed colour.
        for name in ("background", "color"):
            object.__setattr__(self, name, color(getattr(self, name)))

    def filled(self, fill_color) -> float:
        """The fill opacity of a shape that is given none: one given a colour for its fill is filled."""
        return self.fill_opacity if fill_color is None else self.fill_opacity or 1.0

    @property
    def frame_width(self) -> float:
        return self.frame_height * self.pixel_width / self.pixel_height

    @property
    def frame_x_radius(self) -> float:
        return self.frame_width / 2

    @property
    def frame_y_radius(self) -> float:
        return self.frame_height / 2


DEFAULT_THEME = Theme()
_current = DEFAULT_THEME


def current_theme() -> Theme:
    return _current


def set_theme(theme: Theme | None = None, /, **changes) -> Theme:
    """Makes `theme` the one placement, new paths and collections, and new scenes read;
    returns the previous one. Objects already built keep what they took. Without a theme it
    is the current one with what is named changed:

        P.set_theme(font="fonts/Recoleta.otf", background="#101418")"""
    global _current
    from palladion.mobject.stepping import guard_score

    guard_score("set_theme")
    if theme is None and changes:
        theme = _current
    if not isinstance(theme, Theme):
        raise TypeError(f"set_theme takes a Theme, or what to change of the current one, font=\"sans-serif\", not "
                        f"{type(theme).__name__}")
    if changes:
        theme = replace(theme, **changes)
    previous, _current = _current, theme
    return previous


__all__ = ["Theme", "DEFAULT_THEME", "current_theme", "set_theme"]

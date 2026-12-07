"""The default theme: what Manim CE 0.20.1 gives a scene and a shape it is not told (C3 AD1, AD4, AD6).

A `Theme` is plain values. `DEFAULT_THEME` is Manim's at its default configuration:
a black background; a frame 8 units high at 16:9, its width computed as Manim's
`config` computes it (from 1920 by 1080 pixels); white paint with no fill and strokes
of width 4 (`w · 0.01` units, AD4); text at size 48; Cairo's stroke defaults as
Manim leaves them (miter joins limited at 10, butt caps; the stroke fields reach
the package with V1's schema). Placement reads the frame from `current_theme()`
(`to_edge`, `to_corner`), as Manim reads its `config`.
"""

from __future__ import annotations

from dataclasses import dataclass

from .colors import BLACK, WHITE, Color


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
    font_size: float = 48.0
    line_join: str = "miter"
    miter_limit: float = 10.0
    line_cap: str = "butt"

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


def set_theme(theme: Theme) -> Theme:
    """Makes `theme` the one placement and new shapes read; returns the previous one."""
    global _current
    if not isinstance(theme, Theme):
        raise TypeError(f"set_theme takes a Theme, not {type(theme).__name__}")
    previous, _current = _current, theme
    return previous


__all__ = ["Theme", "DEFAULT_THEME", "current_theme", "set_theme"]

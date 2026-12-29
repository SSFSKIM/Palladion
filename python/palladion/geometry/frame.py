"""Rectangles of the screen's proportions (C3 V4; AD4).

Ported from `manim/mobject/frame.py` of Manim CE 0.20.1 (MIT; licences in this
directory, NOTICE.md). `FullScreenRectangle` takes the current theme's frame height,
where Manim reads its `config`.
"""

from __future__ import annotations

from palladion.theme.default import current_theme

from ._params import classified
from .polygram import Rectangle


class ScreenRectangle(Rectangle):
    @classified(expression=("aspect_ratio", "height"))
    def __init__(self, aspect_ratio: float = 16.0 / 9.0, height: float = 4, **kwargs) -> None:
        super().__init__(width=aspect_ratio * height, height=height, **kwargs)

    @property
    def aspect_ratio(self) -> float:
        return self.width / self._picture_height()

    @aspect_ratio.setter
    def aspect_ratio(self, value: float) -> None:
        self.stretch_to_fit_width(value * self._picture_height())


class FullScreenRectangle(ScreenRectangle):
    @classified()
    def __init__(self, **kwargs) -> None:
        super().__init__(**kwargs)
        self.height = current_theme().frame_height


__all__ = ["ScreenRectangle", "FullScreenRectangle"]

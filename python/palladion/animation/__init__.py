"""palladion.animation — the animation vocabulary (C3 AD1; V5)."""

from .creation import Create
from .fading import FadeIn, FadeOut
from .rotation import Rotate
from .spring import SpringTo

__all__ = ["FadeIn", "FadeOut", "SpringTo", "Rotate", "Create"]

from .creation import (DrawBorderThenFill, ShowIncreasingSubsets, ShowSubmobjectsOneByOne, SpiralIn,  # noqa: E402
                       Uncreate, Unwrite, Write)

__all__ += ["Uncreate", "DrawBorderThenFill", "Write", "Unwrite", "SpiralIn", "ShowIncreasingSubsets",
            "ShowSubmobjectsOneByOne"]

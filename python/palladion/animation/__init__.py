"""palladion.animation — the animation vocabulary (C3 AD1; V5)."""

from .add import Add
from .creation import (Create, DrawBorderThenFill, ShowIncreasingSubsets, ShowSubmobjectsOneByOne, SpiralIn,
                       Uncreate, Unwrite, Write)
from .fading import FadeIn, FadeOut
from .growing import GrowArrow, GrowFromCenter, GrowFromEdge, GrowFromPoint, SpinInFromNothing
from .rotation import Rotate, Rotating
from .spring import SpringTo
from .transform import CyclicReplace, FadeToColor, ScaleInPlace, ShrinkToCenter, Swap

__all__ = ["FadeIn", "FadeOut", "SpringTo", "Rotate", "Rotating", "Create",
           "GrowFromPoint", "GrowFromCenter", "GrowFromEdge", "GrowArrow", "SpinInFromNothing",
           "FadeToColor", "ScaleInPlace", "ShrinkToCenter", "CyclicReplace", "Swap", "Add",
           "Uncreate", "DrawBorderThenFill", "Write", "Unwrite", "SpiralIn", "ShowIncreasingSubsets",
           "ShowSubmobjectsOneByOne"]

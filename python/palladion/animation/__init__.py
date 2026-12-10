"""palladion.animation — the animation vocabulary (C3 AD1; V5)."""

from .add import Add
from .creation import (Create, DrawBorderThenFill, ShowIncreasingSubsets, ShowSubmobjectsOneByOne, SpiralIn,
                       Uncreate, Unwrite, Write)
from .fading import FadeIn, FadeOut
from .growing import GrowArrow, GrowFromCenter, GrowFromEdge, GrowFromPoint, SpinInFromNothing
from .indication import (Blink, Circumscribe, Flash, FocusOn, Indicate, ShowPassingFlash,
                         ShowPassingFlashWithThinningStrokeWidth, Wiggle)
from .movement import MoveAlongPath
from .rotation import Rotate, Rotating
from .specialized import Broadcast
from .speedmodifier import ChangeSpeed
from .spring import SpringTo
from .transform import CyclicReplace, FadeToColor, ScaleInPlace, ShrinkToCenter, Swap
from palladion.morph import ReplacementTransform
# `Transform` (AD15) is importable here and stays out of `__all__` until the coverage row
# turns from the idiom to the class (V3's): `from palladion import *` gives the idiom's
# stand-in until then, and two exports of one name are an ImportError (`vocabulary.py`).
from palladion.morph import Transform  # noqa: F401
from .movement_warp import Homotopy
from .homotopies import ApplyWave, ComplexHomotopy, SmoothedVectorizedHomotopy
from .phaseflow import PhaseFlow
from .pointwise import (ApplyComplexFunction, ApplyMatrix, ApplyPointwiseFunction, ApplyPointwiseFunctionToCenter,
                        MatrixTransform)
from palladion.morph import ClockwiseTransform, CounterclockwiseTransform, TransformFromCopy
from palladion.morph import FadeTransform, FadeTransformPieces, TransformMatchingShapes

__all__ = ["FadeIn", "FadeOut", "SpringTo", "Rotate", "Rotating", "Create",
           "GrowFromPoint", "GrowFromCenter", "GrowFromEdge", "GrowArrow", "SpinInFromNothing",
           "FadeToColor", "ScaleInPlace", "ShrinkToCenter", "CyclicReplace", "Swap", "Add",
           "Uncreate", "DrawBorderThenFill", "Write", "Unwrite", "SpiralIn", "ShowIncreasingSubsets",
           "ShowSubmobjectsOneByOne",
           "FocusOn", "Indicate", "Flash", "ShowPassingFlash", "ShowPassingFlashWithThinningStrokeWidth", "Wiggle",
           "Circumscribe", "Blink", "Broadcast",
           "MoveAlongPath", "ChangeSpeed"]
__all__ += ["ReplacementTransform", "Homotopy"]
__all__ += ["ComplexHomotopy", "SmoothedVectorizedHomotopy", "ApplyWave", "ApplyPointwiseFunction",
            "ApplyPointwiseFunctionToCenter", "ApplyComplexFunction", "ApplyMatrix", "MatrixTransform"]
__all__ += ["PhaseFlow"]
__all__ += ["TransformFromCopy", "ClockwiseTransform", "CounterclockwiseTransform"]
__all__ += ["FadeTransform", "FadeTransformPieces"]
__all__ += ["TransformMatchingShapes"]

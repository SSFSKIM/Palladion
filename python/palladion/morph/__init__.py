"""palladion.morph — morphs (C3 AD1, AD8; V5): the morph node an animation owns, and
which leaf morphs into which. The classes are the vocabulary's through
`palladion.animation`."""

from .fade import FadeTransform, FadeTransformPieces
from .matching import TransformMatchingShapes
from .kin import ClockwiseTransform, CounterclockwiseTransform, TransformFromCopy
from .transform import ReplacementTransform, Transform
from .terms import TransformMatchingTex

__all__ = ["ReplacementTransform", "Transform", "TransformFromCopy", "ClockwiseTransform", "CounterclockwiseTransform",
           "FadeTransform", "FadeTransformPieces", "TransformMatchingShapes", "TransformMatchingTex"]

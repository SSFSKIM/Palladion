"""palladion.mobject — handles, values, placement, style, the path API (C3 AD1–AD4; owner V3, contract Z4).

- `Mobject`: a handle standing for a node (`Mobject(node)` wraps a core node);
  Manim's placement, reads, style, grouping and copying, on its family.
- `VMobject`: a path holding Manim's cubic control points, with Manim's path methods.
- `Group`, `VGroup`: collections, which own nothing.
- `Owner`, `LayoutOwner`: handles whose node's children are their members' nodes.
- `Typeset` with a measure provider: an equation or a text as one node.
- `Vector`, `point`: values and points (AD3).
- Manim's vector and curve helpers (`normalize`, `rotate_vector`, `interpolate`, ...;
  `helpers.py`): numbers as Manim's, expressions to expressions.
- `ValueTracker`, `ComplexValueTracker`: numbers the scene's expressions read (AD6).
- `mob.animate`, `mob.live`, `mob.always`: a change on the timeline, the handle read
  through the engine, continuous anchoring; `at_start(mob)`, the handle as it stands
  when the animation starts (`animate.py`).
"""

import numpy as _np

from .animate import at_start
from .collection import CurvesAsSubmobjects, Group, VDict, VGroup
from .cast_shadow import CastShadow
from .effects import Glow, Shadow
from .embed import InWorld
from .layer import Layer
from .svg import SVGMobject
from .handle import Mobject, family_nodes
from .helpers import __all__ as _helpers
from .helpers import *  # noqa: F401,F403  (Manim's vector and curve helpers)
from .picture import ImageMobject
from .inset import View, ViewPaint
from .stage import Stage
from .video import VideoMobject
from .trace import trace
from .owner import LayoutOwner, Owner
from .style import STROKE_WIDTH_UNIT, apply_style
from .typeset import (MeasureProvider, MeasureProviderUnavailable, MeasureProviderUnset, RecordedBoxes, Typeset,
                      TypesetMeasureError, TypesetRequest, current_measure_provider, measure_provider,
                      register_default_measure_provider, set_measure_provider, using_measure_provider)
from .tracker import ComplexValueTracker, ValueTracker, at_opening
from .values import Vector, as_point, point
from .vmobject import VectorizedPoint, VMobject

# What `from palladion import *` gives authors (vocabulary.py); the rest is imported by name.
# `np` is numpy, as Manim's `from manim import *` gives it: its ufuncs trace through
# expressions (`Vector`, root I2).
np = _np

__all__ = ["Mobject", "VMobject", "VectorizedPoint", "Group", "VGroup", "VDict", "CurvesAsSubmobjects",
           "InWorld", "Layer", "Shadow", "Glow", "CastShadow", "SVGMobject", "ImageMobject", "VideoMobject", "View", "ViewPaint", "Stage", "trace", "ValueTracker", "ComplexValueTracker", "at_opening", "np", *_helpers]

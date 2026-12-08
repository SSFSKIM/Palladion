"""palladion.mobject — handles, values, placement, style, the path API (C3 AD1–AD4; owner V3, contract Z4).

- `Mobject`: a handle standing for a node (`Mobject(node)` wraps a core node);
  Manim's placement, reads, style, grouping and copying, on its family.
- `VMobject`: a path holding Manim's cubic control points, with Manim's path methods.
- `Group`, `VGroup`: collections, which own nothing.
- `Owner`, `LayoutOwner`: handles whose node's children are their members' nodes.
- `Typeset` with a measure provider: an equation or a text as one node.
- `Vector`, `point`: values and points (AD3).
- `ValueTracker`, `ComplexValueTracker`: numbers the scene's expressions read (AD6).
- `mob.animate`, `mob.live`, `mob.always`: a change on the timeline, the handle read
  through the engine, continuous anchoring (`animate.py`).
"""

from .collection import Group, VGroup
from .embed import InWorld
from .handle import Mobject, family_nodes
from .owner import LayoutOwner, Owner
from .style import STROKE_WIDTH_UNIT, apply_style
from .typeset import (MeasureProvider, RecordedBoxes, Typeset, TypesetRequest, measure_provider,
                      set_measure_provider, using_measure_provider)
from .tracker import ComplexValueTracker, ValueTracker
from .values import Vector, as_point, point
from .vmobject import VectorizedPoint, VMobject

__all__ = ["Mobject", "VMobject", "VectorizedPoint", "Group", "VGroup", "Owner", "LayoutOwner", "InWorld", "Typeset", "TypesetRequest",
           "ValueTracker", "ComplexValueTracker",
           "MeasureProvider", "RecordedBoxes", "set_measure_provider", "measure_provider", "using_measure_provider",
           "Vector", "point", "as_point", "family_nodes", "STROKE_WIDTH_UNIT", "apply_style"]

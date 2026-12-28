"""The kinds of node that the timeline treats apart, held complete against the schema."""

from __future__ import annotations

from palladion.ir.schema_fb import NodeKind
from palladion.timeline import presence


def test_every_kind_of_node_is_said_to_have_a_place_in_the_order_or_none() -> None:
    """What has none gets no `paint_rank` as it comes and goes. A kind the schema gains belongs in one of the three: it is
    drawn among its siblings, it is part of a drawing and never a child of the scene, or it is in `_NOT_PAINTED`."""
    drawn = {"Group", "Path2D", "Text", "Equation", "FlexContainer", "GridContainer", "Surface", "SubdivMesh", "VolumeField",
             "PointSplatCloud", "ImplicitExpr", "Sliced4D", "SpaceDescriptor", "Glyph", "Copies", "Density", "Footage", "Lines", "SurfaceMark"}
    of_a_drawing = {"GradientStop", "StopList", "LinearGradient", "RadialGradient", "SoftPicture", "ImagePaint", "FieldPaint", "Form",
                    "FormLamp", "FormPaint", "FormLight", "RestMesh", "Edge", "EdgePlace"}
    kinds = {k for k in vars(NodeKind) if not k.startswith("_") and k != "NONE"}
    none = {k for k in kinds if getattr(NodeKind, k) in presence._NOT_PAINTED}
    assert not none & (drawn | of_a_drawing) and not drawn & of_a_drawing
    assert kinds == none | drawn | of_a_drawing, "a new kind: say here or in `presence._NOT_PAINTED` which it is"

"""The animatable properties' unset values: what a property holds where its node
sets none, the same table as the evaluator's (cpp/eval properties.cpp; a test
compares the two through `pld-ir properties`)."""

from __future__ import annotations

from palladion.ir import schema_fb as fb

P = fb.PropertyId

# The identity transform, fully opaque and visible, white 2D paint with no fill
# (Manim's VMobject), a mid-grey dielectric, a white light of unit strength, a
# 45-degree perspective camera and an orthographic one 8 units high (Manim's frame),
# clip planes at 0.1 and 1000 m, exposure 0 EV.
UNSET: dict[int, tuple[float, ...]] = {
    P.Translation: (0.0, 0.0, 0.0),
    P.Rotation: (0.0, 0.0, 0.0, 1.0),
    P.Angle: (0.0,),
    P.Scale: (1.0, 1.0, 1.0),
    P.Opacity: (1.0,),
    P.Visible: (1.0,),
    P.ZIndex: (0.0,),
    P.FillColor: (1.0, 1.0, 1.0),
    P.FillOpacity: (0.0,),
    P.StrokeColor: (1.0, 1.0, 1.0),
    P.StrokeOpacity: (1.0,),
    P.StrokeWidth: (0.04,),
    P.BaseColor: (0.8, 0.8, 0.8),
    P.Metalness: (0.0,),
    P.Roughness: (0.5,),
    P.Emission: (0.0, 0.0, 0.0),
    P.LightColor: (1.0, 1.0, 1.0),
    P.Illuminance: (1.0,),
    P.VerticalFov: (0.7853981633974483,),
    P.OrthoHeight: (8.0,),
    P.NearClip: (0.1,),
    P.FarClip: (1000.0,),
    P.ExposureEv100: (0.0,),
}

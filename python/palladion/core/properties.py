"""The animatable properties' unset values: what a property holds where its node
sets none, and which are discrete, the same table as the evaluator's (cpp/eval
properties.cpp; a test compares the two through `pld-ir properties`)."""

from __future__ import annotations

from palladion.ir import schema_fb as fb

P = fb.PropertyId

# The identity transform, fully opaque and visible, white 2D paint with no fill
# (Manim's VMobject), a mid-grey dielectric, a white light of unit strength, a
# 45-degree perspective camera and an orthographic one 8 units high (Manim's frame),
# clip planes at 0.1 and 1000 m, exposure 0 EV; a tracker at 0, no stroke scaling, a
# path's whole visible range, no dash offset, a morph at its source. Geometry has no
# components: only a warp clip writes it (C3 AD8). A glyph draws its own item, choice 0
# (C3 AD9). A paint rank of 0: node order decides. A stop at 0, and a gradient along the
# first unit of x, its circles without radius. A lamp of one lumen, and a sky white at the
# horizon and below it. A picture that
# isn't faded or blurred. A layer plain flat (its distance is always stated), as bright as
# drawn; a lens with no aperture and no shift, sharp at 20 units.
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
    P.Value: (0.0, 0.0),
    P.StrokeScale: (1.0,),
    P.TrimStart: (0.0,),
    P.TrimEnd: (1.0,),
    P.DashOffset: (0.0,),
    P.MorphProgress: (0.0,),
    P.Geometry: (),
    P.Choice: (0.0,),
    P.PaintRank: (0.0,),
    P.StopOffset: (0.0,),
    P.GradientFrom: (0.0, 0.0, 0.0),
    P.GradientTo: (1.0, 0.0, 0.0),
    P.ColorByShare: (1.0,),
    P.Power: (1.0,),
    P.HorizonColor: (1.0, 1.0, 1.0),
    P.GroundColor: (1.0, 1.0, 1.0),
    P.LayerOpacity: (1.0,),
    P.BlurSigma: (0.0, 0.0),
    P.ShaderElement: (0.0, 0.0, 0.0, 0.0),
    P.ShaderReach: (0.0,),
    P.FieldOffset: (0.0,),
    P.FieldSoftness: (0.0,),
    P.FieldWeight: (1.0,),
    P.FormMelt: (0.0,),
    P.LampReach: (0.0,),
    P.LightGain: (1.0,),
    P.LightAt: (0.0,),
    P.LightSoftness: (0.0,),
    P.WorldChoice: (0.0,),
    P.Distance: (0.0,),
    P.Brightness: (1.0,),
    P.FocusDistance: (20.0,),
    P.Aperture: (0.0,),
    P.LensShift: (0.0, 0.0),
}

# The discrete properties (C3 AD13): a step clip's samples of them are held for the
# whole frame, never interpolated.
DISCRETE: frozenset[int] = frozenset({P.Visible, P.Choice, P.WorldChoice})

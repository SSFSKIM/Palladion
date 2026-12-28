"""The animatable properties' unset values: what a property holds where its node
sets none, and which are discrete, the same table as the evaluator's (cpp/eval
properties.cpp; a test compares the two through `pld-ir properties`)."""

from __future__ import annotations

import math

from palladion.expr import _nodes
from palladion.ir import schema_fb as fb

P = fb.PropertyId

# The identity transform, fully opaque and visible, white 2D paint with no fill
# (Manim's VMobject), a mid-grey dielectric, a white light of unit strength, a
# 45-degree perspective camera and an orthographic one 8 units high (Manim's frame),
# clip planes at 0.1 and 1000 m, exposure 0 EV; a tracker at 0, no stroke scaling, a
# path's whole visible range, no dash offset. Geometry has no
# components: only a warp clip writes it (C3 AD8). A glyph draws its own item, choice 0
# (C3 AD9). A paint rank of 0: node order decides. A stop at 0, and a gradient along the
# first unit of x, its circles without radius. A lamp of one lumen, and a sky white at the
# horizon and below it. A picture that isn't faded or blurred. No skew, and the node's own
# place in the paint order. A layer plain flat (its distance is always stated), as bright as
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
    P.Skew: (0.0, 0.0, 0.0),
    P.Order: (0.0,),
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
    P.EdgeSoftness: (0.0,),
    P.Grain: (0.0,),
    P.SampleTime: (0.0,),
    P.Strength: (1.0,),
    P.ScaleRange: (0.0, 1.0),
    P.Age: (1.0,),
    P.Shade: (1.0, 1.0, 1.0),
    P.Bloom: (0.0,),
    P.BloomFrom: (1.0,),
    P.Halation: (0.0,),
    P.Contrast: (1.0,),
    P.ContrastAround: (0.18,),
    P.Saturation: (1.0,),
    P.TintDarks: (0.0, 0.0, 0.0),
    P.TintLights: (0.0, 0.0, 0.0),
    P.FilmGrain: (0.0,),
    P.Exposure: (0.0,),
    P.LampRadius: (0.0,),
    P.ConeAngle: (6.283185307179586,),
    P.ConeSoftness: (0.0,),
    P.LightSpecular: (1.0,),
    P.LightDiffuse: (1.0,),
    P.Specular: (1.0,),
    P.Coat: (0.0,),
    P.CoatRoughness: (0.0,),
    P.Anisotropy: (0.0,),
    P.AnisotropyTurn: (0.0,),
    P.Sheen: (0.0, 0.0, 0.0),
    P.SheenRoughness: (0.3,),
    P.CutColor: (0.0, 0.0, 0.0),
    P.LightShadowed: (0.0,),
    P.PlaneTurn: (0.0, 0.0, 0.0, 1.0),
    P.Glare: (0.0,),
    P.Vignette: (0.0,),
    P.MotionBlur: (1.0,),
    P.RestSize: (1.0, 1.0, 1.0),
    P.InsideShare: (1.0,),
    P.Velocity: (0.0, 0.0, 0.0),
    P.Gusts: (0.0,),
    P.Slack: (0.0,),
    P.Heat: (0.0,),
    P.Outward: (0.0,),
    P.ContrastColor: (1.0,),
    P.BlurGrowth: (1.0, 0.0, 0.0),
    P.BlurHorizon: (0.0, 0.0),
    P.GlowColor: (1.0, 1.0, 1.0),
    P.GlowSize: (0.148,),
    P.GlowStrength: (1.0,),
}

# The discrete properties (C3 AD13): a step clip's samples of them are held for the
# whole frame, never interpolated.
DISCRETE: frozenset[int] = frozenset({P.Visible, P.Choice, P.Order, P.WorldChoice})


# How a node is turned, leaned and sized, and with its place where it stands: the properties its transform is made of
# (`T · R · Rz(angle) · K · S`), by name. What asks about a node's transform goes through these.
LINEAR = ("rotation", "angle", "skew", "scale")
PLACING = ("translation", *LINEAR)
UNPLACED = dict(zip(PLACING, (UNSET[p] for p in (P.Translation, P.Rotation, P.Angle, P.Skew, P.Scale)), strict=True))


def unit_quaternion(q) -> tuple[float, float, float, float]:
    """The evaluator's `unit_quaternion`: `q` at unit length, the identity where it has no length or is not finite."""
    q = [float(c) for c in q]
    n = math.sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3])
    if not n > 0 or not math.isfinite(n):
        return (0.0, 0.0, 0.0, 1.0)
    return tuple(c / n for c in q)


def linear_part(rotation, angle: float, skew, scale) -> list[list[float]]:
    """The rows of a node's own transform without its place, `R · Rz(angle) · K · S`, from numbers, as the evaluator's
    `linear_part` has them, operation for operation. K is the identity with the skew's xy, xz and yz above its
    diagonal."""
    x, y, z, w = unit_quaternion(rotation)
    r = ((1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)),
         (2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)),
         (2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)))
    c, sn = _nodes.trig(angle, True, math.cos), _nodes.trig(angle, False, math.sin)
    rz = ((c, -sn, 0.0), (sn, c, 0.0), (0.0, 0.0, 1.0))
    out = []
    for row in r:
        v = [0.0, 0.0, 0.0]
        for col in range(3):
            for k in range(3):
                v[col] = v[col] + row[k] * rz[k][col]
        if any(skew):  # its columns under K, the last first: each takes those before it as they were
            v[2] = v[0] * skew[1] + v[1] * skew[2] + v[2]
            v[1] = v[0] * skew[0] + v[1]
        out.append([c * s for c, s in zip(v, scale, strict=True)])
    return out

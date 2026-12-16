# What if the receiving surface is not a floor?

[Source](receivers.h). A follow-up to [the regular-grid experiment](SHEETS.md).
Moving a receiver through the depth range of the shadow mesh breaks both
the simple projected sign test at the eye plane and constant-z rasterization
of the initial count. Do either failure or storage force one ray per light
sample?

Use 1,536 irregular barycentric points on W-3d's wave, including its
interpolated normals, and **all seven other translucent draws**, same
four poses and transmission model. Sample a diagnostic finite light at
two different positions with identical local coordinates. Static draws
are evaluated once per light position, moving ones per pose. No opaque
geometry, wave self-shadow, primary calculation or camera integration.
To expose depth clipping, also check a separate two-triangle sloped
ribbon; it contributes no light or shadow to the displayed result.
The receiver uses a diffuse BRDF with the wave's base colour; no shader
or production material identity claim.

## Scatter across a common chart

Let H denote the light height. Map (x,y,z) to (X,r) with r=1/(H−z),
X=r(x,y). A light sample at u sees a receiver (Xₚ,rₚ) along the same
line as an edge point (Xₐ,rₐ) iff

    Xₚ = Xₐ − u (rₐ − rₚ),  with rₚ < rₐ.

The edge is still straight in this chart. Bound the right hand side by
the extrema over endpoint, emitter coordinate range, and receiver depth
range. This is conservative because it includes unphysical combinations.
Bucket receivers by X, **not** the light or pose, once in a 96² grid.
Resolve faces with constant orientation over the emitter as in SHEETS.
Keep a candidate when the oriented incidences could add rather than
cancel. At a receiver resolve any uncertain signs by the reversed face
test (light and receiver are on opposite sides for an edge crossing).

For a surviving oriented edge, t=(z−p.z)/(H−p.z) and homogeneous
emitter coordinates are ((xy−p.xy)+(p.xy−lightMin)t, t), scaling
the xy numerator by the inverse light size. Clip to 0≤x,y≤t
**before division**. Dropping straddlers loses directions, projecting
points behind the eye reflects them onto false directions. Anchor with
one all-hit ray from p to lightMin. Apply horizontal prefix and vertical
stratum crossings as in the floor test, directly to a temporary dense
integer array. No receiver-specific edge list or cross-edit aperture.
This evaluates a finite sample set. No spatial interpolation or random
sample change, no claim about ray equality on exact shared vertices.

## First result, 0f6b829bb

[`receiver-build`, `wrongside`, `receivers`](receiver-grid.txt).
All counts for every sheet/pose/site/direction matched both independent
ray traversal and a bundled traversal (one cone per receiver plus a
triangle x-range filter, falling back to full direction tests when a
triangle straddles the receiver). The separate ribbon had 144 accepted
straddlers; deleting these failed at site 20 sample 1. The two panes
also exercised four such crossings between them. All linear words
and 36,864 packed channels agreed, 6,086 of 6,144 RGB triplets changed
after moving the light.

Example counts for the torus over both versions and all four poses:

- Independent rays: 19,133,488 BVH boxes, 2,295,445 triangles.
- Bundles: 1,572,000 boxes, 1,133,492 triangle candidates, 6,453,073
  sample-stratum visits before the final box and triangle checks.
- Signed chart: 1,179,648 face classifications, 1,769,472 edge groups,
  130,298 surviving groups, 1,696,646 grid visits, 517,801 receiver
  candidates, 4,682 clipped segments, 22,687 sample tests and 9,188
  vertical updates. Plus 302,746 boxes and 37,095 triangles to anchor,
  prefix additions and transmission applications over 786,432 samples,
  and the cold topology work. No ratios between unlike operations.

The receiver grid uses 43,008 B, the temporary changes 792,576 B for
one mesh at one position, and all incidences 5,496,600 logical bytes
(including the ribbon). Excludes positions, normals, signs, comparison
pictures, BVH construction and memory. A real implementation still has
to price parallel scatter or inverse gathering. These are work counts,
not device throughput or a selection threshold. The earlier unused
floor-helper compiler warning has no effect on this arm.

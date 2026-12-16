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

## Recenter at one lamp point and remove even the anchor rays?

**Keep one anchor ray per receiver and mesh when a BVH exists.** The
[alternative](chart.h) also works on this test, but its anchor pass
trades a single sparse query for a large rasterization. Unlike the
regular floor, an irregular point set cannot obtain the counts by one
horizontal sum through the projected silhouettes: depth varies across
receivers and a surface can lie behind them.

At 5e8d8cae5, [`receiver-build`, `nodepth`, `chart`](chart.txt), replace
X with (xy−lightMin)r. The receiver grid is now lamp-specific. Its points
and the transformed triangles seen from lightMin are in the same 2-D
space. Rasterize only the actual receiver points in the triangle's grid
bounds. Interpolate r barycentrically and increment only if **larger**
than the receiver's r. Ignoring this test immediately produced one hit
instead of zero at site 8 of the first torus pose. For the rest of the
light, the offsets u are now nonnegative in both axes. Bound an edge's
support per endpoint by the endpoint itself down to its maximum parallax
shift at the lowest receiver r. Recompute the horizontal and vertical
increments independently on this new binning.

All anchor values and both arrays of signed increments matched the
world-frame arm. This comparison is before the (shared) prefix and
shading operations. The 3,145,728 W-3d queries plus 196,608 ribbon ones
again matched individual and bundled rays. The arm does not need the
BVH, though the two controls and the world-frame anchor comparison
still use it. No generalization to clipped input or grazing degenerate
intersections is warranted.

The torus illustrates the cost. Recentring reduced the edge pass from
1.70M to 968k bin visits and from 518k to 455k candidates (different
chart scale as well as origin). But rasterizing the anchor took 594,440
vertex projections, 1,257,771 bin visits and 636,331 candidate point tests
to replace 302,746 BVH boxes and 37,095 triangle tests. Of 4,683 covered
anchor candidates only 3,652 were in front. The head/point grid now
costs 79,896 bytes per lamp, and the torus chart vertex and counter
scratch 1,789,464 bytes per active pose. A BVH-free renderer has a
different comparison to make, including the build cost; the study
doesn't price that trade. No blanket substitution.

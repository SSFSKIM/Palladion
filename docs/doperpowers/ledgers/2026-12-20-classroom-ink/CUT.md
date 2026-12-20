# Where the Screen edge enters visibility

[cut.h](cut.h) is the private CPU geometry path for NovaZeeke’s
Japanese Classroom via Benedikt Bitterli (CC BY 3.0). Retain the full
conversion and licence at `01fd2283d:perf/c11/library/classroom/`.
It does not implement the packed overlay seam or a change to I4.

Keep the [opening point solver](../2026-12-20-classroom-time/PICKS.md)
independent. It uses the real opening rays, not any of the eight equal
midpoints or the result of this clip. In particular a tiny triangle
can own a query despite having no retained area. The overlay’s four
point tests are separate again: they contribute to I4 state even
when the backdrop uses area.

## Split before reduction

Reuse the [pose query and row spans](../2026-12-20-classroom-pool/BATCH.md)
and [per-face subtraction](../2026-12-20-classroom-moments/GEOMETRY.md).
This is not the projected nearest-cell reference. For each subject,
after all nearer masks have been subtracted, retain its visible convex
pieces just until their moments are formed. Use the same pieces for:

* **whole**, the unconditioned moment of each face;
* **in** and **out**, independently accumulated moments of the two
  sides of the analytic pixel-local line X u + Y v + B = 0.
  In means nonnegative. Closed edges have zero area. Split by vertex
  signs and straight intersections, not samples. A square entirely
  on one side reuses its whole moments on that side. Swapping sides
  changes the ink orientation without repeating discovery.

A record contains the original face ID (including sky −1), raw area
and conditional centroid in the pixel. **No normalization** by the
pixel’s transmitted area happens here. Both sides are measured
directly, not by subtracting almost equal masses. The original
visibility solver’s tiny-piece rule remains upstream; no new
positive-area threshold follows the ink cut. Charge any negative
roundoff discarded. Fail on unsupported geometry rather than
falling back to the point arm. Check mass and both first moments
against the unit square and, per face, the sum of both sides against
the unclipped moment. These checks alone would not rule out splitting
the wrong face; use the separate high-order reference for that.

For ink inside at opacity p, the transmitted area of a face is
out + (1−p) in. Weight its light contributions correspondingly
**before** conditioning the backdrop on total transmission, and
reverse for complementary ink. The centroid specifies a direction
for shading that source face, not a new nearest query. Never use
the `hidden` field here; it is the unused default of the shared
part type. The backdrop can change even within a run of identical
overlay states, so the moments do not determine run breaks.

## Discriminators and work

The rear face behind a central opaque bar survives on the left and
right quarters. With ink x≤3/8 the rear area under ink is 1/4;
classifying its original centroid gives zero, multiplying marginal
areas gives 3/16. A second control places the ink boundary exactly
on the dividing line between front and back to check for leaks.
For both experimental normals, the first 1/32 offset cuts a corner
of area 1/4096 containing no standard lanes. With complementary
opaque ink all four lanes are covered although that corner is not.
Check the area and centroid of this sliver, also with sky as owner.

`inkDiscovery` charges the common pose traversal, spans and local
builds, `inkVisibility` the pre-cut occlusion work and whole moments,
`inkCut` the additional side tests, splits, moment vertices and part
counts. `both` counts whole records producing two nonempty sides.
Count actual shades separately: opacity one may need just one side.
The implementation does discovery once per normal per pose, shared
across senses and opacities. Do not bill one normal’s solve four
times, or imply that distinct normals used one solve. Peak capacities
for the span queue, local faces, whole records and side records are
not simultaneous process-memory measurements. Temporary polygon
lists, allocator overhead, stack, static tree and reference work are
separate. No hardware speed inference.

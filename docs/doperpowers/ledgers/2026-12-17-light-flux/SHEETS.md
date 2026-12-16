# Angular transmission on indexed W-3d sheets

A separate CPU aperture experiment from [the analytic integrals](NOTES.md).
Here **do not approximate the BRDF or the visibility integral between
samples**. Ask if the geometry of a changing shadow lets the same finite
point estimator take fewer ray traversals, even on high-resolution
translucent meshes where a binary shadow or winding parity would be wrong.

Use all eight translucent meshes from the W-3d source, including both
coincident panes. Take the opening poses at frames 49–52, 60 fps.
[Source](sheets.cpp), using the same hash-pinned geometry extraction as
5f6681ad6. Positions and matrices narrowed to float before transforming,
world points without camera translation, then geometry in double. A
48×32 prescribed grid on the opaque floor, no camera reconstruction or
shutter. No opaque blockers, labels or other lights. The floor's .18
albedo and .9 roughness use the same dielectric and display equations
as the earlier probes. It sees a diagnostic square of side .88 at z=5.4.
Each two-sided sheet intersection transmits 1−α, independent of direction,
order and spectrum. That is a **new test model**, not a physical law about
how alpha casts shadows or a proposed change to production materials.

64 x-stratified, digitally scrambled light points per receiver, with a
common net over the four frames. An edit changes the net, every opacity
and the source intensity. Both arms share static poses. The reference
counts *all* triangle hits using a per-draw, per-pose BVH, not an any-hit
query. Both use identical samples and multiplication order, and evaluate
the actual point BRDF. Comparing to this control asks about visibility
equivalence, **not** convergence of the 64-point estimator.

## How to avoid an arrangement

- Group triangle incidences by unordered index pair once. Different draws
  never weld. Orient each projected triangle CCW: an edge's integer jump
  is the sum of the resulting directed incidences along that edge. Interior
  edges cancel except at folds. A UV or shading seam may still contribute
  opposite separate segments that cancel at evaluation.
- If that edge reaches the light from a receiver, the light point and
  receiver lie on opposite sides of each incident face plane. Plane distance
  on the emitter is affine. Fixed oriented signs that sum to zero discard
  the edge **for every receiver**. With two incident faces the remaining
  support lies where both oriented signs agree: clip the emitter in each
  of the two sign combinations. Use a conservative AABB enclosing their
  union, or the full emitter in the wide control. Project from the bounds'
  corners through both edge endpoints onto the floor. For candidate grid
  points inside that box, resolve exact signs at the receiver and test the
  actual projected segment against the emitter.
- One ray through the bottom-left emitter corner sets the layer count.
  Count signed crossings along the path from there horizontally to a
  sample's x, then vertically to that sample. Bottom crossings are range
  updates in x order. For the vertical correction inspect only the strata
  overlapped by each segment inside the light. No pair intersection search,
  sorting of shadow events or trapezoids. Keep the corner count and
  contributing oriented edge handles; on a changed net redo the crossing
  arithmetic, not discovery. Changing blocker geometry or emitter support
  would invalidate this result.

The input is not assumed manifold. These checks are numerical witnesses
for nondegenerate rays, not an ownership rule at exact shared vertices,
a robustness proof or a hardware result.

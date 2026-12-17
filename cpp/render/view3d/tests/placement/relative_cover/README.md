# Occlusion with no stationary foreground region

**Work relative to the occluder.** A 64-pixel-wide plate slides 96
pixels across the screen in one shutter. Its endpoint intersection is
empty. Yet 982 of 1,024 independently moving groups in the convoy can
be removed for the entire shutter. Conversely, a full silhouette at
every sample doesn't prove an object is hidden. Depth and coverage
must hold at the same location and time.

Private geometric control, [source](main.cpp) fe0575e37,
[measurements](results.txt). Positions and relative motion are supplied;
no package, clipping, shader, native raster or default changes.

## What the test proves

The 64×32 foreground has two halves, with depth ranks 64 (left) and
96 (right), larger nearer. The left has an uncovered slot starting at
x=24, y=[16,18), width 1/16 px (87/16 in stress). Each 8×4 rear block
is a separate query against this same foreground, not an occluder for
its peers. The rear wins at equal depth. Rectangles use half-open
spatial bounds. The carrier is a 96 px uniform translation in x;
blocks ride it plus independent x,y and depth displacements proportional
to a tent centred at 76/256 frame, radius 3/256, as in the earlier
[shutter witness](../motion_support/README.md). These are ideal
screen-space coordinates and exact ranks, not hardware depth values.

[Certificate](proof.h). In the plate frame only the displacement
fraction u in [0,1] remains. If any outer extent escapes or any rank
reaches 96, retain the block. Otherwise the only possible reveals are
on the left half or through the hole. First test the relative swept
bounds. If necessary, intersect linear inequalities in **the same u**:

- left edge < 32 and depth ≥ 64;
- positive overlap with the slot in x and y simultaneously.

Use rational endpoints and carry open/closed flags through ties.
Reject only if neither set has a solution. This proves coverage at
every continuous time for these rigid translates, not merely at
integer ticks. The hole must be absent from the proof region even
if no raster sample ever visits it. Unknown support would require
retaining the block.

Independent oracle: enumerate critical fractions for both edges
against all panel and slot boundaries, and both depth thresholds.
Compute the directly covered area by summing the two rectangles
and subtracting the hole. Check all critical points and one mediant
inside each open interval: all relative orderings and therefore
the existence of an uncovered region are fixed there. `fraction`
is the share of shutter time **with any exposure**, not integrated
area. Count the stationary part and both directions of travel. The
continuous decision matched all 19,456 generated cases and seven
targeted controls, including an equality at the peak with zero
duration and a handoff where touching the seam exposes no area.

## Continuous proof vs fixed output

All eight left endpoints hit the relative rest pose. `fixedArea`
counts hidden groups at those poses under continuous spatial geometry;
`fixedFour` checks the four standard point positions including carrier
translation. Neither is a substitute for the continuous test.

- Outer escape visible 3/256 frame and through-depth reveal 1.5/256:
  both disappear on U8. In the latter, coverage would have been complete
  for the full shutter had the block not moved in depth too.
- The stationary relative slot exposes part of the block at every
  pose. At U8 the carrier shifts by multiples of 12 px, so a 1/16 px
  slot on the integer boundary misses even the closest 1/8 px ray.
- A depth tie at the apex alone requires retention for an all-times
  certificate even though its contribution to a continuous integral
  is zero. The technique does not silently change the target product.

## Cost and limit

One relative bound per block, then just the potentially exposing
predicates. Counts are groups hidden (higher better), not hit counts.

- Convoy: relative swept bounds alone 981/1,024. With 171 inequality
  clips over 43 predicates, 982. The 42 others all require the slot.
- Depth handoff: independent swept bounds 0/1,024; simultaneous proof
  544 with 2,721 clips. A block may become nearer than the left panel
  **only after** it has moved entirely onto the right one.
- Loose trajectories: 48→70 of 1,024 with 307 clips. Little opportunity
  if most rear objects escape. Wider-hole stress: 4,230→4,588 of 16,384,
  including 53 retained blocks with only instantaneous visibility.

`leaves` prices a model with 32 unit cells per supplied rigid block:
if every surviving block is expanded, convoy touches 1,344 of 32,768,
loose 30,528. No per-cell traversal or timing claimed. `holeOnly` and
`depthOnly` remove that one cause in separate oracle controls. A real
route also pays to find the occluder, prove the solid subset and depth,
group the rear geometry, and bound relative motion. Those inputs are
given here, not inferred. The result alone does not justify a prepass.

Reproduce from the checkout root on an admitted CPU lane:
`bash cpp/render/view3d/tests/placement/relative_cover/run.sh build`,
then the same with `check` and `suite` separately.

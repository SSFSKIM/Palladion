# Sphere transfer: refresh the visible regions, not the old edge IDs

**Carry forward the per-pose region estimate only for isolated
surfaces with a suitable shade at the covered centroid.** The actual
mesh changes its contour between shutter poses; it does not need
the same edge to persist for this estimator. At the lower rim
it corrects the rounded blue channel from 177 to 185. At the two
lit rim witnesses it improves unrounded RGB but changes **neither**
rounded result against the original four rays. This is evidence for the
mechanism on these three witnesses, not for replacing a preset.

[Lighting source](sphere_light.h) `3ab52cf77`, identical blob
`cc173efaf844385c8e86295fe288456f7ac92425` in the coordinator's
combined pin `396f3ce6553412addb2666e1031155ae58d518f2` at
`docs/doperpowers/ledgers/2026-12-20-sphere-transfer/study.cpp`.
The eng1 Linux C++20 run passed. Exact output at
`2564e6265272851ac7aa4000700e462860322fe6:docs/doperpowers/ledgers/2026-12-20-sphere-transfer.counts`.
Only the original eight R15 poses and the usual 192 reference
midpoints. Original 13 W-3d mesh draws and film at 320×180,
no cards, overlays, edited materials, device work or timing.

## What the two comparisons measure

Fixed intersects four standard rays against all draws. Region
uses the new contour's area and first moments **at each pose**,
one actual sphere BVH hit at the covered centroid and one virtual
floor shade at the complementary centroid when nonempty. A failed
centroid hit would revert that pose to fixed. There were none.
The eligibility proof belongs to the combined geometry study,
not the old green-bar guard.

Independently, clip the actual sphere's front triangles to the
pixel, interpolating normal divided by axial depth before
normalization. Start with the full floor integral, then replace
floor by sphere at matched quadrature positions in each clipped
triangle. The higher rule uses three points on each of 16
subtriangles; the lower uses four subtriangles. The full floor
uses 2×2 Gauss vs centre. Exposure integration precedes AgX.
Comparing to clipped R15 isolates the spatial estimate. Comparing
to clipped M192 includes shutter timing. Same shader and film,
different geometry integration.

All positive sites are frame 32. Errors are maximum absolute
component in unrounded 0–255 RGB codes.

| pixel | fixed → region vs clipped R15 | fixed → region vs M192 | clipped R15 vs M192 | bytes fixed → region / M192 |
|---|---:|---:|---:|---|
| (173,138) | .20529 → .00750 | .52940 → .33161 | .32411 | 213,182,150 → 213,182,150 / 213,181,150 |
| (174,138) | .10769 → .00663 | .15137 → .05031 | .04368 | 246,225,195 → 246,225,195 / 246,225,195 |
| (181,148) | 8.21406 → .000000174 | 8.18317 → .03090 | .03090 | 238,210,177 → 242,217,185 / 242,217,185 |

The spatial sensitivity check was below .0000031 codes on both
clocks at all three sites. This is **not** a bound against
continuous time. Sparse-vs-clipped R15 area and first moment
differences stayed below 1.38e−14 and 8.05e−15 respectively.

* **Changing ownership.** On the tracked mesh cell, the two
  projected determinants changed sign from j=2 to j=3. Across
  frame 32 ten directed edges left and ten joined. The left rim
  at (173,138) was cut in five poses and finally empty. Fixed,
  region and M192 sphere masses were .183333, .182027, .180053.
  Raw sampled shading N·V reached −.03945 even on visible front
  triangles: a geometric front-face test cannot replace the
  shader's interpolated-normal clamp.
* **Changing response.** At (174,138), lane 1 still sees the
  sphere at both ends of R15; N·V changes from .46541 to .20888
  while N·L changes .29528 to .31731. Four poses were full and
  four partial. At the last the area is .40474 but only one lane
  hits. The weighted masses are .833333, .830613 and .829487.
  A small total output difference does not mean constant lighting.
* **Missing area, not a glint.** At (181,148) sampled N·L stayed
  negative (maximum −.46896); the sphere retains emission and
  ambient. The fixed .5 fraction misses an R15 area of .645547
  and M192 mass of .644933. The entire RGB discrepancy against
  clipped R15 almost vanishes with the region estimator. This is
  the large rounded improvement. It does not establish accurate
  one-shade integration for a moving specular lobe.
* **Refusal.** Frame 31 (190,122) was cut in all eight poses,
  isolated sphere mass .316198, yet opening lane 2 hits wave
  draw 6 at axial depth 5.07192 before sphere draw 5 at 5.38161.
  The ray reaches Y=3 at depth 4.88679. The control correctly
  emits no isolated colour; the true ordered layers are required.

## Price and stopping point

Across the three positives the fixed path used 96 lane shades
and 2,188 triangle tests after collection. Region used 21 sphere
and 20 floor shades with 1,901 sphere BVH box visits and 1,190
leaf triangle visits. The latter counts include backface checks;
these are different operations, not a speed ratio. Charge contour
discovery too: frame 32 alone used 8,636 signs, 14 narrowed
facing tests, 1,312 directed edges, 2,196 pieces and 1,148
uncut winding edge tests, plus the proof of isolation. The
independent lighting reference examined 5,414,400 original
triangles and used 1,456,128 high and 364,032 low shade calls
over 600 pixel-poses. It is not a runtime dependency.

The useful transfer is a fresh per-pose region integral with
actual interpolated shading, including when the silhouette's
mesh identity changes. It says nothing about connecting unmatched
edges in time, partially hidden regions, or rapidly varying
materials. Keep a full-scene fallback for uncertain ownership.
This closes the bounded comparison; no further variants.

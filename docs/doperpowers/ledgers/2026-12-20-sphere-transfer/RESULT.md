# Curved transfer: carry the spatial method, not the bar sweep

**Fresh contour discovery, area and one normal lookup at the
covered centroid worked on these isolated sphere cuts.** The
lower-rim witness recovered eight blue codes. Both actively lit
pixels improved numerically but neither changed its rounded RGB.
Don't credit a visible highlight improvement, extrapolate a cost
win or assume that the same edges persist through the shutter.

The coordinator ran the [combined TU](study.cpp) at 396f3ce65 on
Linux CPU using [the specified recipe](README.md#coordinated-reproduction).
All controls passed. Raw receipt:
`2564e6265272851ac7aa4000700e462860322fe6:docs/doperpowers/ledgers/2026-12-20-sphere-transfer.counts`.
Only the original eight R15 poses and 192 reference midpoints.
These are selected mesh witnesses, not a whole-frame score or
native render. The failure control gets no isolated colour estimate.

## What actually changed

Maximum absolute sRGB component error in continuous 0–255 codes,
f32 at 320×180. First two columns compare at identical R15 times
against clipped, spatially integrated triangle light. The last
three compare against the same spatial rule on M192.

| pixel | fixed vs clip8 | region vs clip8 | fixed vs M192 | region vs M192 | clip8 vs M192 |
|---|---:|---:|---:|---:|---:|
| (173,138) | .205291 | .007500 | .529404 | .331614 | .324113 |
| (174,138) | .107694 | .006629 | .151374 | .050309 | .043680 |
| (181,148) | 8.214065 | <.000001 | 8.183168 | .030897 | .030897 |

- At (173,138) fixed and region both round to (213,182,150)
  versus (213,181,150). Even clip8 has that green discrepancy.
  At (174,138) all round to (246,225,195). The lit material
  changes response with the normal, but the emission and tone
  curve limit the observed difference here.
- At (181,148), the fixed fraction stays .5 on all poses while
  observed area declines from .777206 to .502045. The resulting
  lower rim is too dark: (238,210,177) instead of (242,217,185).
  The region arm matches all three M192 bytes, as independently
  predicted from the [prior coverage and film](RIM.md). This is
  a spatial error that **more time samples on the same lanes
  cannot repair**.
- At f31 (190,122) all eight poses have a sphere cut. The guard
  declined; an actual opening lane 2 hit wave draw 6 at axial
  depth 5.07192 before sphere draw 5 at 5.38161. It entered the
  wave's Y domain at depth 4.88679. Using sphere area as visible
  light would omit that foreground. Keep the full path there.

## What transferred

The numbers of directed edges over eight poses were both 1,312,
but the **identities** changed. There were 14 removals and 14
additions at f31, 10 and 10 at f32 across consecutive sampled
poses. The quad (94,21) triangles went from determinants
−.00017934 and −.00018096 to +.00047367 and +.00047748 in the
j=2→3 gap. The left meridian left the silhouette and the right
one joined. Equal counts are not a correspondence. Blindly
connecting these edges with the [bar flux rule](../2026-12-20-edge-time/README.md)
is not supported. A temporal reconstruction would have to handle
the birth and death of exposed pieces or decline them. No such
reconstruction was run here.

At (174,138) lane 1 N·V changed from .465411 to .208876 and
N·L from .295280 to .317314. At (173,138) some sampled
**shading** normals on geometrically front-facing triangles
even had N·V down to −.03945. Do not use face orientation to
infer the shader's view clamp. No centroid missed or required
fallback. Maximum area and first-moment disagreement with the
independent triangle route were <1.38e−14 and <8.05e−15.
Changing the spatial integration density moved the light by
<.0000031 code at both clocks. That does not bound temporal
error or prove exact integration.

## What it cost and where to stop

- Shared f32 geometry: 8,636 analytic signs, 14 narrowed facing
  tests, 1,312 directed edges, 2,196 pieces, 884 cut pixel-poses.
  The three witnesses used 17 cut poses; the remaining seven
  used 1,148 directed edge tests for centre winding. Still
  charge the full contour discovery, matrix/vertex work,
  clipping, guard, reductions and mesh setup, not just three
  centroid queries.
- Fixed light at the three admitted pixels: 2,188 triangle
  tests plus scene collection, 96 shades. Centroid arm: 1,901
  sphere BVH box visits, 1,190 triangle tests, 21 sphere and 20
  floor shades. Fewer shades need not be faster. The rejected
  frame also processed 8,669 signs, 20 narrowed facing tests,
  2,200 pieces and 888 cut pixel-poses in the diagnostic.
- Verification only: full contour extraction and directed-edge
  audit on both frames, negative scene ray, plus 5,414,400
  sphere face visits, 10,637 clips, 15,143 fan triangles and
  1,456,128 / 364,032 high / low light evaluations in the
  independent reference on the positives.

This closes the witness test. Use the spatial correction as a
candidate when a single visible smooth sheet and its backdrop
are certified and the normal lookup succeeds. The detector here
uses the sphere generator, and the support proof uses this shot.
Neither certifies arbitrary curved or intersecting geometry.
No new sampling rule, production rollout or timing claim.

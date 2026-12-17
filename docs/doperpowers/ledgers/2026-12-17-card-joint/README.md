# When exactly measured glyph area still leaks through a bar

This is an **alternate colour estimator**, not a change to K6.h, the
sampling preset or picking. Exact marginal areas cannot tell us the
visible ink. Put white ink in the left half of a black pixel. Put an
opaque black half-pixel strip either exactly over the ink or beside it.
The same two open samples by **count** and the same two marginal areas
give ¼ white, code 137, in both cases. The actual areas are zero and
½ (codes 0 and 188). Even replacing both areas with analytic values
does not fix that. A blocker between samples can also hide ink when
all four point tests pass.

Private CPU [probe](joint.cpp), [geometry](geometry.h) b87474eab,
authored, not yet verified. From an assigned Linux checkout:
`bash docs/doperpowers/ledgers/2026-12-17-card-joint/run.sh`.

## Experiment

Use the existing [F-coverage outlines](../../../../tests/reference/fixtures/f_coverage_glyphs.json)
([notice](../../../../tests/reference/fixtures/F-COVERAGE-GLYPHS-NOTICE.txt)).
One isolated glyph at a time, no typesetting, no asset copied. Use
the [W-3d](../../../../perf/tools/w3d/src/w3d.cpp) perspective camera,
orbit and Z-axis bar (x,y ±.02 m; z 0 to 3), and the saddle billboard's
centre (0,0,2.75), orientation and scale (.16 m per .683 em). Replace
the label by each of the 48 outlines, centred horizontally by its
control box. Slide it two outline units per frame across the bar; for
frame 7 + j, j=0…4, use offsets 2(j + k/16 − 2) at k=0…7, in units of
1/34 em. Direction of gaze and label axes follow the camera. This is a
crossing stress based on the shot, **not its text, materials or final
frames**. White display-linear ink and black elsewhere isolate
visibility from the other meshes, lighting and tone mapping.

The box intersects the card plane. Projecting the whole box would
count depth behind the card as occlusion. Clip the box to the half on
the camera side of the card first, then take the convex hull of the
remaining projected vertices. The footprint is independent of the
glyph. Check each sampled blocker decision at occupied pixels against
a camera ray intersected with the original box and stopped at the plane.
This construction needs a convex blocker with all vertices in front
of the near plane; it does not infer a hull from sample winners.

For the reference, flatten the cubic outlines first, project the
vertices and clip each contour to that foreground hull once. Rasterize
the original glyph and its hidden part separately using signed polygon
areas in unit squares. Difference gives visible ink. This assumes
consistent, unit-magnitude winding in the filled region. It is not a
general self-intersection or even-odd solution. Compare two subdivision
counts and inspect the range of the measured areas. The alternative
clips in the other order: start with current pixel ink and classify the
square by half-planes of the hull. Entirely behind or disjoint needs no
new area integral. At a partial blocker a full glyph uses the blocker
intersection alone; partial ink requires their joint intersection.
This compares two orders under the **same** polygon geometry, not
native spline or depth arithmetic. The model gives the scalar control
true projected footprint area, not first-order or half rounding.

## Arms, output and work

0. Total ink area × fraction of four standard samples passing opaque
   depth. Models the decorrelation in `tier1_card_build.slang`,
   not that shader's entire coverage, quad, shading or depth path.
1. Four point tests for the ink itself as well as the blocker.
2. Product of the two *continuous* marginal areas.
3. One exact ink integral per open sample's quarter-pixel quadrant.
4. Replay joint clipping only on a mixed four-sample blocker mask.
5. Conservative clip on the hull boundary, including zero-hit cases.
   Compare to the clip-before-raster reference.

Average **linear** values at the eight prescribed times, then encode
one sRGB8 channel. Report absolute peak, number differing by more than
one code, RMS error and adjacent changes of the signed error (RMS and
peak). Include every pixel in a fixed window per glyph, not just
changes: 8×24 at width 320 and 20×60 at 1920, aligned to integer
pixels around the projected baseline. No full-frame error statistic
or temporal convergence claim. Count the ordinary opening-pick proxy
separately (first sample open, whole ink ≥ 2⁻¹⁴), never using the
new colour masses to override its result.

Work counts are not times. `glyphVisits` and `rasterHidden` count
input vertices to polygon/half-plane operations, including row bands;
`preclip` counts clipping before binning. `eagerPixel` clips the pixel
ink at every nonempty position. `classify` counts square-corner tests,
`extraRare` the blocker/ink clip visits after classification,
`work4quarter` quadrant clip visits. A native method would still need
support discovery, current-pose transforms, the map, aperture metadata,
space for boundary work, and fallbacks. An empty point mask cannot
generally return before these tests. Geometry setup, memory overhead,
register pressure, shading, other transparent layers and native retries
are not priced here. No carrying a previous frame's visibility or IDs.

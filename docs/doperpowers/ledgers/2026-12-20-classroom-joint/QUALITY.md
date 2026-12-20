# Contiguous preview: where conditioning changes the picture

Private CPU discriminator. Hold the moving room, shutter poses,
point fields, packed overlay and transfer fixed. Change only how
each face's light is weighted and where on that face it is shaded.
The previous dispersed grid could compare single-pixel histories
but not neighbouring pixels along the same edge. This window is
fixed to x=[896,1076), y=[344,434), including the departure region.
It is neither a random sample nor a full HD render.

## [Two estimates](quality.cpp)

For A/B/C (lift 35/105/70), read COLD/FRESH1/FRESH2 directly.
Independently rebuild both displayed frames from all 16,200
addresses, even where the compact replay skipped work. Keep the
same original-colour Classroom 59 and 60, eight Mid8 poses paired
by index to illustration 200 and 201, and the same stock records.
These are relative phases, not a claim about shared absolute time.
No arrangement input, prior frame, damage mask or retained output
is used to select samples. The paired coral diagnostic is still
computed by the shared shader; this comparison uses **base RGB**.

* Whole shades the entire visible area of each 3D owner at its
  centroid, ignoring the spatial distribution of Screen ink.
* All uses the same visibility, but at every nonopaque Boundary
  step integrates the decoded directed discontinuities against
  the visible polygons. Shade each triangle at its transmitted
  centroid, weighting by measured transmission including sky.
  Do this even on a proved single-owner square or packed-clear
  cut. A visible Zero is a failure. A packed-opaque record still
  enters the run. Neither the entity nor the geometry changes
  the packed run partition.

The driver shares discovery between the two paths to isolate
weighting. It checks bitwise agreement when no visible Boundary
occurs and tests All against a backwards reduction of the same
light. Materialized All files permit a separate byte comparison
to retained compact results. These checks do **not** make All
a reference for true shutter motion or subpixel shading. Measures
below are differences between estimators. The independent lighting
probe asks a different question at fixed transmission.

## [Score definitions](quality-score.h)

Let D = **Whole − All**. Compute it separately in continuous
display codes, rounded endpoint RGB and display-linear Rec.709 Y.
Never round D. Each endpoint is one complete resolved shutter;
do not subtract intermediate per-pose display values.

* `A-200` etc: D. `A-jump`: D(201)−D(200), the difference
  between the two estimators' signed temporal jumps.
* `AB-200`: D(B,200)−D(A,200), likewise for 201, BC and AC.
  `AB-jump` is the change in jump discrepancy caused by that
  revision. It is not an estimate of A→B picture damage.
* `value` uses every member of the indicated slice; `dx`, `dy`
  take forward differences of that same signal over **valid**
  neighbours. No frame padding or column wrap. Full denominators
  are 16,200, 16,110 and 16,020. For jumps, dx and dy therefore
  measure changes of local contrast through time.
* `rms` = sqrt(RGB SSE / (3n)); `peak` is the largest absolute
  component, with signed value and absolute x,y,channel. For a
  spatial pair the coordinate denotes its left or upper member.
  A zero peak has no meaningful witness. `different` and `over1`
  count pixels or pairs with any nonzero rounded component or any
  absolute rounded component >1. `rmsByte` and `signedByte` use
  the rounded-endpoint signal. `rmsY` and `peakY` are linear, not
  delta-E or subjective visibility scores.
* `boundary` requires a visible Boundary; `mixed` requires at
  least two whole owner masses >1e−9 **at such a pose**. Neither
  test schedules the solve. `recordChange` includes the owner and
  exact bits of each ordered edge and weight; `fieldChange` tests
  just Type and those edge bits. A temporal, revision or spatial
  pair qualifies if **either** endpoint does. Slices overlap.
* `qualityComponents` counts four-connected groups of nonzero
  rounded value differences. The box covers the largest component,
  inclusive coordinates. This distinguishes an isolated byte flip
  from a contiguous changed contour; it is not a pass threshold.

## Coordinator staging

Source `a5b066b82` on `43fa21563`, files `quality.cpp` and
`quality-score.h`. Use the compact staging recipe, strict C++20
flags and the authenticated **window** exports. CLI: `quality COLD
FRESH1 FRESH2 OUTPUT_DIRECTORY` with the converted room on stdin.
Japanese Classroom by NovaZeeke via Benedikt Bitterli (CC BY 3.0):
retain the credited conversion, full licence and AgX notice.

Use a dedicated empty output directory. Twelve raw P6 files,
e.g. `B-200-all.ppm` and `B-200-whole.ppm`, unscaled and without
annotations. Header P6, 180 90, 255 on separate LF-terminated
lines, then RGB bytes, y increasing outside x increasing. Exclusive
create and read back every byte. Preserve the comparison receipt
through PASS or failure. Do not infer a production timing from
this diagnostic's geometry, independent shade or materialization
bills.

## Original moving-camera window

At assembled pin `73b013cd6`, [receipt](window.counts) in
`fba7efefe:docs/doperpowers/ledgers/2026-12-20-classroom-joint`,
the six Whole/All P6 pairs had identical hashes. The four B/C All
outputs also matched compact replay. **This view did not reveal
the high-contrast geometry question.** Across three revisions,
166,196 visible steps included 8,466 visible Boundary steps, but
only 119 of those had a second substantial 3D owner and the light
bills had no metal. A second ID need not imply different light.

| Version | Visible boundary / mixed steps | Jump RGB RMS | Jump peak | Peak dx / dy of jump |
|---|---:|---:|---:|---:|
| A | 2,688 / 22 | 1.33e−6 | 2.37e−5 | 2.37e−5 / 1.68e−5 |
| B | 3,571 / 69 | 1.43e−6 | 2.41e−5 | 3.29e−5 / 2.56e−5 |
| C | 2,207 / 28 | 1.32e−6 | 2.56e−5 | 3.54e−5 / 2.85e−5 |

All are full-window differences in display-code units. No
threshold was applied to select the crop. The next [proposed
fixed view](CHAIR-GLINT.md) targets the C-200 endpoint peak
(926,421), with the lighting and Screen stimulus unchanged.

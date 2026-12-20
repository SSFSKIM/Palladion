# What does whole-area fallback cost on stock overlays?

Measure the **picture change** caused by not representing backdrop
transmission beyond one effective line. Complex paint, a declined
one-edge certificate, and visible error are three different things.
Keep the actual ordered Screen output. This is a private CPU comparison
of alternative estimates at the same poses, not a change to four-point
I4, a device result, a timing or a claim about temporal convergence.

## Selection matters

At `510946e02` the [stock comparison](stock.cpp) kept only histories
with an isolated cut somewhere in the two exposures. There were
747 illustration and 69 zoom steps with no certificate and strictly
partial packed alpha. The 190 transitions containing them accounted
for 49.90% of the point-patch base jump SSE (139.273 out of 279.101),
but just 2 of 15 jumps wrong by more than one rounded level.
The worst illustration point jump at (1202,304) had **no** such
step. At the zoom peak (1263,312) only the third pose of the second
frame did. These are comparisons to a hybrid reference that itself
assumed independence at declined steps. They do not identify the
cause of an error. The previous study also excluded every site with
no certified step at all.

[The reader](film.h) checks the complete stratified sample of
16,200 coordinates per pair before admission to 3D. Retain a
history if **any** pose has an old certificate, strictly partial
packed alpha, a line, a complex or uncertain field, or zero
transmission with packed alpha below one. The retained population
is not a full frame or an unconditional sample; `never` means never
certified **among retained histories**. Always report the admission
count, exclusions and denominators. All 16 poses of retained sites
are compared. Screen frames 200/201 or 535/536 are paired by ordinal
pose with Classroom 59/60 at Mid8. These are relative phases, not
shared absolute times.

## [Estimators and controls](field.cpp)

Every compared picture uses the original eight half words per step,
including lane alphas for run equality. Neither a new annotation
nor an entity change forces a run boundary. Do not pool returning
states. Underlying 3D picks at frame opening are checked independently;
they do not override the supplied Screen owner. All methods normalize
per pose before the same display transfer.

* `point4`: the four nearest-hit samples and point weighting.
* `whole`: area and centroid of each whole visible face.
* `reduced`: use the decoded line and opacity to condition each
  face's mass and first moment, including sky. For anything else
  use whole area. No field cells, original certificate, high-order
  light, reduction scale or edit label select or weight candidates.
* `oldHigh`: use full high-order conditioned light only where the
  original wire certified a cut; otherwise use high-order whole
  light. This selector measures the previous blind spot. It is
  not a rerun of the old clipping implementation.
* `reducedHigh`: the same high-order selector for the new Line
  class. Because all positive constant transmission cancels, the
  remaining difference from the full reference on known fields
  isolates fallback at nontrivial unreduced poses, up to integration
  and representation precision. Compare the picture, not the
  difference of two independently rounded RMS figures.
* `fullCenter`: supply the centroid shader with the [oracle's
  actual transmitted moments](FIELDREF.md) even on complex fields.
  This diagnoses the potential of better geometric data. It is
  not an available cheap path. `low` checks the reference's fan
  quadrature sensitivity; `high` uses all cells and the backwards
  run reduction checked against streaming.

When a visible step lacks a field, or its known geometric
transmission is zero, **exclude that endpoint and any jump using
it**. A packed opaque step instead needs no backdrop, but remains
in the run. An uncertain reduction with a valid positive field
still gets the full reference. `zeroConflict` and `unknown`
exclusions can overlap within a history. No invented light or
silently shortened shutter. Disagreement between geometric and
packed transmission is measured, not corrected by replacing the
packed record.

## [Receipts](fieldscore.h)

- `filmAudit` describes the entire 2D sample. `fieldClass` counts
  retained poses. `previousPartial` partitions the original 747/69
  blind spots, `neverPartial` counts the corresponding steps found
  outside the old selection. Their Mixed subsets require more than
  one reference owner above 1e−9 whole area, including sky, and a
  valid positive visible pose. Mixed is diagnostic, never a gate.
  A single owner can have varying radiance. Packed-clear geometric
  cuts are not counted as partial, but still receive conditioning.
- `fieldGroup` gives eligible and valid populations. `previousJump`
  and `neverJump` partition all retained pairs. A second disjoint
  partition uses visible poses only: uncertainty first, then complex,
  then one or more lines, else constant. Other slices overlap.
  `newLineJump` includes any visible line outside old certification.
  Witness masks are old certificate, uncertified packed partial,
  visible line, new line, visible complex, visible uncertainty and
  mixed, first left then right. RGB triples are rounded base and
  coral **image jumps**.
- `fieldScore` uses signed endpoint or jump errors, original, edited
  and edit-effect channels, with [unchanged byte rules](../2026-12-20-classroom-ink/compare.h).
  Pool SSE over 3 times the valid case-pixel count before taking the
  square root. Do not average RMS values or assign a mixed history's
  error to one pose without a paired comparison.
- All candidate geometry and lighting are charged before exclusions.
  The two discovery bills include actual 96-row band rectangles,
  intervening holes and repeated BVH traversal. Add the matching
  `fieldPaid` and light row, not the other alternatives. Point work
  and fallback are counted there, not in `inkRuns`, which measures
  the transfer on valid endpoints only. The full oracle, fullCenter
  and offline checks are diagnostics. The retained all-method exposure
  bundle is audit memory, not the payload of a renderer.

## Staging

[Japanese Classroom](../2026-12-20-classroom-ink/README.md) by NovaZeeke,
Mitsuba conversion by Benedikt Bitterli, CC BY 3.0. Keep the credited
fixture, full licence and AgX notice. Use the prior private classroom
staging recipe with the joint directory and
`perf/pq_shot/transmission.h` from `50fac8dea`. Overlay `field.cpp`,
`fieldscore.h` and `fieldref.h` from `faa8a8740` (corrected reference
`0b66cf685`). Compile `field.cpp` with the same C++20 flags; one binary
film file per invocation, converted classroom stream on stdin. Keep
all output including exclusions and the final PASS or failure.

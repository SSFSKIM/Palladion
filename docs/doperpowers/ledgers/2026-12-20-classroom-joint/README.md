# Mixed 2D and 3D: what to carry through the shutter

For [undo and redo without rendering again](RETURN.md), compare
the retained cost of a reversible edit with keeping all versions.
The dense case is much closer than the dispersed case.

For the [display-ready revision](OPAQUE.md), separate covered
exposures from mixed poses before constructing any geometry arrays.
The measured result includes both rounded pictures and opening tags.

For a wider population, start with [dispersed and contiguous stock
replay](SCATTER.md). The large view-cache gain on the narrow panel
does **not** transfer to either of those inputs.

For the [mixed viewer's full-versus-delta decision](PANEL-STUDY.md),
measure it separately from reuse of the view transform. The
[paired crops](PANEL-STUDY.md#alternative-only-inspect-the-narrow-bands-cost-and-picture)
also show the cost of a separate experimental resolve.

**For the fixed-rate reflection jump**, see [the subpixel trajectory test](PARALLAX-EDITS.md#a-fixed-rate-discontinuity-on-a-real-trajectory).
The comparison changes one overlay run boundary without changing
the shutter rate. No production resolve rule has changed.

**For a cold request, start with the [interactive moving-eye panel](PARALLAX-QUALITY.md#an-interactive-panel-from-a-cold-request).**
It delivers the two eight-sample previews and tagged frame-start
picks before evaluating the remaining colour poses. The 24-sample
final reuses the centre lighting. This is exact for the two chosen
midpoint schedules; [integrating a reflection within a pixel](PARALLAX-QUALITY.md#integrating-a-moving-glint-within-a-pixel)
is a separate quality choice.

For the underlying visibility test, see the [full direct comparison](DIRECT.md#all-site-result-and-price).
The [same packed overlay can require different backdrop colour](../2026-12-20-screen-edge.md).
Keep the ordered stock words and owner for colour, run boundaries
and picking; transmit discontinuities of the fraction of light that
survives the paint. The private CPU candidate uses that extra input
to find the visible area and first moments of each surface, including
sky. It finished both exposures before opening the reference.

At `5ee3e016c`, all 518,400 sampled pose records agreed with the
independent classification. Compared with the complete transmission
reference, whole-face averaging without conditioning changed 43 of
32,400 rounded picture transitions. Integrating the discontinuities
changed none. This is one location per 128 pixels, two pairs with
the same 3D camera path, flat materials, no shadows or textures.
It does **not** establish native parity, speed, temporal convergence,
or a reason to change the identity of existing renders.

For **full-frame Screen editing** use a separate comparison:
[preview then refine](REFINE.md#compare-each-new-sample-to-its-own-preview-pose)
versus [final only](REFINE.md#what-exact-refinement-costs).
Both preserve *their chosen* midpoint clocks. On a trajectory edit,
[repair from each matching old rate](LIFT24.md) and send the
recipient a correction using the **new preview inside the damage**
and the **old final outside it**. Colour equivalence never certifies
the opening pick. These Screen trials use a fixed backdrop, so do
not infer reuse of 3D light or transmission from them.

| Question | Evidence |
|---|---|
| How much can one geometric cut explain? | [Analytic crop](RESULT.md), [stock subset](STOCK.md), [where a single line loses](TRANSMISSION.md) |
| Can it work without a full paint partition? | [Direct source](../../../../perf/pq_shot/source_edges.md), [actual packet bytes](../../../../perf/c11/pq_incremental/n1/beam_wire.md), [cold playback](direct.counts) |
| Which work shrinks, and which grows? | [Rank versus bands](RANK.md), [deferred apertures](SELECT.md), [per-pose reuse costs](LIGHT-REUSE.md) |
| What still fails at lower precision? | [Signed clipping](INTEGRAL.md), [collapsed masks and escalation](SECTOR.md) |
| What changes when only the animation changes? | [Colour revisions](../2026-12-20-ink-regions.md), [trajectory repair](../2026-12-21-lift-rows.md), [preview, final and clicks](LIFT24.md), [mixed scene](REVISION.md) |
| Does moving the backdrop to shutter midpoints suffice? | [Sensor motion](TIME-QUALITY.md), [moving eye and disocclusion](PARALLAX-QUALITY.md), [camera-path discovery](PARALLAX-QUALITY.md#discover-candidates-over-the-eye-path), [exact moving-view light](PARALLAX-QUALITY.md#what-can-stay-fixed-while-the-eye-moves), [sampling versus nonlinear grouping](PHASE.md), [packet](../../../../perf/c11/pq_incremental/n1/beam_time.md) |
| Can cold selection save work before a first edit? | [Panel](PREVIEW.md#cold-close-up-before-the-first-edit), [exact packets](panel.counts) |
| Can a pan avoid paying again for the overlap? | [Pan and indexed storage](PREVIEW.md#moving-the-read-window-not-the-camera) |
| Can a preview improve without repeating its eight instants? | [Exact refinement vs final only](REFINE.md#what-exact-refinement-costs), [own centre pose](REFINE.md#compare-each-new-sample-to-its-own-preview-pose), [moving 3D eye](PARALLAX-QUALITY.md#refine-the-moving-scene-without-reshading-the-preview), [pilot before side evaluation](PARALLAX-QUALITY.md#finish-both-previews-before-complementary-realization), [full-resolution comparison](refine.png) |
| Does motion improve across six consecutive exposures? | [Temporal errors and reversals](HOLDOUT.md#does-the-improvement-last-beyond-one-frame-change) |
| Can sixteen samples need fewer resolves than eight? | [Selected lanes and source events](SKIP.md), [exact cubic work](SKIP.md#exact-preparation-reuse-inside-a-moving-stroke), [compact strip order](SKIP.md#compact-strip-proofs), [clock policy](CLOCKS.md) |
| What survives beyond the 3D glint? | [Full-frame shutter holdouts](HOLDOUT.md), [metric definitions](../../../../perf/c11/pq_incremental/n1/holdout_score.md) |
| Which representation fits a close-up vs a dispersed preview? | [Selection and reproduction](PREVIEW.md), [dense visibility](RIBBON.md), [static light curvature](CENTROID.md), [moving glint](PARALLAX-QUALITY.md#integrating-a-moving-glint-within-a-pixel) |
| What if the editor changes it again? | [Four resident frames](LIFT24.md#four-frames-resident-together), [one decoded viewer](LIFT24.md#scrub-with-one-decoded-viewer), [offscreen edits](LIFT24.md#update-a-parked-window-without-decoding-an-image), [moving-eye edits and delivery](PARALLAX-EDITS.md), [mixed-scene state](COMPACT.md), [skipping a superseded preview](COALESCE.md), [continuous window](QUALITY.md) |

## How far these results transfer

These are private test targets. The full-frame and pan measurements
used package schema **33** on this branch. At main `f7e248e16`, the
same three scene files, snapshot schema, frame realizer, stroke,
flatten, overlay and resolve sources were unchanged, but the SDK
and evaluator had moved to package schema **34**. Rebuild inputs
and establish new identities there; do not copy package pins across
versions. None of these results qualifies the native Metal or Vulkan
paths, or changes the legacy shutter. The [display-only shape
trial](SKIP.md#sharing-a-shape-when-its-placement-changes) is in
particular a different rendering policy, not a transparent cache.

## Why the first full run was rejected

The [first comparison](direct-dispute.counts) had the right rounded
pictures but the wrong surface partition at 174 poses. [Removing
all overlay input](owners.cpp) reproduced 174 disagreements in 259,200
site-poses. The [witness pairs](owner-dispute.counts) include different
triangles at exactly the same Y, and opposite windings at the same X.
A reciprocal-depth plane computed with an area factor or fitted through
rounded projected depths could order them differently. The change at
`d5e340825` uses the common axis coordinate when all three original
vertices agree exactly. One solver uses a world-space reciprocal
vector; the other evaluates the camera equation. Both retain separate
apertures, source order on ties, and original face IDs. No epsilon
merges nearby surfaces. The paint-free check then reported zero
disagreements, including independent checks for reversed winding
and for a displaced plane staying distinct. The [fresh direct
run](direct.counts) compared all 390,715 visible steps. This is not
a general coplanarity test for oblique polygons.

## Original crop discriminator

The rest of this page describes the precursor test at `6065653b8`,
not the later layout-independent solver or the full direct runner.
Use the respective source pin when reproducing historical counts.

Private CPU study. Keep the [frozen classroom shot, moving Screen
edge, Mid8 poses and colour transfer](../2026-12-20-classroom-ink/README.md).
The last packed comparison still passed analytic geometry to the
backdrop. Here the [consumer](consume.h) gets its Screen data
only from the coordinator's decoded records: packed colour, alpha,
four point alphas, an optional oriented local line and opacity.
No target mask, original trajectory, per-face oracle or lane-ID
test chooses where to refine. The alternative area estimators
change the picture; this is **not** four-point parity, a change
to I4, an implementation in the engine or a timing result.

Japanese Classroom by NovaZeeke via Benedikt Bitterli, CC BY 3.0.
Keep the credited conversion, full modification and licence notice,
and AgX colour data with its notice.

## One bill per alternative

One case = one normal × sense × opacity combination, both frames.
All pay the underlying four opening pick queries at every pixel
before Screen (not the final overlay ID), packed records and one
maximal-run reducer apiece. Even a packed opaque step enters the
run, but no candidate pays to shade behind it. There is no history
or assumption that a matching Screen state implies matching
geometry or light. Each candidate shades from scratch, including
the point path of the hybrid. No post-hoc selection of already
computed point results.

| Method | Colour geometry to charge | Shade |
|---|---|---|
| point4 | Point rays only | Four point hits at every nonopaque step, including lanes of zero weight |
| patch | Sparse discovery on nonopaque geometric cuts **plus** remaining point rays | Replace four hits only on cuts not proved single-owner |
| area | Separate discovery on every nonopaque step, no ink planes | Whole visible triangle centroids |
| overlap | Fused discovery on every nonopaque step | As area except transmit on cuts not proved single-owner |
| move | Same fused discovery as overlap | Transmit on **every** nonopaque geometric cut |

Only patch, overlap and move need the extra Screen payload. The
harness decodes once for the comparison. Count one link per case
and frame for a sidecar path, not per method in a sum. All links
are built afresh even though the motion repeats exactly across
frames. The wire holds a record at every step; the CPU consumer
also materializes one pose of decoded rows. The sparse rank index,
dictionary and addresses are not implicit in packed alpha. An
edge rounded clear **still** requests geometry. Only an alpha of
one hides the entire result of the backdrop calculation.

For [discovery](SPARSE.md), charge `jointDiscovery` map scans and
compaction plus the following `sparse*` block once. The overlap
block belongs to either fused alternative. Both pay the closed
form for proved single-owner cuts, even if the centroid shift
is not used. Patch also pays this work. Unknowns include false
positives: the solver may find only one owner after subtraction.
No patch is triggered by a point weight bailout or by an edit.
Different request rectangles can admit different conservative
supersets. A rival can defeat a single-owner proof even when its
aperture is empty. Therefore sparse and fused may choose different
shades for a **single** owner. Neither may skip any second owner
found by the other route, the area baseline or the projected
reference. This checks all retained positive owners, including
ones below the diagnostic threshold. The projected partition
itself has a 1e−14 clipping cutoff. The two fixed request layouts
are part of the experiment: changing batching without changing
the render identity would require a layout-independent rule.

Charge `jointPaid` rays, BVH work, moment inputs and the associated
`light` row (calls include sky, baseShades exclude it). Add
`inkRuns` including original and revised views. These are distinct
operations, not interchangeable units of time. Peak payloads
are per structure, not a process high-water mark. The controls
and comparison harness are not charged to a candidate.

For each transmitted triangle, combine raw masses and first moments
of the outside and (1−opacity) times the inside, shade at their
combined centroid, normalize by **total transmitted area including
sky**, then feed the pose to the run. Do not use 1−packed alpha.
No cap on shades per step. A single-owner proof excludes ownership
covariance, not gradients. [Ramp control](checks.h): even on one
triangle, opaque ink covering x≤¼ moves the mean of L=x from ½ to
⅝. Compare overlap to move for that approximation, and area to
overlap for the cost of ignoring mixed-owner correlation. Compare
point4 to patch separately: both retain point sampling away from
the mixed cuts. Residual errors in an edge pixel can come from
**other shutter steps** of that pixel.

## Independent checks and error rows

[Frame audit](frame.h) evaluates the original uncompressed plane
over a separate projected depth partition for **all** pixels and
poses, including skipped ones. It integrates the clipped fans at
12 and three points, normalizes by the analytic transmitted CDF,
reconstructs the packed record independently of the decoder and
checks a backwards offline reference reducer against the stream.
The reference shares the lighting, transfer model and coverage-byte
packing rule, not the candidate's geometry, scheduling or area
denominator. `low` measures quadrature sensitivity; `independentHigh`
more accurately integrates the unconditioned distribution.
This is not a test of continuous shutter convergence.

- Compare candidate whole and split masses and first moments
  per source face including sky. Check transmitted denominators
  against the CDF, including rounded-clear rows separately.
- `jointStates`: partial geometric records include saturated ones.
  Of visible cuts, `mixed` counts multiple reference owners of
  whole mass >1e−9, `equalIDsMixed` those with all four point IDs
  equal, `unseen` those where any such owner has no point hit.
  These diagnostics never gate admission. `candidateMixed` is
  the union of multi-owner candidate wholes. `jointRoute` counts
  actual replacements per route. `sparseOnly` and `fusedOnly`
  count steps where just that route refused the shortcut;
  `jointDecision` shows first witnesses. `jointSupport` compares visible-cut
  normalized eraser mass (presence threshold 1e−9) and scene weight.
- [Scores](report.h) use the [same signed error and byte
  rules](../2026-12-20-classroom-ink/compare.h). Pool SSE and
  divide by 3×total case-pixels before taking the square root.
  `jump` includes the entire crop. `edgeJump` means at least one
  partial pose; `patchJump` and `fusedJump` mean at least one
  replacement by the corresponding route at either endpoint.
  `sparseOnlyJump` and `fusedOnlyJump` require a disagreement
  in the indicated direction in at least one pose. `unseenJump`
  requires a missed-owner step.
  `overlapJump` retains the **eraser** overlap slice of the original
  study, not the trigger of the method named overlap. Slices overlap.
  Witness masks index the eight poses; RGB triples are rounded edit
  effects (coral minus base), not the colour of the pixel.
- The [two-ink diagnostic](MULTI.md) is a separate analytic test
  with its own discovery, retained states, work and reference; it
  does not go through the one-line representation.

## Reproduction by the coordinator

Use assembled pin `6065653b8` (`1211d6338` plus the decision
audit in `frame.h` and `report.h` from `b3e7c44be`).
The original integration incorrectly required sparse and fused
proof decisions to match and stopped at f59. The corrected
consumer includes `63112099e` sparse and `3b92c60ea` multi; the
coordinator supplies `link.h` from `12f244a6d`. Follow the
[ink staging recipe](../2026-12-20-classroom-ink/README.md)
including the asset archive from `01fd2283d`, adding `"$p-joint"`
to the source archive. Compile `"$p-joint/study.cpp"` instead with
the same C++20 flags. Run once, **no arguments**, on the converted
scene stream. Keep full stdout through `PASS joint`.

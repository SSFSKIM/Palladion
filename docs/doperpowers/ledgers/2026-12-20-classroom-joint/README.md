# Which pixels pay for a joint edge?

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

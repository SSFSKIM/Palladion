# One-sample cubic certificate, after the expression program

[Expression fields](driver.md) still have to write every point. On
the same four paired jobs, do we actually need to solve each stroke
curve for interior samples when the control points are new? An animation
program can emit nearly evenly spaced handles every instant, even when
the resulting stroke never repeats. This probe doesn't rely on provenance:
recognize the sufficient property on the **actual** final cubic after
all path operations, composition, device rounding and closure snaps.
It is an independent second intervention, not cumulative with driver.

## Exact cut

The private executable makes one change to the pinned stroker's
polylines: on an admitted piece, don't call the centreline flattener.
Keep both true endpoint tangents, smoothness tests, caps, joins, offsets,
crossing fixes, duplicate handling, orientation and outline emission.
This is **not** replacing a cubic by a Line verb: even tiny bends can
change a join. See [piece.h](piece.h) and [the pinned build](targets.cmake).
The caller inserts only the returned samples *except the last*, then
always uses the original endpoint. One sample thus has no observable
effect inside this caller.

For the fixed tolerance .05f, width in (0,16] device pixels, coordinates
within ±16384 and four control points q, let h be the three consecutive
legs. Require a component of h0 of magnitude ≥1/2. Require both second
differences h1-h0 and h2-h1 bounded by 1/128 componentwise. Why sufficient
for the **existing numerical algorithm**, not an error budget for a new one:

* At any candidate t in (0,1) the cubic derivative divided by three is
  a convex combination of the legs. One component has constant sign
  and magnitude ≥.484375. The stroker's cusp threshold is at most
  2^-46 × 46341, below 7e-10. No accepted root, including near-cusps.
* With no cusp, splitting at 1 to extract the complete curve does not
  materially change those bounds. Conservatively allow 1e-8 absolute
  error per component in the above polynomial, legs or second differences:
  binary64 starts with exact binary32 values; at 32768 even a subtraction
  rounds by <1e-11, the split is three levels of a+(b-a)×1 and the
  derivative test uses the quadratic in Horner form. Even propagating
  errors with absolute coefficients (3 per level in the split) stays
  within that allowance.
* The larger second difference has norm <.0111. Its step factor
  .75 × .0111 / .025 is <.34; the square root rounds up to at most
  one step. A zero step uses the same one-sample branch. For adjacent
  legs u,v, 1-cos(angle) ≤ |u-v|²/(2|u||v|) <.00027. That is well
  below the tightest split boundary .025/8, with normal magnitudes
  bounded away from zero. No tangent split, no depth or sample limit.
  Collinearity snaps on the discarded final sample cannot change this.

A refusal runs the complete stock path and is billed both the guard
and the original work. None of these tests is a picture threshold.

## Where this helps

Rerun [novel](novel.md) with the private overlay calling both strokers
and feeding the candidate downstream. The final outlines (verbs and all
float bits) matched on all 138,437 submitted strokes, 61,496,001 output
points, **before** credit for any cache. Pair each list's expansion order
with the direct arm's original hit decisions, including failed attempts;
require identical output sizes, full list consumption and all four
archived arms (including separate flat counters), keys and packages.
No permission to infer the output from the last position.

[Receipts](piece.tsv), original + edit combined. Counts below are
centreline flattener calls, not outline segments, elapsed work or pixels.
Each arm excludes whole-product hits *before* charging the certificate.

| Placed-stroke cache | Wave passes / probes | Other three passes / probes | All original calls | Remaining |
|---|---:|---:|---:|---:|
| None | 4,579,362 / 4,579,382 | 68,363 / 602,621 | 5,183,881 | 536,156 |
| Optimistic recent | 4,104,327 / 4,104,347 | 1,853 / 480,839 | 4,586,614 | 480,434 |
| 8 MiB reset | 3,501,306 / 3,501,326 | 1,834 / 155,172 | 3,657,926 | 154,786 |
| First encounter only | 3,441,906 / 3,441,926 | 1,834 / 155,172 | 3,598,526 | 154,786 |

A curve is a nondegenerate quadratic or cubic reaching this caller;
probes are its cubics in the width and tolerance domain. Complete counts
strokes with at least one such curve and every curve certified. A fixed
eligibility check per stroke, a branch per curve and, per probe, at most
eight coordinate bounds, a dominant-axis check and four scalar second
differences. No square root or dynamic storage needed for the certificate.
Reference execution, history simulation and the per-list vector matching
counters to the original draw indices are diagnostic only. No lower
charge for generic work such as the input transform or seam decisions.

**Specialize structural runs, not every path.** With the bounded cache
6,879 of 6,903 wave strokes were complete, yet 19,176,397 outline
points still have to be emitted. In the three other shots only 1.2% of
probes help, and rejected curves can require far more than a single
sample. Even on the wave this is evidence about call structure, not a
latency prediction. One route beyond this ceiling is to consume the
certified open stroke directly in paint order without materializing and
then reversing its centreline or passing a second path through flatten.
The joins and their winding remain mandatory.

## Reproduction

Same private pairs, Linux CPU-only setup and limits as [driver](driver.md),
build target pq-piece. Only this instrumented target runs the cut; the
ordinary pq-novel still binds the unmodified library. No shipping changes.

```bash
set -e -o pipefail
p=perf/c11/pq_incremental
exe=build/release/bin/pq-piece
"$exe" --controls
for n in standing_wave tetrahedron physics camera_pixels; do
  "$exe" "$r/input/$n.pldn" "$r/edits/$n-edit.pldn" > "$r/piece-$n.log"
done
python3 -I -B "$p/piece.py" "$r" | cmp - "$p/piece.tsv"
```

The initial no-skip implementation failed the bent-cubic check. Controls
also exercise a cusp, quadratic, large bend, unsupported width and
tolerance, and one float step either side of the three guard limits.

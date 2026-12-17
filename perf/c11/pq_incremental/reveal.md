# Reusing the middle of a moving stroke

Private CPU study. The input is a prepared immutable spline, a fixed
stroke style and an evaluator's **current pair of curve positions**.
No comparisons to rendered pixels, previous vertices, frame numbers
or labels. Either endpoint can jump. Think of the trim in
[projectile](../library/projectile/scene.py#L318), but the test below
uses generated curves, not that shot. No corpus prevalence claim.
The historical [geometry census](novel.tsv) left 883,580 stroke
points on the entire cold direct projectile job even with the 8 MiB
cache. That number includes all of its strokes; it is **not** a count
of trace points or an estimate of savings. The separate flask example
uses a pool of independently painted lines, not one such stroke.

Production feasibility would require preserving the identity of the
prepared source and the exact cut positions through to stroke assembly.
The current [scene writer](../../../cpp/scene/src/writer.cpp#L317)
can materialize a trail before this boundary; rebase, viewport cuts
and changing placement are not transparent to the proof. Don't recover
provenance from visual similarity or an index in a changing draw list.

## What survived the controls

**Use demand-built spans for long changing windows, not speculative
whole-stroke expansion.** 576 successive advancing trims of a
576-cubic trace cost 166,176 → 3,878 curve visits and 835,274 → 39,812
generated outline points, including cold starts. Requested allocation
bytes drop 150.3 → 26.9 MB even with the full output copy, but calls
**rise** 99,531 → 102,734. The 542 splices need five spans each, with
42,016 B retained. For 384 independent two-ended seeks into a mix of
lines, quadratics and cubics the counts are 119,297 → 2,844 curves and
10,791,620 → 224,526 points; 537,336 B retained.

* Short windows, two requests only, or a repeated interior knot on the
  generated polyline: no splices and no extra ordinary allocations. The
  eligibility scan still visits three knots in that last case.
* Same short visible front on a complicated source, 150 cuts: eager
  expansion generates **65,333** points vs 14,721 stock. The demand
  plan never solves the unseen tail: 12,621 points and 10,344 B retained
  vs 605,968 B eager. Not solving extra curves matters more than the
  apparent small number of extra curve calls.
* Fragmented seeks and later bridging cost 1,898 span visits on 64
  splices, and allocation calls more than double (7,361 → 16,045).
  A 2,400-curve over-budget case pays for one failed attempt and then
  stays fresh (133.3 → 159.0 MB requested). A policy keyed only by
  hit rate or work in curves misses both risks.
* A doubled initial knot like [StepTrail](../../../cpp/eval/include/palladion/eval/trail.h#L7)
  defeated the initial guard. Curve zero is never an interior pair in
  demand mode. Keeping that degenerate curve in the head window makes
  2,234 of 2,300 sliding cuts splice (204,860 → 10,712 curves). These
  are spline queries shaped like expiry and four shutter positions,
  not a test of StepTrail's actual sampling or resource path.

Controls also compare 27,648 trims across caps, joins, implicit closes,
cusps, reversals and tiny residues, 101 arc-length queries, a rounded
line-end witness and zero width. The zero-width control caught a byte
mismatch before guarding positive widths. Ordinary width and fixed
style are required. All comparisons passed on the final driver.

## Why a pair and not a curve?

For a single open subpath, the stock [stroker](../../../cpp/curve/src/stroke.cpp)
first walks left offsets, then left offsets of the reversed polyline.
A join can **retract** the last point of the incoming step. Even where
the centreline doesn't bend, forgetting a true tangent can change the
next join. Cutting at the curve endpoint and pasting two separately
capped strokes is not the same operation.

Mark a seam just **before** the first step of a curve, *after* any
join. A step emits its own arrival before a join can retract a point.
Even a crossing that emits the extra winding correction only appends
points. On an open side the last step also emits its arrival. Thus all
steps of whole curve i, including the join to i+1, have immutable output
between consecutive seams:

* Each flattener invocation uses only its control points, radius and
  tolerance. A curve with distinct narrowed endpoints advances by at
  least one step. Duplicate samples at a shared vertex can merge, but
  the leaving tangent is the outgoing one and the arriving tangent
  comes from the incoming curve. No flag at the starting knot enters
  the first step. At its **end**, smoothness, cusp, half-length tests,
  crossing corrections and the first outgoing step all belong to the
  pair. Neither neighbouring curve can affect them through a whole
  curve that advances.
* In reverse the pair owns i+1 through the join to i. Same argument;
  the original subpath's two caps are not in these intervals.
* For a cut through curves a and b, generate two short open windows
  [partial a, whole a+1] and [whole b−1, partial b]. Keep the head up
  to its first forward step of a+1 and from its first reverse step of
  a+1. Keep the tail from the first forward step of b−1 up to its first
  reverse step of b−1. Between them take the forward and then reverse
  runs of whole **pairs** indexed [a+1,b−1). The outline still closes
  once. When a partial collapses, the window itself resolves its cap,
  including the case of a missing step.

This is for finite, ordinary, in-range inputs, identity placement (local,
scene and device units coincide), tolerance .05, fixed style, no dash,
no warp, no explicit closure, one nonempty source subpath. No unbounded
or extreme-coordinate robustness claim. Guard actual scene-unit endpoint
closure with the stock predicate before splicing: it can add a closing
segment or snap handles. Also compare the narrowed end of partial a to
the start of a+1: for a line, p0 + (p1−p0) can lose p1. Reject zero
coordinates at whole ends to exclude a signed-zero substitution there.
The last partial uses its **controls after the start**; as in extract,
its start point is the actual end of b−1. Neither auxiliary window asks
for automatic closure. The test records a full Path (including all
copies) and checks every verb and point byte against independent
Spline::extract → to_path → stroke_draw. A byte-identical outline
provides the same downstream input; no raster test or GPU timing here.

## Bounds and charges

Wait for at least two eligible visits and at least a source's worth
of prior eligible curve requests. Require at least six curves in the
current span, at most 4096 in the source. Scan source knots once, even
the unused part. Maintain a sorted list of discovered pair intervals.
Generate each missing interval of k pairs from k+1 whole curves. Store
the reverse outputs backwards so a growing prefix appends on both sides
without inserting at the front. Adjacent physical runs coalesce only
when they also abut in source order. Binary searches, visits, vector
growth, interval shifts and output materialization are real work.

Each discovered pair participates in at most two whole-curve charges
over the life of the plan (sum k+1 ≤ 2 × sum k), plus four curves per
successful splice. A rejected build is charged, disables further builds,
and also pays fresh. This bounds **curve counts**, not adaptive step
counts, generated points, scratch or time. The 1 MiB cap applies to
the retained Book and its vector capacities after admission, not peak
transients; an oversized tape is constructed before rejection. One
plan per test, no global sharing. Retain the input spline in both arms.

[Table](reveal.tsv): `fresh_curves` and `curves` count requested curves
(including lines, duplicate calls, compilation and fallback);
`fresh_points` and `generated` count outline points, not samples or output
writes. The latter charges even discarded window caps and rejected
builds. `borrowed` counts all output points taken from the book including
newly built ones, **not** how many were avoided. `splices` counts successful
requests. `bytes` is book high water after accepted growth; `builds`
counts missing intervals attempted. `closed` and `refused` are closure and
other post-admission refusals; `scanned` charges the initial eligibility
walk. `spans` counts put operations and `probes` interval searches and
visits. The final four columns count ordinary operator-new requests and
requested bytes in a separate stock call and the candidate. Both include
the full output Path. Not peak memory, RSS, all malloc traffic or timing.
Exclude generating the query positions, the input spline, comparisons
and harness output. Positions use the same prepared-spline conventions
on both arms. No price beyond this stroke: e.g. Worker geometry hashing,
parent placement, active draw tests, the next flattener, support, masks,
picking and actual presentation aren't removed.

Reproduce on Linux at this private pin from the tree root, using only
the standalone CPU driver. `reveal.sh` checks the stroker SHA, adds
offset observers to a renamed test copy in build/ and links stock
sources separately with contraction off. Standard allocation counts
are toolchain-specific.

```bash
set -e -o pipefail
bash perf/c11/pq_incremental/reveal.sh
build/reveal | cmp - perf/c11/pq_incremental/reveal.tsv
```

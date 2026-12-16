# Offset joins to compact edges without an intermediate path

A new private experiment with the **ordinary** centreline solver. Not a
rerun with the [one-sample shortcut](piece.md) enabled. A moving stroke
can produce different coordinates everywhere in every frame and still
admit this cut. The observation is about the program that emits offset
vertices: its only retraction replaces the most recent one, immediately.
The consumer of a device stroke is an identity-transformed polygon fill.

[The sink](emit.inc) keeps two binary64 points until a contour has
three vertices. Before that the entire contour can disappear. From the
third on, commit everything except the most recent vertex. An inner
join that trims the preceding segment **replaces** that pending point.
Flush the final vertex and closing edge explicitly, including for an
open centreline (after the reversed side and the last cap). Geometric
work upstream, including reversing the polyline, is unmodified.

Narrow only committed vertices; check finite as the stock flush does.
Apply the same binary32 identity affine as flatten, including its signed
zero behavior. Include even repeated vertices in the bounds; omit zero
segments, recording the starting segment index only when a contour really
has an edge. Store endpoints, including a new origin per nonempty contour.
Edge i starts at i plus the number of earlier contours. One contour
needs no search. For multiple contours the [probe](drain.h) uses an
upper bound on starts for **each random lookup**. That isn't free, and
the final endpoint cannot be shared between different contours. A
collapsed connection with incompatible bits would abort the experiment,
not silently substitute an endpoint.

Unlike the reference there is neither a full double output contour
nor a float Path with verb and point arrays on the candidate side.
This changes the edge representation. The experiment compares the
result at that boundary; the harness then returns the stock Path for
the existing control's damage selection and assembly. No claim that a
production row consumer, encoder or six-frame delivery uses this sink.
The packed vectors are owned values and need no FrameDescription or
scratch pin once complete. All existing input, geometry, centreline,
reversal, and consumer lifetimes remain outside this comparison.

## Controls

The materializing baseline first failed the control requiring the
two inner-join replacements. In addition to that open turn, exercise
120 moving and returning positions across cap/join combinations on an
open wave, a mixed multi-contour shape with a snapped seam, dot,
closed reversal and quadratic/cubic pieces, plus a subpixel collapsed
shape. The oracle is library stroke_draw then library flatten, not
the privately generated body. Compare bounds, all contour offsets,
count, and every endpoint bit retrieved by edge index. No raw image
or floating tolerance is used for acceptance.

## Measured paired boundary

[Full ledger](drain.tsv), 4 selected 1080 pairs, both phases. The
3,240 generated strokes also matched on 2,303,928 segments, including
646,326 last-point replacements and 5,760 collapses. The four actual
paired jobs offered 138,437 strokes, 23,765 replacements, 192,089
collapses and contours as long as 3,598 vertices (a 57,568-byte
binary64 queue in payload alone versus two pending V2). Do not
attribute any reduction to the polyline or its reverse.

| Emitted on | Strokes | Segments | Path capacity | Segment capacity | Packed capacity |
|---|---:|---:|---:|---:|---:|
| All expanded | 138,437 | 61,303,912 | 759,498,272 | 1,346,182,432 | 680,735,392 |
| Ultimately used | 138,256 | 60,776,752 | 754,079,264 | 1,336,548,052 | 675,917,908 |
| Recent misses | 61,821 | 58,243,364 | 723,641,584 | 1,282,865,472 | 645,912,000 |
| 8 MiB stroke misses | 20,076 | 22,657,765 | 248,861,616 | 439,321,836 | 220,197,740 |
| First-seen stroke keys | 19,977 | 22,307,605 | 245,248,944 | 432,898,912 | 216,986,080 |

These are **sums of final dynamic vector capacities** over separate
products, including starts where applicable. Neither bandwidth, peak
memory nor allocator churn. No credit for scratch reuse in either
standalone flatten. The first row is eager on every attempt, versus a
stock path that can wait before flattening: the eager route makes
527,160 segments that never reach a row. The last three rows are
conditional on the *same* placed-stroke misses as [piece](piece.md),
not proposals to pay for simultaneously caching two representations.
The 8 MiB cache retained stock paths: changing its payload would
require new admission and eviction counts.

Charge a hypothetical six-frame hold separately: sum capacities plus
the per-product Path object or two vector headers and Bounds, all
expansions even on a failed attempt, resetting at multiples of six.
The largest such cohort across the jobs was 1,525,632 bytes path-only
vs 1,404,680 packed. On the wave, 890,400 vs 794,376. These are not
measured high-water bytes in the director's deferred-overlap delivery
fixture. They exclude fill data, spare outer slots, allocator overhead,
mapping, any cached products, oracle storage and the frame pins themselves.

## The consumer problem

36,031,565 eager segments were in multi-contour strokes. A binary search
at every random access to a compact edge is unattractive. The consumer
experiment instead numbers edges by their first **physical endpoint**.
Store each contour start as a point index (this adapter converts the
producer's logical starts in place). Leave one hole for the terminal
point at the end of every contour. Both bucket passes visit ranges
between consecutive starts, excluding that terminal point. Buckets and
pixel pieces retain physical addresses; two neighboring loads now work
for *every* edge. Single-arc testing already locates the containing
contour, so subtract one from its exclusive end before judging full
and cyclic runs. Without this correction the wrap control failed.
Fills take the stock representation.

[Crossing](address.h), [private source extraction](address.cmake),
[results](address.tsv). Stroke endpoints from the real sink survive
through final selection. Bind active draws by original draw index,
with a later full fallback replacing earlier partial attempts. The
harness uses maps, a stock shadow list for visibility, palette and
damage, and separate stock, sink and projection checks. This tests
the data crossing at the **row input**, not the removal of that list
from a delivery implementation. Charge those remaining needs in an
integration; the input transform, closure, prep and row order have
not vanished. In particular an outline with points but no surviving
segments need not be an empty path.

For every nonempty CPU program compare all packed contents against
the private LocalRows builder on the same selected list and increasing
cell IDs, including clear headers, paint order, offsets, commands, data,
complex bits and sample pattern. Use the full grid when dense. Both
arms assembled 6,333 programs (3,488 cold, 2,845 edit), 31,827,532
headers, 9,200,861 draw-row sweeps. The compact consumer took all
138,256 active strokes with 60,776,752 segments and 206,082 contours,
checked against the separate used ledger. 257,551,520 indexed pair
reads, including two bucket passes on intersecting draws and coverage
work. 17,156,946 stroke single-arc calls retained their contour search,
13,436,395 accepted. One serial producer. No timing or cross-backend
claim. Compare this form rather than a rank search per segment if
preparation traffic is on the critical path. It removes storage and
passes but still generates and consumes every required edge.

## Reproduction

Same four pairs, private Linux CPU setup and resource limits as
[piece](piece.md). Keep those logs through the comparison. Build targets
pq-drain and pq-address, with the same private CMake injection. The
reducers compare all prior transcript lines excluding only the other
experiment's diagnostics. Do not mix runs with different packages.

```bash
set -e -o pipefail
p=perf/c11/pq_incremental
for t in drain address; do
  exe=build/release/bin/pq-$t
  "$exe" --controls
  for n in standing_wave tetrahedron physics camera_pixels; do
    "$exe" "$r/input/$n.pldn" "$r/edits/$n-edit.pldn" > "$r/$t-$n.log"
  done
  python3 -I -B "$p/$t.py" "$r" | cmp - "$p/$t.tsv"
done
```

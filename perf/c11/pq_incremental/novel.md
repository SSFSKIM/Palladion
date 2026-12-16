# How much placed geometry is new after Worker selection?

Research scope: the [direct producer](worker_rows.md) at 6bf4d6202, not
the optional mask experiment. Count only work it actually sends to
expansion and flattening, including wasted expansion when a probe later
refuses. All variants get the same fresh cold production, same-position
hits and immediate holds. They do not alter the decision, command or
output. These are opportunity counts, **not** timings.

### Existing evidence and controls

* The [earlier P trial](expansion.md) kept one expanded base for six
  original timelines; unequal counts and too many changed slots forced
  full expansion. It did not test arbitrary earlier placements, retained
  segments or the residual selected lists of a Worker revision.
* N1's generated-geometry, narrow, cut and lattice memos, held records
  and upstream evaluator work are before this input. So is any benefit
  to generating a path once. The adapter PathCache (81b121ca5,
  cpp/render/overlay2d/src/adapter.cpp) keeps parsed PathData, **not**
  placed strokes or edges. Give every arm all local paths already parsed:
  no parse, resource access, Path32 generation or local fill-cache
  benefit enters the savings.
* The C0+ study (8ce960e44, spikes/tier0n/cpu) reuses a flattened item's
  segments and buckets when the same index has equal geometry. Its PDL
  draws already have expanded strokes. The 6–23% historical figure in
  the Tier 0 native findings is not a result on these shots. Here the
  comparison credits a stronger ideal: the last realized value at each
  original slot and, for edges, each selected-list slot. Give these
  lookups unlimited retention and the post-expansion path and placement
  for free, ignoring even fill-rule changes. No bucket, row or coverage
  savings are claimed on any arm.
* `recent` strengthens that slot control further with any value in
  the last nonempty working set of that stage, plus same-position
  duplicates. It resets at the job boundary. `direct` keeps the measured
  Worker work stream. `unique` is a separate pressure control: bypass
  every previously encountered description digest in the whole shot,
  even across jobs. It gives an idealized whole-product cache unlimited
  storage. Neither comparator is assigned a fictional measured price.

### Identity and price

Each cache lives in a fixed 1920×1080 one-step Hybrid64 context, standard
sample pattern, tolerance .05 and no floating-point contraction; keys are
never persisted across contexts. For each attempted expansion use N1's
`composed_draw` to recover the actual active header-dependent transform,
stroke suppression and width. BLAKE3-256 of geometry kind and verified
geometry hash, device affine, and stroke presence. For strokes include
the scene-unit map, device width, cap, join and miter limit. Stroke
closure depends on both scene units and device placement. No unproven
translation equivalence. Paint and entity do not affect geometry. Keep
activity decisions, current draw order, fill rule, paint and picks outside
the cache. Flatten only active draws as the stock builder does. The
producer still needs expanded paths for support, even on edge hits.

Stage units are **output points of expanded strokes** and **segments of
flattened active draws**. Calls, units and bytes have different meanings.
Count shape work exactly once per call, including a failed expansion
followed by dense preparation. The pre-expansion identity can be shared
with flattening, not with a different domain such as the colour witness.
Do not add the savings of the two stages as if one were elapsed time.

The bounded LRU holds real deep copies: verb and point arrays for strokes;
transformed control bounds, ordered segments and contour starts for
flattening. Include lengths. The allocator meters every live dynamic byte
of both index and recency nodes and the payload vectors, including capacity.
On eviction the copy is destroyed. Bypass an oversized entry. Every hit
is byte-compared with independently recomputed output, not just its key.
`small` and `bounded` are independent 1 and 8 MiB limits **per stage**,
reset on revision. `carried` is another 8 MiB per stage with both payloads
and recency retained across jobs; its cold insertions and copies count.
Peak includes the fixed cache object and within-phase live allocator
requests, including inherited data, not RSS. Allocator internals, transient
key and packing buffers, the regular builder, and verification-only ledgers
are separate. `copies` counts bytes inserted, not hit reads.

All result columns headed by a policy count **misses**, not hits, except
`gain` (hits beyond recent), `loss` (recent hits lost) and `intra`
(duplicates within a position). `compulsory` counts first occurrences of
the input key in the job with unlimited retention; `lifetime` those in
the combined two jobs. The independent `outputs` count uses the completed
output bytes, and is only a lower bound on novel work: distinct inputs
can yield identical output. No input decision sees these bytes.

### Driver and oracle

Build `pq-novel` using the [private CMake seam](README.md). Inputs as
in the [Worker study](description_inputs.tsv). Regenerated on the
CPU engineering lane via C11's suite at 1f71370a5, one private runtime
per build; the additional zoom variant is the independent edit in
91746e7e3:perf/c11/picture_pairs.md. This is a diagnostic on the same
single-step work selection, not part of the timing binary.

```sh
exe=build/release/bin/pq-novel
p=perf/c11/pq_incremental
"$exe" --controls
# For each NAME in description_inputs.tsv:
"$exe" "$r/input/$name.pldn" "$r/edits/$name-edit.pldn" > "$r/novel-$name.log"
# After every job exits zero:
python3 -I "$p/novel.py" "$r"
```

Use corresponding NAME.keys.gz arrays of ordered IR keys in edits.
Reject a mismatch of package hash, projected keys, frames, holds, routes,
expansion count, writes or segment denominator against the Worker replay.
Flatten the selected geometry with the production function, same view
guard, tolerance, contour starts and bounds. A returned hit must supply
all these values; it does not bypass bucketing or coverage. Recomputing
outputs on every call and comparing cached bytes is instrumentation,
not a proposed execution loop. Neither the book nor the position or
description-key classifiers consult any cache outcome.

### Results on one ordered stream

5a745e46f, [per shot](novel.tsv); run `novel.py --totals < novel.tsv`
with Python 3 for phase and combined counts (exclude the separate zoom
challenge). `resources` is the number of resource-backed references,
not resource loads. The initial reducer mistakenly compared requested
writes to the earlier intermediate grid. Physics caught that distinction
(497,885 vs 7,492,500); the corrected reduction checks the actual
`tiles` denominator. No raw replay changed. The raw-geometry-only key
failed the scene-map control. Effective placement, subpixel changes,
inherited width, changed paints and IDs, A→B→A with a slot shift, eviction,
oversize bypass and independently owned copies passed.

The **direct** rows across 16 shots count actual selected work, not
full frames. The table counts work still needed, in segments, with each
shot cold. A reset discards the cache at the revision boundary.

| Edge history | Original | Revision | Both |
|---|---:|---:|---:|
| Selected work, prior to geometry caching | 170,278,458 | 37,999,141 | 208,277,599 |
| Optimistic slot control | 81,279,681 | 28,839,828 | 110,119,509 |
| Stronger recent control | 77,920,052 | 28,674,793 | 106,594,845 |
| 1 MiB LRU, reset | 83,697,267 | 28,536,197 | 112,233,464 |
| 8 MiB LRU, reset | 58,121,618 | 13,442,252 | 71,563,870 |
| 8 MiB LRU, carried | 58,121,618 | 12,877,665 | 70,999,283 |
| Unlimited exact input keys, reset | 57,231,488 | 12,538,480 | 69,769,968 |
| Unlimited exact input keys, carried | 57,231,488 | 2,168,961 | 59,400,449 |
| Distinct completed edge payloads, reset (diagnostic) | 50,407,793 | 7,543,362 | 57,951,155 |

Even the unlimited whole-description control (`unique`) leaves 104,812,670
segments across both jobs under recent reuse, versus 71,563,870 at
8 MiB reset. This is not mostly a whole-picture cache effect. Nor is
carrying the small cache a substitute for an unlimited store.

Stroke expansion is a separate question. At 8 MiB reset, the remaining
calls go from 381,503 to 356,324 cold and 41,785 to 23,771 on revision
against recent, 423,288 to 380,095 combined. The expensive paths matter:
output points go from 60,503,375 to 40,602,743 cold and 27,463,556 to
11,581,108 on revision (87,966,931 to 52,183,851 combined). This is a
work proxy only; one point need not cost as much as another.

Within-position repetition is not the explanation: across both jobs the
recent comparator sees 351 such flat calls (146,407 segments) and 227
stroke calls (544,416 points). The flat comparator's post-expansion keys
can recognize identical shapes even when the cheap pre-expansion inputs
differ, so `loss` includes those cases, not just eviction.

The new key loop covers 1,744,851 cold and 150,683 revision expansions,
124,510,636 and 11,623,562 input bytes respectively. At 8 MiB reset, deep
copies into the edge cache cost 954,149,896 cold bytes and 216,637,184
revision bytes; stroke copies cost 371,549,396 and 104,644,325. The
two budgets together are 16 MiB **per producer**, in addition to the
support book. The complete measurement runs alternatives side by side,
not inside one 16 MiB allocation. Both jobs still pay the front end,
selection and row sweeps. Cache hits are verified, not timed.

**Concentration:** Physics alone saves 32,018,200 of 35,030,975 combined
segments against recent. Its edit needs 800,735 at 8 MiB but 14,826,943
at 1 MiB (recent 14,826,699). Without physics, the remaining 15 shots
go from 72,803,984 to 69,791,209 combined, only 4.1% better. Standing_wave
revision still needs 9,382,538 segments. Its 3,510,450 distinct output
segments versus 8,505,116 under unlimited input keys expose a gap between
what could be the same and what this particular cheap identity proves.
Neither the camera edit nor the extra zoom gains any revision segments
over recent at 8 MiB. Do not enable these caches unconditionally.

### Worker placement challenge

Use exactly the same selected events and frame order. The extra replay
models **16 separate histories**, not 16 concurrent processes. Assign
package position i to worker `floor(i/block) % 16`, for block = 1
(interleaved) and 6 (groups of contiguous positions). Reset all histories
at revision. The stronger recent comparator now runs independently per
worker. Current device context and draw order never change with worker.

* **divided:** 512 KiB private per worker per stage, 16 MiB total across
  both stages. Identical geometry on another worker cannot hit.
* **replicated:** 8 MiB private per worker **per stage**. The aggregate
  dynamic-and-cache-object limit is **256 MiB**, not 16 MiB.
* **sharded:** 16 independent 512 KiB partitions per stage, deterministic
  routing by the low nibble of the first byte of the placed digest. Same
  16 MiB total as divided. Shards receive requests in chronological
  order, an assumption, not a concurrent queue guarantee. `cross` counts
  payload bytes of hits on a different owner from the submitting worker.
  It is a locality warning, not measured traffic; it excludes misses,
  synchronization, messages, hit processing and queue delays.

The budgets include each cache instance, copies and dynamic index nodes,
not the outer routing tables or the shadow controls. Peak is the
simultaneously live sum for the relevant bank, not a sum of individual
high-water marks. Retained entries are evicted before allocating a
replacement. No scene pointer survives as a cache entry. Every additional
hit undergoes the same full-byte comparison. The challenge also checks
the serial trace byte for byte after removing its extra W rows.

Run the serial comparison first, then, for each of physics, standing_wave,
recap and camera_pixels, redirect
`pq-novel --workers BLOCK ORIGINAL EDIT` to wBLOCK-NAME.log. Run
`python3 -I perf/c11/pq_incremental/histories.py "$r"` for the joined
rows. The two schedules must agree on key-routed results except for the
identity of the submitting worker.

### Where history survives

[All challenge counts](histories.tsv). Physics, flattened segments to
produce, independent cold and edit jobs:

| 16 interleaved workers | Cold | Revision | Both |
|---|---:|---:|---:|
| Worker-local recent | 19,320,217 | 14,907,244 | 34,227,461 |
| Divided | 21,719,695 | 14,933,132 | 36,652,827 |
| Replicated | 6,080,093 | 4,874,697 | 10,954,790 |
| Key-sharded | 2,739,701 | 796,585 | 3,536,286 |

For groups of six the combined numbers are 34,098,756, 36,501,995,
11,271,637 and 3,536,286 in the same order. At a fixed total budget,
**private division loses** to the recent comparator. The key-sharded
case retains most of the serial advantage, but fewer than the serial
8 MiB edge cache's hits: a busy partition cannot borrow empty space.
For interleaved physics, 576,436,524 of 615,226,192 edge hit bytes and
279,622,627 of 298,318,705 stroke hit bytes come from another owner.
Those are logical payloads accessed, not proof an implementation needs
to copy that much. Key-sharded copies on insertion cost 56,928,148
and 13,057,803 bytes respectively.

The smaller signals do not justify a blanket prescription. Interleaved
standing_wave revision still costs 9,350,374 segments vs 10,484,712 recent;
recap 577,179 vs 1,027,058. Camera revision remains 48,799 on every
arm. Only consider testing genuinely shared immutable, locally readable
entries if actual producer cost warrants it. Price ownership, hit reads,
contention and evictions with outstanding readers before deciding; a
serial route trace prices none of them.

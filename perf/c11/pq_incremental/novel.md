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

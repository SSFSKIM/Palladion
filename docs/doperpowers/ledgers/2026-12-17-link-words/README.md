# How many words does an exact transparency link need?

**Use the plane-only layout as the exact storage control. Do not move
depth evaluation on the strength of matching source expressions.**
In the [Linux CPU check](observed.txt) at ba8005f75 all four layouts
preserved all covered depths and ordered-fold inputs under one pinned
arithmetic. But contraction alone changed 8,308 of 30,742,926 depths
eligible for early evaluation at 1080p. The two-link control goes from
one layer to two: the first 3/8 product loses low bits before the
subtract in one form, not the other (depth bits 998244344 vs 998244346).
This matters for both the blend and the reported layer count.

W-3d mesh orbit, frame 51. Decimal MB summed over all steps, then
the largest single view of the same steps. Column order follows
`layout 0..3` in the log. **Not** GPU traffic, slot reservations or time.

| width × steps | links | fixed 8 | plane 7 | sample 5–7 | guarded 5–7 |
|---|---:|---:|---:|---:|---:|
| 320 × 8 | 1,491,518 | 47.73 / 5.97 | 41.76 / 5.22 | 30.12 / 3.77 | 30.14 / 3.77 |
| 1920 × 8 | 30,022,994 | 960.74 / 120.14 | 840.64 / 105.12 | 692.04 / 86.54 | 692.10 / 86.55 |
| 3840 × 1 | 11,555,529 | 369.78 | 323.55 | 283.96 | 283.97 |

At 1080p, 14.52M links cover one surviving lane and 8.11M two.
Only 8,166 links reverted under the modeled guard (54,180 bytes).
This is why the 28% storage reduction is plausible. The cost is
irregular addressing on the most widely read structure. Even with
an aligned start to every view, individual 32-byte sector straddles
go from zero to 22,517,246 (plane) or 17,875,432 (guard); 64-byte
straddles to 11,258,624 or 8,937,202. These count every record in
sequence, not unique transactions or scatter order on a GPU. At
3,643,022 pixels the guarded list itself mixes lengths. Do not
predict a speedup from byte totals. With no storage pressure I would
test removing dependent link loads ahead of unaligning them.

All twelve short-pool attempts recovered exactly, including the
one-word-short guarded pool: 25,455 words reachable, four unusable,
4,095 complete links and a one-word excess, hence 25,460 words on
retry, not 25,456. The last-head arithmetic witness was 4,160,749,563.
The stress uses mixed cards and meshes, not the shot's occupancy.

## Encoding and what remains exact

Private CPU-only [probe](links.cpp). From an authorized Linux checkout:
`bash docs/doperpowers/ledgers/2026-12-17-link-words/run.sh`. Reuse
[the shallow fixture](../2026-12-17-shallow/README.md) through the
point of building the list (all depths of list, not just 1–8 links).
This is a model after rasterization, not a native comparison. Mesh-only
shot plus a synthetic mixed card test. Poses, coverage, opacity test,
planes and diagnostic packed words shared by all arms. No prior-pose
link replay, no claim for relighting, four-colour hit records or extra
metadata in high mask bits.

* **Fixed 8**: count the same 8 words as #490 in an equivalent logical
  layout: previous link, key, RG, BA, centre depth and two slopes, mask.
  Keep all bits of key and plane. The CPU control moves fields, not
  values; its linear link addresses are word-based even here.
* **Plane 7**: mesh keys have zero low 16 bits. Put a four-bit mask and
  a two-bit length selector there, strip them before comparing keys.
  Keep the three plane words unchanged, including any signed zero.
  Cards keep all eight words; their draw number (high half of key)
  begins at the first card draw, a per-view constant (60000 in the
  stress test). This needs no tag stolen from the address. See #490
  `prepare.cpp` and `tier1_build.slang`. Exactness here requires the
  reader to do the **same** depth arithmetic it did before.
* **Sample 5–7**: for one or two surviving lanes keep just their final
  float depths in increasing bit order, indexed by popcount of the
  preceding bits. For three or four keep the plane. A consumer cannot
  request the depth of an absent lane; set such scratch values to a
  finite placeholder for a full permutation and always filter by
  coverage before deduplication. Sorting all entries by a total order
  then taking its covered subsequence is equivalent to sorting that
  subsequence. This reasoning does not authorize carrying an order proof
  that assumed other specific depths on the absent lanes.
* **Guard 5–7**: keep the plane on non-normal input or product risk,
  or if the covered-depth bits differ between two separate multiplies
  and two fused multiply-adds in the model. On this four-sample pattern
  one factor is ±1/8 (exact in the admitted range) and the other ±3/8.
  Check mixed contraction choices too. This explores the cost of one
  possible guard; it is **not** a proof across compiler fast modes,
  reassociation, flush-to-zero or device intrinsics. Actual production
  equivalence of any moved depth expression remains open.

Check every reachable record's original draw key, packed colour words,
mask and *all covered depths* exactly in original link order. This
establishes identical ordered-fold inputs in the model. Recompute
ordered contenders, deduplicated accumulators and front IDs in the
synthetic tail with same-key coincidences and high card sub-elements.
The checker does not run an engine resolve, real card raster, encoder
or actual bitonic network.

## Admission hazards and retry

Count **words** at the physical pool, not records at an average stride.
The ordinary guarded allocator works with varying request sizes. Each
request either sees a full pool before the add, or adds its entire size
and counts just the part beyond capacity. Group up to 32 initial reads
before serializing adds to simulate overlapping stale observations.
A straddling request leaves a hole at the end but publishes **no**
partial link. On overflow the demand is capacity + rejected words; no
head or partial pixel carries over. Model simultaneous reads, not
unbounded in-flight mutation or hardware atomic performance. On a
failed attempt verify every reachable link is readable, then retry
the entire stack with exactly that demand and a new insertion order.

Keep 0 as null and use byte-independent **word offset + 1** as the
32-bit link. A later allocation can publish earlier: the reversed pair
control verifies a forward pointer. Never terminate by assuming offsets
decrease. Preserve the existing bounded walk and the separate >4096
refusal. The test uses the original worst-case eight-word request and
2^24 in-flight assumption, exercising the last possible address
arithmetically without allocating a multi-gigabyte pool. The largest
tail still needs 5 × 4096 words per live group inside the dead head/count
planes (at least 20,480 words), plus its original permutation. Store the
link verbatim beside four depth keys; only the key record is addressed
by a fixed stride. Check the last slice at 1080p and the minimum scratch
with an adjacent canary. Do not multiply a variable link by eight.

A device candidate must change the resource/learned-demand units,
slot and retry size checks, warm forecasts and all shader address
calculations together; `view.cpp:345` at f3bd21b9a divides by eight.
The raw **link count** still determines the queue class and walk limit,
never the words consumed. Keep requested vs granted semantics, and do
not use edge demand from a partial fill. Neither estimate a fit from
average occupancy nor treat a compact pool's unused words as accepted
results. Physical reservations, relative lifetime, subgroup divergence,
header contention and cache-line reuse remain unmeasured.

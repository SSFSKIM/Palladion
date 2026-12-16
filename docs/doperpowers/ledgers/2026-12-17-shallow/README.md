# Can four covered lanes share one transparent fold?

**Do not add a separate full-coverage path on this evidence.** The
proof worked at almost every eligible pixel, but traffic from the other
pixels still dominated the same groups. Compaction could help the
ordinary fresh consumer too. [Observations](observed.txt) at f0ace76ea,
private Linux CPU check. Every shallow accumulator and opaque end matched
the fresh comparison, including the tie and inversion controls.

| W-3d | nonempty shallow | all masks full | shared fold | actual wrong full folds if unguarded | wrong opaque hold after proof |
|---|---:|---:|---:|---:|---:|
| 320×180 f7 open | 8,433 | 598 | 598 | 0 | 326 |
| 320×180 f51 U8 | 60,706 | 3,588 | 3,588 | 0 | 15 |
| 1080p f51 U8 | 3,221,945 | 400,979 | 400,750 | 122 | 28,534 |
| 4K f51 open | 1,858,736 | 526,998 | 526,429 | 322 | 27,820 |

At 1080p there were 12,062,095 empty or opaque-only positions and
1,304,760 deep ones outside this comparison. Among 2,820,966 partial
shallow positions 2,804,951 admitted a common order, yet **2,804,948**
of those had different transparent accumulators. In 470 pixels a fully
covered primitive survived with only a partial mask after opaque tests.
Among successful full proofs, **199,992** had different opaque ends
(including depths) and 28,534 different opaque colour. Always finish
each lane. Even before the proof, 10,726,254 partial links could incur
extra classification work. Do not treat the scheduler as free.

| active work | 1080p U8 fresh → proof + fallback | 4K open fresh → proof + fallback |
|---|---:|---:|
| depths, excluding interval bounds | 26,704,500 → 24,155,528 | 17,913,877 → 14,266,721 |
| insertion comparisons, excluding guards | 22,506,848 → 21,714,948 | 19,783,601 → 17,994,373 |
| transparent folds | 26,704,500 → 24,792,771 | 17,913,877 → 15,178,510 |
| issued traversal proxy | 81,599,264 → 83,756,864 | 40,475,232 → 43,685,920 |
| issued pair-slot proxy | 38,707,232 → 39,919,232 | 28,677,728 → 32,615,104 |

The proof also needs up to 447,582 low/high pairs and 236,757 adjacent
guards at 1080p. An idealized compact split yields 62,719,424 traversal
slots instead of 83,756,864. **That is not a measured win over compacted
fresh.** Even if the very same two bins were given to a fresh consumer,
the full-candidate bin could use at most 4×831,424 slots by dividing
its 32-pixel groups into eights; the 61,888,000-slot residual bin does
not need a proof. This is a conditional scheduling bound, not a second
run: the residual includes the 229 failed proofs. The interesting next
question is how cheaply to group pixels **without** classifying order
or keeping a second list of full-coverage tickets.

## Follow-up: scheduling fresh work without the proof

[Schedule-only comparison](schedule.h) and [run](schedule.txt) at
b9f38dfe5. Same W-3d source, same command. A local 16×4 histogram
gets below the **ideal compact proof split** in traversal slots at
f51 1080p (57,096,928 vs 62,719,424), with no second list of
full-coverage tickets. Even at 4K opening the local comparison is
29,910,400 vs 30,354,848. That improvement requires no proof at all.
Neither is a speed comparison. Keep indexed mesh submission ahead of
shallow specialization; reconsider local grouping if device counters
actually show divergent list walks limiting throughput.

| 1080p f51, eight steps | traversal slots | sum of per-link pair slots | layer slots | sectors for 4 B | sectors for 16 B |
|---|---:|---:|---:|---:|---:|
| current rows | 81,599,264 | 89,696,096 | 36,113,984 | 2,073,600 | 4,147,200 |
| 4×2 | 81,468,736 | 89,477,632 | 35,937,120 | 4,147,200 | 4,147,200 |
| local 8×4 | 61,033,632 | 57,753,184 | 29,804,160 | 3,004,574 | 5,344,099 |
| local 16×4 | 57,096,928 | 52,072,384 | 28,787,168 | 2,718,486 | 5,515,134 |
| compact, nonempty shallow only | 66,311,264 | 65,656,128 | 27,665,120 | 619,216 | 1,191,181 |
| bucket, nonempty shallow only | 52,126,752 | 47,656,576 | 28,464,096 | 1,100,657 | 2,087,682 |

Local 16×4 requires 259,200 tile histograms and increases the two
sector proxies 31% and 33% relative to rows. Compact and bucket omit
the non-shallow pixels here and need 25,775,560 bytes for a separate
ticket round trip. The bucket split approaches the theoretical floor
of four times 13,030,739 links, but worsens the layer and total-peak
pair proxies compared with one compact list. Grouping by list length
doesn't group by which samples are covered.

### What the schedule comparison charges

Fresh four-lane resolve for every shallow pixel. No cross-sample proof,
no changes to membership, tie breaking, shading, arithmetic, or depth
keys. Group eight pixels per nominal 32 lanes. Each schedule reads the
same pixel lengths, including zero-length placeholders for empty and
deferred pixels in the dense schedules. With an external queue these
others still need their ordinary handling; their read, queue and output
work is **not** in the compact arm's counts. Validate local permutations
one-to-one and all arms' counts of shallow pixels and links. The row
arm must reproduce both previous issue proxies exactly.

* Row is the existing 8×1 issue geometry. Quad uses 4×2 logical pixel
  groups. Local 32 or 64 runs a stable nine-bin histogram by length
  over an 8×4 or 16×4 tile including the zero bin. No continuation
  list, but extra local work to construct, synchronize and scatter
  assignments. Each group still addresses the original pixels.
* Compact keeps the same raster order but only the nonempty shallow
  jobs. Bucket uses eight separate streams in that order, one per
  length. Flush at view boundaries. One idealized ticket per job.
  These controls pay at least a global classification and dispatch
  mechanism. For a materialized 32-bit pixel ID it is at least 8 bytes
  per job to write then read, excluding counters, alignment, padding,
  empty/deep handling and failed capacity. The comparison does not
  assume a native atomic insertion order.
* `loops` counts linked-list issue as before. `peakPairs` uses the largest
  total number of pair comparisons at one lane; `stepPairs` instead takes
  the largest occupied insertion rank count **at each link ordinal**
  and sums over ordinals. Both assume predicates suppress work; no
  fixed instruction schedule inferred. `layerSlots` counts covered
  layers up to the longest lane in each group, before deduplication.
  The lists in this model are in mesh traversal order; actual atomics
  may change insertion divergence. The traversal estimate itself
  depends on list lengths, not their order.
* Sector counts give the sum of distinct aligned 64-byte sectors per
  group of eight pixel addresses, for a hypothetical linear 4 or
  16 bytes/pixel stream. They illustrate the possible locality loss,
  not measured traffic or texture layouts. They exclude queue traffic.
  They count each stream separately, not all loads of a shader.

## Scope

[Standalone CPU model](shallow.cpp), from a Linux engineering checkout:
`bash docs/doperpowers/ledgers/2026-12-17-shallow/run.sh`. The script
pins both the W-3d source and [the projection fixture](../2026-12-17-moving-frontier/projection.h);
only widen the fixture's frame argument to sample the moving camera and
models together. Widths 320, 1920 and 3840, aspect 16:9. Each pose is
fresh: the camera-relative origin resets at each pose in this model.
All 13 draws, no cards, all faces two-sided, near clipping and snapped
4× coverage. Reconstruct a float depth plane from the snapped triangle's
reciprocal depths, not the device derivatives. Opaque winner at each
sample first; reject covered transparent samples behind it, ties by
later draw. Build one pixel-rate link per surviving primitive with a
four-bit mask. Diagnostic dyadic colour words derived from face ordinal,
alpha 1/2, front-to-back over in float; no native interpolation or GGX.

The comparison starts **after** list construction and covers only nonempty
one-to-eight-link pixels. Compare the complete transparent accumulators,
layer counts and front picks on each lane, then again after the current
lane's opaque end. Depth and colour are not approximated from another
pixel, frame or lane. Empty and deep pixels are counted but not resolved
in this study. No engine pixels, device timings, graph overhead, traffic
measurements or default changes.

## Predicate

The fresh control already tests coverage **before** depth and counts
only occupied insertion comparisons. The candidate tries only pixels
whose every surviving mask is full. Sort once by clamped centre depth,
then descending ID, BA and RG as in tier1_list. For each adjacent pair
in this order require identical plane coefficients or a strictly positive
gap between their depth intervals. Bound by evaluating the same rounded
(x then y) additions at ±3/8 times the absolute slopes, clamping last.
For finite inputs the rounded operations are monotone, so disjointness
proves a stable strict order. Identical planes share depth everywhere;
at equal ID take only the highest colour. Thus deduplication and order
are both invariant. One link needs no test. If any check fails pay for
the trial and all four fresh folds. Always end the stack independently
for each lane. A portable native proof would have to address contraction,
operation order, exceptional inputs and precision on each target.

The inversion test in d00d0809d shares **order**, not the fold. For a
same-ID pair at z=.5 and z=.5+.375/16 with y slope 1/16 on the second,
give the second the higher colour. Its order is first at all four lanes,
yet lane zero deduplicates and three lanes do not. Other controls cover
an inversion, identical planes with different colours, one different
opaque end, and a partial mask changing the winner. Among partial masks
we test whether a fixed sample-zero permutation of all nodes remains
ordered after filtering each lane. We count how often it still gives
different accumulators. A complete raw mask can also **become partial**
at the opaque test; erased nodes need no fold.

## What would have to pay for it

An ideal classifier knows the full/partial bit at entry. In practice
that requires either an earlier scan or a bit set while building each
partial link, then reading and clearing it. Count partial links as the
latter's potential updates. No hidden credit for a single shader doing
both sorts. Scalar depth and comparator calls include fresh fallback.
`rangePairs` counts nodes needing a low/high pair in a nonsingleton
trial (assuming one materialization each); `guards` counts adjacent
tests actually reached. Extra register pressure and early failure are
not cycles.

The lane-iteration proxy charges 32 lanes times the longest linked list
in each contiguous group, including divergence. Fresh groups cover
8 pixels × 4 lanes; direct proof groups cover 32 pixels × 1 lane and
the separate residual pass has the original shape. An optimistic
compacted alternative packs the full candidates and residual pixels
independently in original order before grouping, with queue and dispatch
costs still to pay. The pair-slot proxy uses the maximum number of
occupied insertion comparisons per group, not an instruction trace.
None of these proxies establishes actual subgroup layout or elapsed time.

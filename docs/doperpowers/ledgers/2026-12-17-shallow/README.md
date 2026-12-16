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

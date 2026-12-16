# Can four covered lanes share one transparent fold?

Private experiment at f0ace76ea, authored but not yet compiled or run.
The exactness question is about both order and deduplication; winning
that argument alone says nothing about issuing four divergent lanes.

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

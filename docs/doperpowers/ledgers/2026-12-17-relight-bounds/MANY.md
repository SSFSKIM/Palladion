# Sparse edits of an ordered eight-light sum

Can a frozen capture skip lighting work **before** compositing without
changing any half fragment? Do not reuse a final colour or appeal to
the display hiding the difference. Every contender, including the loser
of a tie, must reproduce the same packed BA and RG as fresh shading.
Only then may the ordinary tie selection, lane folds and film proceed.

Private CPU study [many.h](many.h) at `a3bc88f52`, using this directory's
runner `build many` then `many`. Same frozen W3d mesh capture as the
[lamp ramp](README.md), every eighth row starting at relative row 3,
eight shutter poses, four lanes. **New diagnostic lighting**, not a
claim about the authored one-sun shot. Use all eight directional slots
of `shaders/tier1/tier1_scene.slang`: lamp 0 the shot key, seven coloured
fills at different azimuths above and below the scene. Five separate
edits of the original on f51 and the f17 crop: recolour 0 or 7,
redirect 0 and 3, change energies of 0/2/4/6, extinguish 0. On held f83
extinguish a 1024× key to attack subtraction with cancellation. No
shadows, camera change, new packages or light-count change.

Same diagnostic kernel across methods: stored float32 normal and view,
dielectric GGX and Smith in double with float32 N·L, float32 RGB BRDF
and energy. Round both multiplies separately, sum terms in index order
starting at the fixed environment and emission base, premultiply and
encode to half. Float-vector stores use the explicit precision path.
Same *structure* as `tier1_geometry.slang`; not native shader arithmetic.

## Capture and replay

Per-hit storage estimates below exclude the common ordered lane lists,
tables of lights and materials, visibility, and output (8-byte half4 per
hit if materialized). A tag with the material index costs four bytes.

- **Fresh** retains just tag, normal and view (28 B), no intersections
  or sorting. Test all eight directions; evaluate only front-facing
  kernels. **Prefix** keeps the running RGB after lamp 3 too (40 B).
  Begin at lamp 4 when none of the first four changed. A known lamp 7
  edit could instead cache through 6 and perform only the last step.
- **Table** precomputes RGB BRDF and cosine for every lamp, including
  zero terms (156 B with shading inputs). Replay all eight products
  and ordered sums. New directions still require their new kernels.
  This is a strong warm control, especially on energy edits. If only
  energy edits are possible, omit normal and view (132 B).
- **Total** instead retains the old float32 sum before alpha (40 B).
  For each changed light subtract its original rounded contribution
  and add its new one. Share the kernel across energies, not directions.
  **OmitKey** keeps the sum with lamp 0 *excluded* at the same size.
  It pays a second accumulator and up to seven extra RGB adds at
  capture. Always add the new key at replay, even if unchanged. This
  avoids subtracting a dominant term, but not a dominant fill. All
  edits reuse the same original capture, not successive predictions.
  Retain access to full shading inputs on every hit. A rejection
  re-evaluates the entire ordered sum before publishing the word.

## When is the half safe?

Let S be the saved sum, N the sum of new terms inserted (including
lamp 0 for OmitKey), d the number of reconstruction adds and subtracts.
All terms are **already rounded** like fresh and are nonnegative.
The omitted old terms are a subset of the original nonnegative sum.
Consequently every ideal partial reconstruction stays between zero
and the old exact sum plus N, even if the answer is very small.

Bound each channel of premultiplied prediction by the radius

    (20 + d) × 6e−8 × alpha × fl(S + new terms) + 1e−30.

With unit roundoff 2⁻²⁴ there are up to eight ordered additions in
each of old and new, d reconstruction operations and two final alpha
roundings across the comparison. Each absolute local rounding error
can be charged to the common upper scale above, inflated by the small
product of preceding roundings. Even signed cancellation does not
require a relative bound on the *result*. Two spare units and rounding
up the unit cover that inflation and the rounding of the scale at these
counts (d ≤ 16). The absolute term covers float subnormal roundoff;
assume finite inputs, no overflow, gradual underflow, no contraction.
Form radius and endpoints in double in this study. Clamp at zero and
apply the same float32 conversion and half encoder to both ends. Accept
only on identical words. If all participating kernels were behind the
horizon the predictor is already exact. Confirm against every fresh
fragment, then against ordered folds and final diagnostic RGB8.

## Fallback scheduling

Count positive-cosine kernels, **not time**. For each consecutive
32 hits in pixel-major discovery order, charge 32 GGX slots for each
lamp evaluated by any member; old and new rotations have distinct
slots. Redo comparisons are additional to patch slots:

1. leave misses in place and mask other lanes;
2. stably compact miss indices, then take the same union;
3. bucket misses by the eight-bit new facing mask, rounding each
   nonempty bucket up to 32 lanes independently.

These model issue, not measured implementations. Compact needs at
least one index per miss, scan, index reads, scatter and a completed
fallback before composition. Bucketing also needs the mask from capture
or eight tests, updates for moved directions, counters, offsets and
partition. No charge here for unlit dot tests, products, bounds, cache
traffic, dispatches or the common layer walks. Verification recomputes
work shared by the different controls; it does not time them.

## What actually changed

[Counts](many.txt). Both guarded methods matched the fresh half words,
folds and RGB8 in every comparison. Table and Prefix matched the full
float sums. Unchecked methods would have passed **every final RGB8
test** on the non-flash tracks despite wrong intermediate fragments on
both. On the f17 key recolour Total misses 37 half words and OmitKey
misses 12. That matters even if a terminal-image check passes.

f17 sampled crop: 174,665 hits, 305,229 layer references. Fresh inputs
4.89 MB, either summary 6.99 MB, full table 27.25 MB. Capture takes
782,619 positive-cosine evaluations, plus work to store the chosen
representation. All the compared paths still owe 305,229 layer visits
per edit. GGX issue slots for this crop (first two columns include the
whole edit; the last three are **additional to patch**):

| edit | fresh | summary | patch | masked redo | compact redo | bucket redo |
|---|---:|---|---:|---:|---:|---:|
| key colour | 1,257,536 | Total | 174,688 | 325,728 | 18,080 | 14,144 |
| key colour | 1,257,536 | OmitKey | 174,688 | 175,520 | 9,120 | 7,520 |
| lamp 7 colour | 1,257,536 | Total | 127,872 | 123,872 | 4,896 | 5,024 |
| rotate pair | 1,219,648 | OmitKey | 485,536 | 273,376 | 18,208 | 11,968 |
| four colours | 1,257,536 | OmitKey | 606,912 | 335,776 | 23,008 | 15,040 |

On key colour OmitKey rejects 1,168 hits in **885 of 3,338 pixels**
and 988 of 5,459 groups. Queueing whole pixels would throw much of
that selectivity away. One index per failed hit is 4,672 bytes as
uint32. At f51 the same edit has 14,432 compact redo slots vs 14,112
bucketed, a weak reason to maintain 24 buckets. On f17 late, bucketing
even loses to plain compaction. Prefix uses 598,432 slots on late;
a dedicated prefix through lamp 6 wins there. Table needs **zero**
kernels for just energy changes, 311,168 slots for the redirected pair.
Neither fewer slots than fresh nor fewer bytes than Table proves a
speedup over either.

**Dominant-key failure.** On f83 flash-off, Total without its guard
gets 57,161 half words and 46 final pixels wrong. The guard rejects
173,655 of 236,686 hits across 7,328 of 7,397 groups: 234,496 patch
+ 1,575,808 masked redo slots, worse than 1,739,488 fresh. OmitKey
has a much simpler special case than the generic test: with the
excluded lamp off, its saved value is already the exact ordered sum.
Just premultiply and pack it. The generic row overcharges this with
174,821 positive-cosine evaluations and 2,062 conservative refusals.
Do not use the off case as evidence for an arbitrary nonzero dimmer.

**Decision.** For a frequently edited first key, compare a saved
key-excluded sum with stable **hit** compaction against full factors.
For arbitrary edits a total is more flexible but risks cancellation,
and a late-only edit has a better exact prefix. No silent reassociation,
assumption that editing the key is representative, or default change.

## Can the repair stay local?

[block.h](block.h), `ef135ea9c`, modes `build block` then `block`.
Test the first-key and redirected-pair cases from above with OmitKey.
Question: is global compaction worth materializing the intermediate
colour array when the next operation needs the same fragments? CPU
implementation of the queue and checks, **not** a parallel kernel.

A tile owns up to 16 consecutive row pixels × eight poses. Collect
all fragment half4s in hit order with one miss bit each. Prefix the
32 masks and compact to a stable **local** hit queue. Fresh-replay
the misses in that queue before using the same lane references and
tie ends as fresh. Compare every repaired fragment, fold and final
RGB8. Recompute spills separately and charge their global work.
`fixed` spills whole 16-pixel tiles above 1,024 hits. `bounded`
greedily ends the tile before exceeding that capacity or 16 pixels,
never crossing a row or splitting one pixel, and spills a pixel too
large to fit by itself. The counts that define both layouts are known
at capture, independent of lighting. No new hit discovery on edits.

Two controls avoid attributing all benefit to scheduling:

- `global` also patches and compacts but across the full stream.
  Its colour traffic estimate counts one half4 store per hit and one
  read per reference, plus separate uint32 queue index writes and
  reads. No cache or overfetch model. Imagine separate patch, repair
  and fold launches with publication between each; count/scan generation
  or indirect dispatch setup for global compaction is extra.
- `fused` follows the masked stream idea at `9953d572a`:
  compile four lanes to one sequence per pixel-pose, emitting a ready
  head for all lanes which can consume it. Prefer a head with no
  appearances still blocked in other lanes, then the most ready. A
  cycle can force repeated work. One owner per pixel-pose, grouped by
  32. Charge the union of GGX masks at each ordinal in the stream for
  fresh and patched versions with inline repair. No half4 array, queue
  or local scan. This control models issue, not an implementation of
  the masked shader. `heads` counts candidate inspections, not the
  additional membership searches in this simple offline builder.

A possible local schedule uses 128 owners (one per pixel-pose for
the fold). One workgroup per tile. Hit operations in batches of 128;
32 ballots for up to 1,024 hits. One subgroup scans the 32 counts.
Five workgroup barriers for a fully stable path with repairs: after
hit shading and ballots, after publishing scan offsets, after queue
scatter, after repair, after pose subtotals. Keep the exact original
order within lanes, across lanes and across poses. With no repairs
the scan could publish zero and skip two barriers uniformly. Scratch:
8,192 B for half4s + 4,096 B for uint32 queue + 256 B for masks and
prefix + a count. The queue space then fits 128 × 32 B for scene,
background and weight subtotals after repair. This assumes contiguous
inputs, so only a base plus local index is needed for fallback. Add a
tile directory, e.g. four words per tile, and the ordinary hit and
lane offsets. A 32-wide issue count is not an occupancy projection:
`rounds128` also shows the number of patch and repair batches, even
if most subgroups in a batch have nothing to do.

[Results](block.txt). No discrepancies in local or spill checks.
The real tracks had no over-capacity *pixel*. Fixed tiles nevertheless
spill **169,536 of 229,615 hits** on f51 and 83,635 of 174,665 on
f17. Bounded tiles avoid both spills, using 397 and 247 nonempty
tiles respectively. GGX slots (patch and redo together; fixed includes
its separate global spill stream):

| sampled rows | global | fixed + spill | bounded | fused inline | fused fresh |
|---|---:|---:|---:|---:|---:|
| f51 key | 241,024 | 272,768 | 306,688 | 565,728 | 1,793,568 |
| f51 rotate pair | 646,848 | 689,376 | 724,128 | 1,117,152 | 1,898,112 |
| f17 key | 183,808 | 208,192 | 225,440 | 404,256 | 1,574,848 |
| f17 rotate pair | 503,744 | 527,232 | 543,168 | 912,832 | 1,520,736 |

The global f17 key stream needs an estimated 3,839,152 colour bytes
and 9,344 queue bytes of logical traffic. Local trades those for
41,632 more issued kernel slots and synchronization. Of 247 bounded
tiles, **232 need repair**, none using more than 16 of 128 owners in
the repair batch. A local queue contains at most 25 actual misses
on all four rows of the table, but reserving room for only that many
would need another failure path. Fused avoids those barriers and
colour bytes, but suffers inline replay divergence and a longer
serial walk. Only 15 extra fused tokens on f17; the dominant issue
isn't repeated shading on lane inversions.

The synthetic stress forms three pixels with 2, 1,024 and 1,025
contenders, opposing lane orders and a tie, zeroes every provisional
word and forces **all** hits to require repair. The local 1,024-entry
queue actually fills, and the 1,025-hit pixel alone spills in bounded
mode. Fused needs 4,099 tokens for 2,051 hits. This is an adversarial
test of escape and traversal, not representative depth.

**Keep both global and bounded as controls, not fixed tile spill.**
A queue larger than the likely miss count can still be cheap enough
to hold the whole tile, avoiding an extra exception. The unresolved
comparison is the cost of global colour traffic versus largely idle
repair batches and barriers. More CPU slot variants won't answer that.

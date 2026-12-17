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

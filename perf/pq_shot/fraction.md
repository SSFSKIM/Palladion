# A fractional coordinate for colour only

The [pinned mask impossibility](ranked.md) concerns **one word doing
two jobs**. Keep raw point predicates for labelled consumers. For the
colour integral, give each of 64 lanes a continuous subcoordinate
u in [0,1). A drawing occupies a set of full lanes and at most one
partial lane. Couple all the draws at a lane with the **same** u.
This is an experimental new colour rule, not a different implementation
of today's render key.

## Why a coupled coordinate matters

For a single drawing, a fraction f on a lane yields that fraction of
the covered colour. For two coincident layers the two f intervals
must agree: opacity 1/2 over 1/2 gives 3f/4, not f−f²/4. Complementary
layers must partition the coordinate, or even two opaque white paints
can leave a dark seam. An invisible black stroke on opaque black before
a white edge cannot move the white coverage if each drawing's encoding
depends only on its own geometry. Layer order is preserved at every
subinterval. There is no condition on the number of other layers or
the alpha at which to change estimators. This argument applies within
this rule; it does not cover a switch between a lone-draw implementation
and a different multi-draw rule, or imply identical fixed-point results
after an arbitrary paint refactor.

Each entry stores its 64 colour bits at u=0+, optionally a lane index
and a 10-bit breakpoint. Flip that bit for u at or above the breakpoint.
Per pixel, sort the events by (lane, breakpoint); emit membership
weights in integer multiples of 1/65536. At depth d this has at most
64+d positive-width intervals before combining equal memberships.
No sorting of paints, float interpolation of a premultiplied backdrop,
or alteration of the four geometric point labels. The weights in
this study are exact dyadics after rounding each marginal to Q16.

## Three constructions

Each drawing gets its own marginal by the [local trace](trace.md)
integrator **without any other drawing present**. Check against the
marginal of the full joint reference before quantization. These are
real costs, not free area queries. For each encoding require unit mass
and the chosen marginal exactly, including where several breakpoints
land in the same lane.

0. **Bit order.** Start with the raw word. If there is a deficit,
   flip the first unoccupied bits; if a surplus, flip the first
   occupied bits. For a remainder r, flip the last bit only for
   u < r/1024. Complementary raw masks with complementary targets
   change exactly the same bits. No distance queries. Does not
   guarantee nesting: as a point crosses a boundary the selected
   bit can change even if the area hardly changes.
1. **Closest first.** Same adjustment, choosing eligible points by
   distance to the nearest physical segment, then lane index. This
   implementation scans all eligible distances to choose each bit.
   It excludes virtual left-border offsets, but uses original
   segments and so makes no equality claim for differently segmented
   neighbouring paths. Even when the lane stays fixed the side of the
   fractional interval can reverse as a point crosses.
2. **Continuous prefix.** For a single chord, take a prefix of the
   canonical angular order including a partial lane from u=0. For
   the opposite side take the complement of that prefix. The signed
   winding supplies orientation, even for a full or empty raw field.
   Parallel translations keep the same order; increasing area only
   adds support. Check the earlier two-label counterexample for exact
   gap and zero reverse difference. Multiple segments use method 1,
   so **no** general nesting guarantee across that transition.

A separate scalar control checks insertion, coincident alpha split
and exact partition with a constructed 45-point mask and target
34157/65536. This checks the coupling, not geometry discovery or an
engine alpha command. For captured geometry use the original and
recoloured multi-edge pixels from [slab](slab.md), same independent
clipping subset, direct and transposed controls, fixed Q24 paint
order and packed output. No fragment cap or labelled lighting.

## Outcome

**Keep joint integration as the quality reference.** Fractional colour
is markedly better than independent whole-bit corrections for these
placements. It is not a compelling replacement for joint area once
the marginal computation and the correlations lost are charged.

Private [fraction.h](fraction.h) at `91e69fcb1`; Linux GCC 11.4,
[runner](probe.sh) argument `fraction`. Unused shared-helper warnings
only. All marginal, point, synthetic and reference checks passed.
The insertion and split tests reproduce the same scalar results
before and after, partition gives white, and the fixed-direction
prefix has exactly the expected gap of 1/1024 at the two-label
witness. The simple bit-order falsifier exchanges 1/128 area each
way at constant target. It is an abstract word test, not a claim
of prevalence for parallel geometric motion.

Counts below are pixels with RGB error above one code / peak code
against the continuous joint integral, among the 1,571 math or
112,575 flattened art sites at f51.

| Policy | Math | Math edit | Flat | Flat edit |
|---|---:|---:|---:|---:|
| Raw points | 758 / 10 | 9 / 4 | 26,652 / 10 | 24,260 / 14 |
| Whole pinned, chords only | 659 / 10 | 6 / 4 | 19,454 / 10 | 14,979 / 9 |
| 0 bit order | 30 / 5 | 2 / 4 | 5,138 / 6 | 5,568 / 9 |
| 1 closest | 21 / 4 | 2 / 3 | 1,387 / 4 | 1,728 / 6 |
| 2 prefix + closest | 21 / 5 | 2 / 4 | 1,389 / 4 | 1,730 / 6 |

Improvement is not monotone. Against raw points, method 2 helps
71,068 flat pixels and hurts 1,659 under the original palette; the
edit changes these counts to 65,364 and 3,480. More importantly,
2,309 sites get positive weight for a membership combination absent
from the reference. Total spurious mass is 9.62 pixel equivalents,
peak 3.12% in one pixel. For bit order it is 17,183 sites and 172.92
pixel equivalents. This is a failure to preserve joint support,
not necessarily a visible hole in those particular colours.

## What the approximation actually saves

The flat marginal producer executes 1.82M internal pair tests, 8.50M
segment scans and 15.98M sort comparisons vs the grouped local joint
producer's 4.37M, 16.72M and 21.14M plus 6.71M key comparisons.
Both start with the same trace. It is not a free analytic shortcut:
the arbitrary paths need a valid winding integral. The colouring
still needs the raw masks here. An implementation with independently
available area commands would have a different cost.

| Flat | Distance evaluations | Distance comparisons | Membership words | Q24 blends/treatment |
|---|---:|---:|---:|---:|
| Raw points | 0 | 0 | 322,528 | 1,403,029 |
| Bit order | 0 | 0 | 367,943 | 1,599,365 |
| Closest | 32,324,630 | 18,438,024 | 350,673 | 1,533,987 |
| Prefix + closest | 22,940,585 | 8,219,627 | 350,608 | 1,534,307 |
| Joint reference | 0 | 0 | 366,304 | 1,598,354 |

The prefix arm adds 2,309,502 angular comparisons and uses the
earlier direction table. All three sort roughly 0.75M event
comparisons. The 462,834 partials in 470,466 edge draw-pixels make
a sparse exceptional encoding unattractive. At a packed 10 bytes
per independent colour entry, 4,704,660 bytes before paint order,
raw labels and indexing; the 64-bit colour word is **not** the
geometric point word. Storage as reusable 16-byte joint weights
would instead be 5,609,728 bytes for method 2 vs 5,860,864 for
the area reference. Neither accounting is a wall-speed or native
allocation claim. Do not spend more on distance heuristics without
a workload in which marginal area is already available cheaply.

## Additional output

The full [reference](trace.md) checks ran in the same process.
`near` is the policy index, `missing` counts sites with spurious
mass, `collisions` counts breakpoints after the first in a lane.
`flips` counts initial bit changes before applying fractional events.
Histograms use 0, 1, 2–4, 5–8, 9–16, ≥17; palette 1 is the edit.

```text
fraction white=132.905 inserted=132.905 single=99.6784 split=99.6784 seam=255 swap=1.99219
math palette=0 point=368,445,576,176,6,0,max:10 ranked=388,524,516,138,5,0,max:10 better=114 worse=2
math palette=1 point=1552,10,9,0,0,0,max:4 ranked=1554,11,6,0,0,0,max:4 better=3 worse=0
math perDraw input=7509 kept=6907 internal=4667 grouped=6907 keyComparisons=0 rawPairs=2718 pairs=2718 breaks=22457 slabs=9723 scans=25326 sort=71994 weighted=14647 winding=12266 peak=6 peakSlabs=9
math prefixComparisons=11187
math near=0 distance=0 checks=0 flips=3283 partial=2811 collisions=1345 comparisons=2764 words=3255 blends=3276 missing=5 falseMass=0.036438 peakFalse=0.0224609
math near=0 palette=0 errors=1523,18,25,5,0,0,max:5 better=1176 worse=14
math near=0 palette=1 errors=1569,0,2,0,0,0,max:4 better=17 worse=1
math near=1 distance=165094 checks=107676 flips=3283 partial=2811 collisions=1334 comparisons=2762 words=3251 blends=3269 missing=0 falseMass=0 peakFalse=0
math near=1 palette=0 errors=1525,25,21,0,0,0,max:4 better=1181 worse=11
math near=1 palette=1 errors=1569,0,2,0,0,0,max:3 better=17 worse=1
math near=2 distance=120282 checks=61008 flips=2698 partial=2811 collisions=1334 comparisons=2762 words=3250 blends=3268 missing=0 falseMass=0 peakFalse=0
math near=2 palette=0 errors=1525,25,20,1,0,0,max:5 better=1181 worse=11
math near=2 palette=1 errors=1569,0,2,0,0,0,max:4 better=17 worse=1
fraction white=132.905 inserted=132.905 single=99.6784 split=99.6784 seam=255 swap=1.99219
parallax palette=0 point=33155,52768,25749,898,5,0,max:10 ranked=40273,52848,18756,694,4,0,max:10 better=12905 worse=1536
parallax palette=1 point=39290,49025,22825,1425,10,0,max:14 ranked=46291,51305,14352,622,5,0,max:9 better=14307 worse=1392
parallax perDraw input=1282640 kept=1223897 internal=906019 grouped=1223897 keyComparisons=0 rawPairs=1819335 pairs=1819335 breaks=3867663 slabs=1705066 scans=8503177 sort=15984028 weighted=3204263 winding=2819302 peak=63 peakSlabs=81
parallax prefixComparisons=2309502
parallax near=0 distance=0 checks=0 flips=556269 partial=462834 collisions=297344 comparisons=753256 words=367943 blends=1599365 missing=17183 falseMass=172.916 peakFalse=0.0773926
parallax near=0 palette=0 errors=87520,19917,5092,46,0,0,max:6 better=66024 worse=4569
parallax near=0 palette=1 errors=90925,16082,5409,158,1,0,max:9 better=61102 worse=7715
parallax near=1 distance=32324630 checks=18438024 flips=556269 partial=462834 collisions=279399 comparisons=748930 words=350673 blends=1533987 missing=2853 falseMass=10.5694 peakFalse=0.031189
parallax near=1 palette=0 errors=95001,16187,1387,0,0,0,max:4 better=71045 worse=1656
parallax near=1 palette=1 errors=97707,13140,1722,6,0,0,max:6 better=65306 worse=3479
parallax near=2 distance=22940585 checks=8219627 flips=422771 partial=462834 collisions=279394 comparisons=749563 words=350608 blends=1534307 missing=2309 falseMass=9.61688 peakFalse=0.031189
parallax near=2 palette=0 errors=95025,16161,1389,0,0,0,max:4 better=71068 worse=1659
parallax near=2 palette=1 errors=97771,13074,1724,6,0,0,max:6 better=65364 worse=3480
peakKiB=422244
```

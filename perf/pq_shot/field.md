# Which joint weights matter on interacting edges?

Extend the [boundary-integral study](joint.md) to real captured
placements rather than random trapezoids. Account separately for
finding the sites, reconstructing fill, generating joint area and
colouring. The goal is a palette-reusable integral, not an output-
equivalent optimization of the current point-sampling contract.

## Domain

Use the same f51 math and flattened parallax at 1080 as
[impact](impact.md). Select **at least two** surviving distinct
drawings with boundaries in the pixel interior. The last reset is a
uniform opaque fill proved using the entire open pixel and the centre
winding. This cut survives colour-only edits, not arbitrary opacity
changes. Reject any site where a surviving boundary drawing contributes
more than one segment in the interior, or with 64 or more such drawings.
These exclusions apply at the pixel level, not independently per draw.
There is no result for rejected sites, no assertion that accepting one
site and rejecting its neighbour would make a good fallback.

The resulting closed paths induce half-planes on the pixel. Orient
each chord with a canonical normal. Recover winding on both sides from
one actual ray and the directed crossing sign. Apply the fill rule
**after** this step: with nonzero winding even the two sides of a
genuine edge can both be filled. Independently recompute all raw masks
by winding and require agreement on every point. Horizontal boundaries
use the half-open y convention. Preserve the four labelled bits when
testing [ranking](ranked.md); derive its target from the joint
integral's marginal rounded to Q16. This gives it the benefit of a
geometric area rather than the earlier approximate area function.
The experiment has no per-sample lighting or alpha-output consumer.

## Two area constructions, same four-way comparison

[Field](field.h) clips each infinite chord to the pixel and orders
intersections along it by rational parameters with 128-bit cross
products. Integrate x dy on the oriented chord, positive side to
the left. The right border now also changes membership; treat it as
another directed line without the outside contribution. Horizontal
lines give zero integral but split other lines. Coincident boundaries
use the same symbolic ordering as in the synthetic probe. The
independent reference recursively splits the unit square by each
half-plane and integrates triangles. Check every joint weight within
1e−10 and unit mass before dropping numerical zeros; check final packed
results separately. The two constructions share the inferred planes,
not the intersection, partition or integration implementations.

Apply the original fixed Q24 source-over operations in draw order
for each membership word, including intervening uniform fills. Weight
the results by (1) integrated area, (2) fresh polygon area, (3) raw
64-point population, (4) pinned ranked population. Round each channel
back to Q24 before the common RGB conversion. No slot cap or simple
coverage shortcut. Repeat with the same alpha and geometry but
draw-index-dependent black or complemented channels. A missing word
means a sample population assigns weight to a combination absent in
the area book. A point exactly on a zero-area boundary can have such
a word even with a legitimate point test; the statistic alone is
not proof of a seam. Compare actual output as well.

## Measured, not projected

Private `802a72215`, runner argument `field`, Linux GCC 11.4.
Compilation reported unused helpers from the shared single-TU harness.
Both placement checks passed; no differences in packed results between
the area constructions. One position per workload, not a motion trial.

| f51 | Multi-edge | Admitted | Exactly two | Max depth | Area / sampled words | Area / sampled blends per palette |
|---|---:|---:|---:|---:|---:|---:|
| Math | 1,571 | 781 | 781 | 2 | 1,664 / 1,574 | 1,665 / 1,574 |
| Flat | 112,575 | 53,343 | 14,445 | 28 | 122,174 / 111,998 | 664,815 / 607,236 |

On flat art, 122,174 entries of 8-byte membership and 8-byte weight
would take 1,954,784 bytes before indexing or paint references; sampled
entries can pack a much smaller weight. This is not a measurement of
allocated map storage. Peak RSS below includes both methods and their
shared verification data. Do not infer a speedup from the fragment
count. The trial scanned 1,783,641 incidences twice (census, collection),
168,034 opaque and 584,988 all-draw centre crossings, gathered 924,320
row-edge records and evaluated 72,305,600 ray terms to recover and
verify all point masks. A single ray would suffice for the winding seed
but would not supply labelled samples. The area method itself spent
1,271,256 directed tests including the right border; 870,136 of those
were coincident. This strongly motivates grouping by the boundary
rather than by the draw. The independent clipper processed 1,918,504
polygon vertices. These are different operations.

| RGB against joint area | Point >1 / peak | Ranked >1 / peak | Better / worse pixels |
|---|---:|---:|---:|
| Math original | 290 / 9 | 191 / 6 | 114 / 2 |
| Math edit | 4 / 2 | 1 / 2 | 3 / 0 |
| Flat original | 7,027 / 7 | 438 / 5 | 11,459 / 1,052 |
| Flat edit | 10,400 / 11 | 1,736 / 5 | 12,735 / 812 |

The population fix helps many more pixels than it hurts here. It
still invents joint words at 21 flat-art sites vs zero for the raw
mask, even with the labels pinned. Ranking without pinning would
alter a label on 7,805 individual edge masks. Ranking refused 689
masks. This test excludes the [asymmetric split](ranked.md) by
construction; do not use it to set a bound for arbitrary paths.

Histograms are maximum channel differences binned 0, 1, 2–4, 5–8,
9–16, ≥17. Palette 0 is original. `words` and `blends` give joint /
point; `depth2Cross` counts two-chord sites with all four words.

```text
math multi=1571 admitted=781 depth2=781 depthLimit=0 edges=1562 uniform=0 discovery=21752 centerOpaque=6854 rescan=21752 open=5269 centerAll=6854 rowEdges=7860 rayTerms=659968
math pairs=2644 events=875 sort=773 fragments=2354 updates=3485 clipTests=9372 words=1664/1574 blends=1665/1574 maxAtoms=4 maxDepth=2 depth2Cross=45 coincidentTests=1016 packedTie=0
math rankRefused=2 plainLabelChange=24 absentPoint=0 absentRank=0
math palette=0 point=252,239,248,41,1,0,max:9 ranked=272,318,188,3,0,0,max:6 better=114 worse=2
math palette=1 point=772,5,4,0,0,0,max:2 ranked=774,6,1,0,0,0,max:2 better=3 worse=0
parallax multi=112575 admitted=53343 depth2=14445 depthLimit=0 edges=248155 uniform=162333 discovery=1783641 centerOpaque=168034 rescan=1783641 open=964762 centerAll=584988 rowEdges=924320 rayTerms=72305600
parallax pairs=1271256 events=162966 sort=263379 fragments=300540 updates=513555 clipTests=1918504 words=122174/111998 blends=664815/607236 maxAtoms=16 maxDepth=28 depth2Cross=391 coincidentTests=870136 packedTie=0
parallax rankRefused=689 plainLabelChange=7805 absentPoint=0 absentRank=21
parallax palette=0 point=21645,24671,6845,182,0,0,max:7 ranked=28323,24582,437,1,0,0,max:5 better=11459 worse=1052
parallax palette=1 point=18576,24367,9659,737,4,0,max:11 ranked=25097,26510,1728,8,0,0,max:5 better=12735 worse=812
peakKiB=154828
```

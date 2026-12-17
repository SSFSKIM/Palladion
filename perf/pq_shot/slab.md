# Joint area on every interacting site in two placements

**Use as a numerical reference, not as a fast path.** The joint
measure remains surprisingly small: 366,304 area words versus 322,528
distinct point words on 112,575 interacting pixels in flat art. The
expense here is constructing them. Reducing the count of segment
pairs with repeated equations does not justify grouping by a linear
search and rescanning active and inactive segments at each y break.
Even changing the sweep axis without grouping cuts more scans.

Private `5aff5abcf`, [slab.h](slab.h), [runner](probe.sh) argument
`slab`, Linux GCC 11.4, untimed one TU. Warnings for unused helpers
in other studies. Same two captured f51 placements, crop, paint order,
source-over rounding, original and nonlinear colour-only edit as
[field](field.md), **without** its one-segment-per-draw restriction.
A 64th boundary draw would be refused. Neither placement had one.
Only the multi-edge domain above the last uniform opaque reset;
no inference for independent lighting, final video, a full-opacity
edit, untouched pixels or other frames.

## Derivation and controls

Collect all oriented pieces of each surviving edge drawing in the
row, not just pieces in the pixel. Reduce to affine crossing equations
x = (b y + c)/a on the clipped y support, a positive. Drop crossings
always to the right, and turn crossings always to the left into a
winding change at zero. Canonicalize the triple by its gcd. Group
equal equations on equal supports, retaining **all** signed drawing
updates, not an approximate equality of sampled masks.

Break y at support endpoints, intersections with the pixel sides and
pairwise line intersections inside both supports and the pixel.
Between consecutive breaks crossing order is fixed and successive
widths are affine. One midpoint therefore integrates each interval
exactly in real arithmetic. Walk crossings, apply nonzero or even-odd
fill to the signed counter per drawing, accumulate area by membership.
Coincident crossings leave zero width between updates. This supports
arbitrary segment counts, including turns and multiple contours.
Only one-segment drawings are candidates for rank adjustment.

Compare grouped y to ungrouped y for the same equations, and to a
second traversal with x and y interchanged over separately gathered
columns. The latter is an orthogonal check, **not** an independent
algorithm. On all straight sites also check recursive polygon splitting
from [field.h](field.h). Every site passes the 1e−10 per-word checks
and mass test; grouped y and transposed x agree on both packed
palettes. The calculations use extended-precision intersection
parameters, double area sums and a numerical zero threshold as in
the chord trial. No bit-exact area claim for new shapes. The point
control uses the original full-row 64-ray winding, no slot cap.

## Quality result

| f51, maximum RGB channel error vs box integral | Raw >1 / peak | Pinned >1 / peak | Better / worse |
|---|---:|---:|---:|
| Math original | 758 / 10 | 659 / 10 | 114 / 2 |
| Math edit | 9 / 4 | 6 / 4 | 3 / 0 |
| Flat original | 26,652 / 10 | 19,454 / 10 | 12,905 / 1,536 |
| Flat edit | 24,260 / 14 | 14,979 / 9 | 14,307 / 1,392 |

Of the net 7,198 fewer flat original errors above one code, 6,589
are already accounted for by the 53,343 all-chord sites in the
[earlier trial](field.md). The others see less benefit and retain
the original peak. Pinned ranking gives positive mass to a combination
absent from the area map at 99 sites, raw at zero. This is a warning,
not 99 demonstrated visible cracks: the number says nothing about
colour contrast. See the [exact partition witnesses](ranked.md).
Keeping each named point correct is not by itself a joint measure.

## Construction result

F51 flat: census and rescan 1,783,641 segment contacts each. Gather
470,466 edge-drawing and 288,686 uniform paint entries. The horizontal
input has 5,534,030 line references; the separate raw point control
executes 354,177,920 ray terms, **not** the cost of a competitive mask
compiler. A [lattice lookup](lattice.md) is a stronger point control
than direct per-sample ray tracing. The trial retains both axes and
all checks at once; peak RSS 371,808 KiB is for the harness.

| Flat construction | Key comparisons | Pairs | Slabs | Segment scans | Sort comparisons | Winding updates |
|---|---:|---:|---:|---:|---:|---:|
| Grouped y | 125,833,187 | 4,366,470 | 2,265,202 | 215,062,709 | 186,008,416 | 39,011,090 |
| Direct y | 0 | 6,358,262 | 2,265,202 | 224,590,738 | 209,906,624 | 39,011,090 |
| Direct x | 0 | 6,430,671 | 1,761,449 | 132,354,430 | 187,979,524 | 31,636,865 |

The grouped y sweep saves 1,991,792 pair tests but adds a gcd for
each internal segment and 125.8M key comparisons. Even with free
grouping the number of slabs does not decrease. On math, grouping
nearly halves scans and removes 152,046 sort comparisons for 49,699
key comparisons. Different operations; neither row is a timing.

For recolouring, the two flat books perform 1,598,354 and 1,403,029
Q24 blends per palette respectively. At the same 16-byte stride for
a word and double weight, 5,860,864 vs 5,160,448 bytes, excluding
index, source references, point metadata and map overhead. The
point weights can use far less. The area book peaks at 50 words
in a pixel; the [dense stress](joint.md) already shows this is not
a bound. Geometry edits require discovery and invalidation. The
candidate is a quality reference; it does not displace C12.

A faster construction would have to avoid rescanning a full polygon
row per pixel and rebuilding the whole order at each event. In
particular, far-left segments need only contribute the local winding
at entry and changes to it along the left border. This is a different
producer from making the grouping lookup cheaper.

## Output

`groupedY`, `directY`, `directX` count the three constructions. The old
`pairs=0 events=0 ...` fields on the word-count line belong to the
chord-only boundary algorithm, not run here. `depth2Cross` means
four positive-area combinations, not necessarily a crossing of two
straight lines. `packedTie` counts differences with transposed output;
`clipChecks` counts the independent polygon comparisons. Histogram
bins 0, 1, 2–4, 5–8, 9–16, ≥17.

```text
math multi=1571 admitted=1571 depth2=1571 depthLimit=0 edges=3142 uniform=0 discovery=21752 centerOpaque=6854 rescan=21752 open=5269 centerAll=6854 rowEdges=7976 rayTerms=1656192
math groupedY input=25878 kept=14703 internal=4667 grouped=7283 keyComparisons=49699 rawPairs=7690 pairs=1414 breaks=18919 slabs=7846 scans=49760 sort=96155 weighted=11585 winding=31734 peak=18 peakSlabs=15
math directY input=25878 kept=14703 internal=4667 grouped=14703 keyComparisons=0 rawPairs=7690 pairs=7690 breaks=34913 slabs=7846 scans=100155 sort=248201 weighted=11585 winding=31734 peak=36 peakSlabs=15
math directX input=35126 kept=19527 internal=4815 grouped=19527 keyComparisons=0 rawPairs=7817 pairs=7817 breaks=44343 slabs=8929 scans=165824 sort=359897 weighted=13850 winding=57999 peak=50 peakSlabs=21
math clipChecks=781
math pairs=0 events=0 sort=0 fragments=0 updates=0 clipTests=9372 words=3264/3152 blends=3273/3156 maxAtoms=4 maxDepth=2 depth2Cross=54 coincidentTests=0 packedTie=0
math rankRefused=2 plainLabelChange=24 absentPoint=0 absentRank=0
math palette=0 point=368,445,576,176,6,0,max:10 ranked=388,524,516,138,5,0,max:10 better=114 worse=2
math palette=1 point=1552,10,9,0,0,0,max:4 ranked=1554,11,6,0,0,0,max:4 better=3 worse=0
parallax multi=112575 admitted=112575 depth2=41664 depthLimit=0 edges=470466 uniform=288686 discovery=1783641 centerOpaque=168034 rescan=1783641 open=964762 centerAll=584988 rowEdges=1021366 rayTerms=354177920
parallax groupedY input=5534030 kept=3208355 internal=906019 grouped=2361354 keyComparisons=125833187 rawPairs=6358262 pairs=4366470 breaks=5289300 slabs=2265202 scans=215062709 sort=186008416 weighted=7240031 winding=39011090 peak=487 peakSlabs=336
parallax directY input=5534030 kept=3208355 internal=906019 grouped=3208355 keyComparisons=0 rawPairs=6358262 pairs=6358262 breaks=7230825 slabs=2265202 scans=224590738 sort=209906624 weighted=7240031 winding=39011090 peak=502 peakSlabs=336
parallax directX input=4528777 kept=2629062 internal=915130 grouped=2629062 keyComparisons=0 rawPairs=6430671 pairs=6430671 breaks=6024988 slabs=1761449 scans=132354430 sort=187979524 weighted=6974777 winding=31636865 peak=552 peakSlabs=349
parallax clipChecks=53343
parallax pairs=0 events=0 sort=0 fragments=0 updates=0 clipTests=1918504 words=366304/322528 blends=1598354/1403029 maxAtoms=50 maxDepth=31 depth2Cross=18796 coincidentTests=0 packedTie=0
parallax rankRefused=800 plainLabelChange=8530 absentPoint=0 absentRank=99
parallax palette=0 point=33155,52768,25749,898,5,0,max:10 ranked=40273,52848,18756,694,4,0,max:10 better=12905 worse=1536
parallax palette=1 point=39290,49025,22825,1425,10,0,max:14 ranked=46291,51305,14352,622,5,0,max:9 better=14307 worse=1392
peakKiB=371808
```

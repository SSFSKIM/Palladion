# A local winding trace for continuous coverage

The expensive part of the [two-axis reference](slab.md) was that
every drawing touched in a pixel brought its *entire* row of edges.
A winding trace can replace the exterior geometry exactly. The
certificate for a closed flattened drawing is:

* one **signed** winding at an interior anchor, using the agreed ray
  convention, here the centre;
* each directed segment whose support meets the open pixel, including
  horizontal ones, with its original endpoints (not just the clipped
  ends).

It is independent of paint, neighbouring tile occupancy and other
shapes. It serves both discrete point tests and box integration. It
does not make a sampled population into an area or replace the four
point tests.

## Why these data suffice

Translate the pixel to [0,Q]². Use a ray from the left with strict x
and top-inclusive, bottom-exclusive y. Write W(x,y) = R(x,y) + D(y),
where R uses only retained segments. Every omitted segment active
strictly inside the row lies wholly to the left or right of any
interior x at that y. It cannot switch sides without entering the open
pixel. A left segment contributes its traversal sign; a right segment
contributes zero. At an endpoint in the interior y range a segment
lying exactly on x=0 counts as left. Therefore D is independent of x.

A directed left segment from a to b contributes a +1 jump at a.y
and a −1 at b.y, regardless of traversal direction. A left horizontal
segment contributes two cancelling jumps. Sum these endpoint
incidences over **all** segments at x≤0 and 0<y<Q. The result is zero
at every y by closure. Thus D's jumps are the *negative* of the
retained segments' left endpoint incidences. It is important to include
a retained horizontal segment that starts on the left and ends inside
the pixel, even though it contributes no direct ray intersection.
Border-only contacts need not be retained.

Determine the additive constant from W at the centre minus the
retained ray there, subtracting all jumps through the centre y. A
jump takes effect at equality. This proof works for self-intersections,
holes, coincident contours, unequal subdivision and multiple winding.
Apply even-odd or nonzero fill only after reconstructing W. A boolean
centre bit is not a signed seed.

[trace.h](trace.h) feeds constant intervals of D to the existing
integrator as oriented virtual vertical segments at x=0. It coalesces
jumps with the same y. Repeating a segment |D| times is a deliberately
simple encoding, not a constant bound for high winding. The centre
span iterator exposes the signed winding before applying the fill
rule. Zero is implicit. The same pass still collects actual filled
uniform layers. No read of a previous frame is required.

## Falsifiers and comparisons

The negative control keeps only the constant W(centre)−R(centre),
ignoring left endpoint jumps. The positive check compares reconstructed
**signed values** at all 64 positions against every original row edge,
not just whether fill was nonzero. Also check centre seeds from spans
against full direct rays. Exercise border ties, repeats, multiple
winding, both fill rules, self-crossings and aligned sample ordinates
in 2,048 deterministic synthetic polygons. The stress line is repeated
once per scene; it is the same family, not twice the evidence.

Apply the trace to the same interacting pixels and two palettes as
[slab](slab.md). Compare local grouped and ungrouped horizontal
traversals, unmodified full horizontal and vertical traversals, and
independent recursive clipping on all single-chord sites. The original
bands remain live for reference only. Work counts, not timings.

## Result

Private `e29b7a0ba`, runner argument `slab`, Linux GCC 11.4. Compilation
warned about unused helpers from the earlier comparisons. All point
and weight checks passed and the two palette outputs agreed with the
transposed control at every admitted site. No depth refusals. This
supersedes the full-row construction, not the quality comparison or
the render contract.

| Interacting f51 pixels | Edge draws × pixels | Full y row terms | Open terms | Virtual terms | Wrong masks if constant | Wrong bits |
|---|---:|---:|---:|---:|---:|---:|
| Math | 3,142 | 25,878 | 5,269 | 2,240 | 1,329 | 22,980 |
| Flat | 470,466 | 5,534,030 | 964,762 | 317,878 | 162,255 | 2,667,777 |

The 2,048 stress paths include 217 seeds with magnitude greater than
one and 374 wrong masks for the constant-only control. On flat art
736 centre windings have magnitude greater than one. The largest
absolute exterior offset observed is four, not a bound. A full
implementation can retain signed intervals rather than expanding
them into repeated unit lines.

| Flat | Pair tests | Slabs | Segment scans | Sort comparisons | Key comparisons | Winding updates |
|---|---:|---:|---:|---:|---:|---:|
| Full y | 6,358,262 | 2,265,202 | 224,590,738 | 209,906,624 | 0 | 39,011,090 |
| Full x | 6,430,671 | 1,761,449 | 132,354,430 | 187,979,524 | 0 | 31,636,865 |
| Local y | 6,358,262 | 972,639 | 18,722,788 | 32,538,121 | 0 | 5,589,121 |
| Local grouped y | 4,366,470 | 972,639 | 16,715,727 | 21,140,927 | 6,707,571 | 5,589,121 |

**The win comes from removing irrelevant boundaries**, not from
merging coincident lines. Even ungrouped local y beats both full-band
orientations on scans and sort comparisons. Locality also narrows
the grouping penalty: 6.71M key comparisons instead of the old
125.83M. Grouping still computes 906,019 gcd normalizations. Don't
pick it on operation counts alone. The worst local grouped pixel
still has up to 88 groups; peak slab count is 194, not necessarily
at the same pixel. On math the local grouped result takes 13,239
scans, 37,806 sort and 9,357 key comparisons vs 100,155 scans and
248,201 sort comparisons for direct y.

This includes neither a measured throughput ratio nor a claim of
beating the discrete point compiler. The two census scans, centre
span discovery, local event classification and output in
[slab.md](slab.md) remain. The new producer also tests the local
segments at the centre, gathers and sorts left endpoint events
(198,137 before coalescing on flat art; their sort is not in the
slab table), and constructs the virtual intervals. For random
point queries the same trace works without any line intersections.
A packed trace with four-byte segment indices and a four-byte signed
seed per edge draw-pixel would use 5,740,912 bytes on flat art
before counts, indexing and the shared geometry, versus 3,763,728
bytes for one 64-bit mask per edge draw-pixel without area. A trace
is not the cheapest cache for only the original 64 queries. Its value
is supporting additional point sets and a continuous integral.

## Output

Same counters as [slab](slab.md); `local` and `localGrouped` use
the trace. The constant-offset errors count edge draw-pixels and
bits, **not** composited image errors. RSS includes both reference
bands, the trace, all controls and verification.

```text
math multi=1571 admitted=1571 depth2=1571 depthLimit=0 edges=3142 uniform=0 discovery=21752 centerOpaque=6854 rescan=21752 open=5269 centerAll=6854 rowEdges=7976 rayTerms=1656192
stress fullRowTerms=17422 openTerms=13401 synthetic=782 leftEndpoints=3124 signedSeeds=946 deepSeeds=217 maxAbs=4 constantFails=374 badLanes=6981
math localGrouped input=7509 kept=6907 internal=4667 grouped=3573 keyComparisons=9357 rawPairs=7690 pairs=1414 breaks=11499 slabs=4947 scans=13239 sort=37806 weighted=7594 winding=12474 peak=7 peakSlabs=10
math local input=7509 kept=6907 internal=4667 grouped=6907 keyComparisons=0 rawPairs=7690 pairs=7690 breaks=19321 slabs=4947 scans=25620 sort=99900 weighted=7594 winding=12474 peak=12 peakSlabs=10
math directY input=25878 kept=14703 internal=4667 grouped=14703 keyComparisons=0 rawPairs=7690 pairs=7690 breaks=34913 slabs=7846 scans=100155 sort=248201 weighted=11585 winding=31734 peak=36 peakSlabs=15
math directX input=35126 kept=19527 internal=4815 grouped=19527 keyComparisons=0 rawPairs=7817 pairs=7817 breaks=44343 slabs=8929 scans=165824 sort=359897 weighted=13850 winding=57999 peak=50 peakSlabs=21
math fullRowTerms=25878 openTerms=5269 synthetic=2240 leftEndpoints=1387 signedSeeds=1635 deepSeeds=0 maxAbs=1 constantFails=1329 badLanes=22980
math clipChecks=781
math pairs=0 events=0 sort=0 fragments=0 updates=0 clipTests=9372 words=3264/3152 blends=3273/3156 maxAtoms=4 maxDepth=2 depth2Cross=54 coincidentTests=0 packedTie=0
math rankRefused=2 plainLabelChange=24 absentPoint=0 absentRank=0
math palette=0 point=368,445,576,176,6,0,max:10 ranked=388,524,516,138,5,0,max:10 better=114 worse=2
math palette=1 point=1552,10,9,0,0,0,max:4 ranked=1554,11,6,0,0,0,max:4 better=3 worse=0
parallax multi=112575 admitted=112575 depth2=41664 depthLimit=0 edges=470466 uniform=288686 discovery=1783641 centerOpaque=168034 rescan=1783641 open=964762 centerAll=584988 rowEdges=1021366 rayTerms=354177920
stress fullRowTerms=17422 openTerms=13401 synthetic=782 leftEndpoints=3124 signedSeeds=946 deepSeeds=217 maxAbs=4 constantFails=374 badLanes=6981
parallax localGrouped input=1282640 kept=1223897 internal=906019 grouped=711003 keyComparisons=6707571 rawPairs=6358262 pairs=4366470 breaks=1988598 slabs=972639 scans=16715727 sort=21140927 weighted=3685062 winding=5589121 peak=88 peakSlabs=194
parallax local input=1282640 kept=1223897 internal=906019 grouped=1223897 keyComparisons=0 rawPairs=6358262 pairs=6358262 breaks=3261909 slabs=972639 scans=18722788 sort=32538121 weighted=3685062 winding=5589121 peak=100 peakSlabs=194
parallax directY input=5534030 kept=3208355 internal=906019 grouped=3208355 keyComparisons=0 rawPairs=6358262 pairs=6358262 breaks=7230825 slabs=2265202 scans=224590738 sort=209906624 weighted=7240031 winding=39011090 peak=502 peakSlabs=336
parallax directX input=4528777 kept=2629062 internal=915130 grouped=2629062 keyComparisons=0 rawPairs=6430671 pairs=6430671 breaks=6024988 slabs=1761449 scans=132354430 sort=187979524 weighted=6974777 winding=31636865 peak=552 peakSlabs=349
parallax fullRowTerms=5534030 openTerms=964762 synthetic=317878 leftEndpoints=198137 signedSeeds=217540 deepSeeds=736 maxAbs=4 constantFails=162255 badLanes=2667777
parallax clipChecks=53343
parallax pairs=0 events=0 sort=0 fragments=0 updates=0 clipTests=1918504 words=366304/322528 blends=1598354/1403029 maxAtoms=50 maxDepth=31 depth2Cross=18796 coincidentTests=0 packedTie=0
parallax rankRefused=800 plainLabelChange=8530 absentPoint=0 absentRank=99
parallax palette=0 point=33155,52768,25749,898,5,0,max:10 ranked=40273,52848,18756,694,4,0,max:10 better=12905 worse=1536
parallax palette=1 point=39290,49025,22825,1425,10,0,max:14 ranked=46291,51305,14352,622,5,0,max:9 better=14307 worse=1392
peakKiB=421620
```

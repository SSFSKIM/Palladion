# Between two grid ordinates

**Do not inherit the integer atlas for zoom.** A transformed sample
can lie between the ordinates the compiler checked. Even with the
exact line equation at query time, using the first crossing order across the
grid unit can give the wrong code. Building exact continuous support
is possible. Eagerly storing all the subintervals costs nearly as
much as the ordinary atlas on the dense plate.

[zoom.cpp](zoom.cpp) and [rational.h](rational.h), private
`7b6f55e17`, runner `zoom`, Linux GCC 11.4. Same f51 PDL polylines
and fixed opaque-background point model as [atlas](atlas.md), using
the [individual opaque bypass](shield.md). No new flattening at zoom,
which can magnify the error against the original curves. No change
to any key or production code.

## From discrete samples to continuous supports

The integer packet [lo, hi] now represents the half-open range
[lo, hi+1). Extend each x enclosure through hi+1. Sort fully
participating crossings at lo, breaking ties by increasing slope,
then edge ID. If no adjacent pair reverses at the upper endpoint,
the order is invariant. Identical lines are one tied group. Lines
meeting only at the endpoint need not be: at the exact tie their
deltas at the same x telescope.

Continue refining unresolved packets. At width one, only ordering can
still change because original polygon endpoints have integer y. For
every reversing pair compute the exact rational interior change time
from its two linear equations. Sort and deduplicate the times. Between
successive times traverse one crossing order; roll it back as in the
integer study and use the next order. Check net colour and winner
at the end of each interval. The auxiliary winner state here
checks rollback only; its integer-only event representation is not a
continuous pick stream.

Query positive uniform scales 11/8 then 9/8 about image centre,
plus (379,129) grid units. Preserve all transformed coordinates in
eighths of a grid unit. The inverse view stays within the compiled
ordinate range. Stream records in start order. A rational y endpoint
maps to the **ceiling** in destination eighths; destination sample
positions are integers in those units. The live list only keeps
records until their last intersected row. Fresh bins every projected
source edge anew, with the same angular accelerator and adjacent-
column checks as [camera](camera.md). Verify exact sums before packing
on every pixel. To isolate order error, replace only the support
inside each unstable unit by that of its first interval. Keep the
exact projected carrier coordinates and evaluate the changes as a
separate residual; do not snap the projection itself.

## Falsifier

Black base, white to the right of X=455−Y, overlaid with black
to the right of X=228+Y. In a one-pixel view, zoom by 9/8 around
the origin. The lines swap at Y=113.5. Lane 8 at (384,128) pulls
back to (341⅓,113 7/9), between the lines in the white sliver.
The order at Y=113 would remove this jump entirely. The control
misses one sample and changes the output by four codes. A continuous
atlas has to handle the crossing even though no authored vertex
lies inside the unit.

The losing case reverses the order of 24 translucent edges inside
one unit. 276 inversions, 155 distinct cuts, 3,203 partial records,
179,368 partial bytes and 46,800 compile blends **for one pixel**.
Only 12 fractional records hit the queried pattern. This eager
expansion is not bounded by the number of output samples.

## Results

Both placements matched all fresh pre-round sums at both zooms
(33,177,600 full-frame bytes plus two four-byte witnesses). These
counts separate construction, warm placement and final output.

| Build | Math | Flat |
|---|---:|---:|
| Ambiguous packets at unit width | 154 | 95,119 |
| Pair tests there / reversals | 166 / 154 | 356,186 / 180,852 |
| Maximum distinct cuts in one packet | 1 | 13 |
| Ordinary spans / partial records | 4,511 / 324 | 420,336 / 231,975 |
| Ordinary spans, carriers, background B | 182,308 | 15,543,468 |
| Partial B / activation index B | 18,144 / 19,340 | 12,990,600 / 2,609,244 |
| Sort comparisons: packet / cuts / activation | 266,674 / 770 / 68,534 | 55,808,305 / 752,308 / 16,421,941 |
| Paint blends | 22,465 | 10,647,125 |

| Query | Fresh / compiled records | Fractional records reaching a row's samples | Wrong sums / codes with first interval only | Peak code |
|---|---:|---:|---:|---:|
| Math 11/8 | 20,998 / 16,276 | 17 | 0 / 0 | 0 |
| Math 9/8 | 27,771 / 21,150 | 15 | 0 / 0 | 0 |
| Flat 11/8 | 2,080,936 / 810,130 | 7,387 | 3 / 1 | 1 |
| Flat 9/8 | 2,410,963 / 961,239 | 7,851 | 3 / 3 | 2 |

The near miss matters to **exact reuse**, not necessarily to visible
quality. Don't infer prevalence outside these two pictures. Nor
does the order control test the different operation of rounding
the sample position before geometric projection. On flat art fewer
than 8,000 fractional hits still require a scan of most of the
652,311 start keys. A 65,536-byte allocated active list replaces
a full placed-frame jump list, at the price of the additional
2,609,244-byte index and its cold sort. Total logical flat retained
payload 31,143,312 bytes, excluding direction table, scratch, source
and diagnostic winner arrays; peak RSS includes all controls. The
direction scratch still allocates one integer per carrier. Direct
fresh recomposition has no such retained atlas.

The next structural limit is a rotation. Discarded horizontal
boundaries have zero x-ray effect at the original orientation but
become ordinary visible edges in a rotated view. Merely transforming
the retained lines cannot address them.

## Output

`bytes` excludes `pieceB` and `indexB`. `schedule` is the prefix
of activation keys read, `scans` the row-active record visits.
`naivePacked` uses nonzero / >1 / >4 / peak; fresh and jump
tuples follow [camera](camera.md). No timing or device observation.

```text
case=subgrid
edges=8 bandRefs=8 visits=60 packets=33 sort=78 order=12 refine=11 undo=22 leaves=17 applied=22 blends=20 visible=14 merged=10 spans=2 carriers=2 peakLog=4 peakPacketInput=6 bytes=92 capacity=80
policy=1 checked=11 drawReads=12 frontReads=4 opaque=4 proofs=0 rounded=0 notConstant=0 endpointPass=0 extraBlends=0 bypass=4 bypassTerms=4 transferred=4 winners=20 sameRgb=6
units=1 pairs=1 inversions=1 pieces=2 intervals=2 peakPacket=2 peakCuts=1 cutSort=5 sortIndex=7 pieceB=112 indexB=16
view=corner schedule=4 scans=4 peak=4 activeB=64 fractional=2 changedSupports=2 naiveSum=1 outOfRange=0 naivePacked=1/1/0/4 fresh=4/256/20/0/6/4/40 jump=4/112/16/2/6/2/20 blends=2 outputB=4
case=adverse
edges=96 bandRefs=96 visits=2160 packets=13 sort=18192 order=24 refine=11 undo=3768 leaves=1 applied=3768 blends=46800 visible=3204 merged=0 spans=1 carriers=24 peakLog=48 peakPacketInput=96 bytes=420 capacity=536
policy=1 checked=1 drawReads=15 frontReads=0 opaque=0 proofs=0 rounded=0 notConstant=0 endpointPass=0 extraBlends=0 bypass=0 bypassTerms=0 transferred=0 winners=839 sameRgb=75
units=1 pairs=276 inversions=276 pieces=3203 intervals=156 peakPacket=24 peakCuts=155 cutSort=2557 sortIndex=29759 pieceB=179368 indexB=12816
view=corner schedule=3204 scans=3204 peak=3204 activeB=65536 fractional=12 changedSupports=35 naiveSum=1 outOfRange=0 naivePacked=1/0/0/1 fresh=48/48/0/48/48/0/0 jump=13/13/0/13/13/0/0 blends=5 outputB=4
case=math
edges=6003 bandRefs=6895 visits=238513 packets=74365 sort=266674 order=10350 refine=36102 undo=47502 leaves=37941 applied=48225 blends=22465 visible=36142 merged=31307 spans=4511 carriers=4627 peakLog=56 peakPacketInput=565 bytes=182308 capacity=327680
policy=1 checked=38885 drawReads=42774 frontReads=168 opaque=168 proofs=0 rounded=0 notConstant=0 endpointPass=0 extraBlends=0 bypass=168 bypassTerms=197 transferred=173 winners=36389 sameRgb=247
units=154 pairs=166 inversions=154 pieces=324 intervals=308 peakPacket=3 peakCuts=1 cutSort=770 sortIndex=68534 pieceB=18144 indexB=19340
view=11/8 schedule=4119 scans=8393 peak=75 activeB=2048 fractional=17 changedSupports=0 naiveSum=0 outOfRange=0 naivePacked=0/0/0/0 fresh=9893/425530/83208/15555/20998/3097/32178 jump=7789/327697/63448/13177/16276/2458/25346 blends=11613 outputB=8294400
view=9/8 schedule=4835 scans=10777 peak=94 activeB=2048 fractional=15 changedSupports=13 naiveSum=0 outOfRange=0 naivePacked=0/0/0/0 fresh=13136/495280/104457/27323/27771/4928/51179 jump=10107/379844/78561/21544/21150/3764/38901 blends=14317 outputB=8294400
case=flat
edges=683083 bandRefs=746756 visits=25115340 packets=6428491 sort=55808305 order=2355801 refine=2649126 undo=6082680 leaves=3345844 applied=5487005 blends=10647125 visible=3381053 merged=2728742 spans=420336 carriers=340962 peakLog=1572 peakPacketInput=14886 bytes=15543468 capacity=20971520
policy=1 checked=6391664 drawReads=10714804 frontReads=7011647 opaque=338402 proofs=0 rounded=0 notConstant=0 endpointPass=0 extraBlends=0 bypass=338402 bypassTerms=870183 transferred=669811 winners=1701171 sameRgb=1504
units=95119 pairs=356186 inversions=180852 pieces=231975 intervals=194775 peakPacket=27 peakCuts=13 cutSort=752308 sortIndex=16421941 pieceB=12990600 indexB=2609244
view=11/8 schedule=634545 scans=670458 peak=2134 activeB=65536 fractional=7387 changedSupports=6719 naiveSum=3 outOfRange=0 naivePacked=1/0/0/1 fresh=1131905/40452312/6977124/2124890/2080936/476043/4940551 jump=479052/10834506/2271150/1176681/810130/225900/2344894 blends=1858375 outputB=8294400
view=9/8 schedule=646292 scans=809453 peak=2904 activeB=65536 fractional=7851 changedSupports=7078 naiveSum=3 outOfRange=0 naivePacked=3/1/0/2 fresh=1246880/40179282/7884716/3068727/2410963/571275/5929714 jump=559299/10598856/2472246/1660059/961239/281057/2918033 blends=2150613 outputB=8294400
peakKiB=205080
```

# A directed colour field for an affine camera

The [zoom compiler](zoom.md) emits a horizontal derivative. It
doesn't emit horizontal segments: they never meet a horizontal ray.
Rotating its output as-is loses those boundaries. Can the final
composited field be transformed without referring back to individual
draws? If so, even a reflection that reverses the winding of every
source polygon need not involve a paint sort in the new view.

This is a **fixed plate** representation. The target is fresh point
evaluation of the same frozen polylines under a single nonsingular
affine map with positive denominator, using the numerical convention
of [camera](camera.md). No resnapping, gradients, isolated groups,
analytic area, depth, extra opacity edit or production-key claim.
The method concerns colour only, not the ordinal-visibility diagnostics
in the shared atlas builder. See [shield](shield.md) for why those
can differ.

## Closing the gaps

Orient every nonhorizontal carrier from low y to high y and associate
the signed colour jump seen crossing it in increasing x. Clip its
support to its visible intervals, not to the original viewport.
A colour is piecewise constant on the polygon arrangement. Its
jumps around any point sum to zero because going around a closed
loop returns to the original colour. At every vertex the sum of
outgoing directed jumps therefore equals the sum of incoming jumps.
This applies channel by channel *after* the source-over rounding,
without assuming linearity of the paint stack.

At each integer source y collect the starts (+jump) and ends (−jump)
of all nonhorizontal pieces, at their exact rational x. Scan the
distinct endpoint positions from left to right. The horizontal
flux starts at zero and changes by **minus** this signed sum at each
position. The result between two successive positions is the value
to assign to the horizontal segment pointing right. Require zero
flux at the far end. Horizontal support can begin or end inside a
source line, not just at authored vertices. All source horizontal
edges lie on integer ordinates. Noninteger y cuts arise from
intersections of nonhorizontal lines and introduce no horizontal
support. The argument needs the entire plate; cropping the source
before closure could synthesize false boundary segments.

[affine.cpp](affine.cpp) orders the ordinary and subgrid intervals
by carrier and position. Merge contiguous runs of equal jumps on
one line, retaining exact support endpoints. A token encodes an
integer directly or references an interned rational. Nonhorizontal
supports are in y; horizontal supports use x and one unit-length
line equation per ordinate. The equation can be extrapolated;
membership restricts where it applies.

## Transform and evaluate

For a carrier directed from p to q, the jump across the transformed
line in increasing screen x is the stored jump times

    sign(det M) × sign((M(q−p)).y).

The determinant accounts for the new orientation of the two sides;
the other sign for the direction of a ray crossing. A transformed
horizontal contributes nothing in that view. Retain exact rational
source endpoints through the transform, rounding each transformed
vertical bound **up** to a numerator-grid integer for binning:
samples on that grid are included at the lower end, excluded at the
upper. As before a sample exactly on a boundary sees the strict
left-ray convention. Coincident crossings at the same x telescope;
this matters at a shared vertex. The proof is for the tested bounded
integer arithmetic, not overflow-safe handling of arbitrary inputs.

Bucket each surviving interval at its first destination row; stream
the active list, retiring it at the last row. Project signed
differences into a row accumulator using the angular accelerator,
then prefix-sum. Compare with transformed raw source endpoints binned
fresh, 128-bit side checks and a fresh ordered mask compositor at
every output pixel, before rounding to packed codes. Check a quarter
turn, the reflection (−4,3;3,4)/5 and a skew (5,1;−2,5)/5, all
centred. Negative controls omit the restored horizontal contribution
or forget determinant sign; report invalid ranges before clamping,
and compare clamped packed results. A closed white rectangle makes
the missing orientation explicit: after a quarter turn, **all**
its active boundaries were horizontal in source coordinates.

## Verdict

**A closed field of visible colour jumps can serve this broader
camera family.** It is a credible warm representation for repeated
views of one expensive plate, not a default for cheap or changing
content. On flat art, 2,843 reconstructed horizontal segments among
385,643 total are essential: dropping them changes 1,763,640 packed
pixels at a quarter turn. It is not enough to preserve line equations
and transform the previous ordering.

Private `7018b9371`, runner argument `affine`, Linux GCC 11.4.
The first attempt reached the end of the math quarter turn but
failed the empty-active-set check: records extending below the
viewport had no retirement row. The rerun clips both ends of the
activation range, not the carrier, and all tests passed. The two
full placements × three views give 49,766,400 packed bytes plus
768 bytes for the rectangle. All sums matched independently
rebinned and composited source draws before packing. No timing,
native parity or change to rendering defaults.

### Cold discovery and storage

| f51 | Math | Flat |
|---|---:|---:|
| Original segments | 6,003 | 683,083 |
| Packet comparisons in sorts | 266,674 | 56,805,843 |
| Packet member visits | 238,513 | 25,580,992 |
| Cold paint blends | 22,465 | 10,792,384 |
| Raw ordinary + fractional intervals | 4,835 | 657,868 |
| Coalesced away | 176 | 275,068 |
| Nonhorizontal / restored horizontal | 4,659 / 128 | 382,800 / 2,843 |
| Interval / vertex sort comparisons | 105,799 / 134,347 | 17,116,610 / 14,218,605 |
| Rational key map queries | 332 | 243,779 |
| Payload B | 193,860 | 17,093,428 |
| Vector capacity B | 270,248 | 29,968,896 |

A 24-byte interval references a 16-byte carrier and endpoint tokens;
a noninteger coordinate occupies 24 bytes in the table. The payload
includes background and the original 95,608 rational entries on flat,
of which only 41,488 are referenced after coalescing. Vector capacity
is measured separately and excludes the background. These are not
RSS figures. Construction also uses the raw plate, the recursive
compiler with its diagnostic winner stream, temporary interval and
vertex storage, and the map. The query need not retain any of those
but both it and a fresh control are live in the harness. Peak RSS
214,396 KiB. A plate edit can invalidate all of the jump colours.
A new camera alone does not rebuild this representation.

### Queries

| f51 view | Records fresh → field | Fresh blends | Without horizontal: wrong / peak |
|---|---:|---:|---:|
| Math quarter | 22,957 → 18,690 | 11,858 | 54,438 / 255 |
| Math mirror | 30,192 → 25,234 | 17,120 | 123,269 / 255 |
| Math skew | 29,637 → 23,896 | 16,649 | 117,782 / 255 |
| Flat quarter | 1,474,438 → 517,371 | 1,511,575 | 1,763,640 / 255 |
| Flat mirror | 2,057,801 → 640,978 | 1,982,817 | 1,772,796 / 255 |
| Flat skew | 2,558,526 → 936,411 | 2,204,592 | 1,646,453 / 255 |

The flat mirror also loses 1,832,278 packed pixels if the determinant
sign is ignored. This control has clamping; a broken derivative can
leave the valid range. The strict error checks use no such clamping.

There are no paint blends in the field replay, but each query scans
all intervals to transform and bin their support. In flat skew
369,481 intervals enter bins, 530,154 row visits produce 507,292
nonempty sample masks, and those emit 936,411 records. Bins occupy
6,534,000 allocated payload bytes plus row containers, with 25,704
bytes of allocated active slots, 1,385,848 bytes of direction slots
and a row derivative buffer. There is still a dense prefix and a
full 8,294,400-byte destination. The analogous fresh method also
transforms and bins the original input. Neither a blend count nor
a jump count alone predicts end-to-end speed. In particular math
has few fresh blends, and pure integer motion already has an
exact scroll shortcut.

### Output

`omit` and `orientation` give nonzero / >1 / >4 / peak RGB
errors. `leakRows` counts rows where the incomplete derivative
would not return to its background at the far side. `outside`
counts out-of-range pixels before clamping the omission control.
`capRecords` are column records from restored horizontal edges.
Fresh and jump tuples as in [camera](camera.md). First `bytes`
is the ordinary atlas before partials and closure, not the final
representation (`retainedB`).

```text
case=rectangle
edges=4 bandRefs=4 visits=36 packets=9 sort=28 order=0 refine=5 undo=4 leaves=4 applied=4 blends=2 visible=4 merged=2 spans=2 carriers=2 peakLog=2 peakPacketInput=4 bytes=92 capacity=80
policy=1 checked=2 drawReads=2 frontReads=0 opaque=0 proofs=0 rounded=0 notConstant=0 endpointPass=0 extraBlends=0 bypass=0 bypassTerms=0 transferred=0 winners=4 sameRgb=0
subPackets=0 pairs=0 changes=0 cutSort=0 pieces=0
input=2 joined=0 nonhorizontal=2 horizontal=2 endpoints=4 order=2 vertexSort=7 lookups=0 rational=0 liveRational=0 carriers=4 retainedB=172 capacityB=160
affine=quarter binned=2 horizontal=2 absent=0 visits=10 peak=2 binsB=24 liveB=24 capRecords=10 leakRows=0 outside=0 wrongSums=10 omit=10/10/10/255 orientation=0/0/0/0 fresh=10/640/20/0/10/2/20 jump=10/640/20/0/10/2/20 blends=5 outputB=256
affine=mirror binned=4 horizontal=0 absent=0 visits=14 peak=3 binsB=48 liveB=48 capRecords=22 leakRows=6 outside=8 wrongSums=34 omit=30/30/30/255 orientation=20/20/20/255 fresh=14/590/172/13/36/4/40 jump=14/590/172/13/36/4/40 blends=19 outputB=256
affine=skew binned=4 horizontal=0 absent=0 visits=12 peak=4 binsB=48 liveB=48 capRecords=19 leakRows=5 outside=6 wrongSums=33 omit=29/29/29/255 orientation=0/0/0/0 fresh=12/512/126/39/31/4/42 jump=12/512/126/39/31/4/42 blends=18 outputB=256
case=math
edges=6003 bandRefs=6895 visits=238513 packets=74365 sort=266674 order=10350 refine=36102 undo=47502 leaves=37941 applied=48225 blends=22465 visible=36142 merged=31307 spans=4511 carriers=4627 peakLog=56 peakPacketInput=565 bytes=182308 capacity=327680
policy=1 checked=38885 drawReads=42774 frontReads=168 opaque=168 proofs=0 rounded=0 notConstant=0 endpointPass=0 extraBlends=0 bypass=168 bypassTerms=197 transferred=173 winners=36389 sameRgb=247
subPackets=154 pairs=166 changes=154 cutSort=770 pieces=324
input=4835 joined=176 nonhorizontal=4659 horizontal=128 endpoints=9006 order=105799 vertexSort=134347 lookups=332 rational=160 liveRational=160 carriers=4695 retainedB=193860 capacityB=270248
affine=quarter binned=3684 horizontal=124 absent=979 visits=9367 peak=68 binsB=58248 liveB=816 capRecords=6382 leakRows=95 outside=51994 wrongSums=103699 omit=54438/54437/54400/255 orientation=0/0/0/0 fresh=10892/433940/88029/19364/22957/3873/40471 jump=9063/363456/70033/15944/18690/3109/32531 blends=11858 outputB=8294400
affine=mirror binned=4358 horizontal=0 absent=429 visits=11178 peak=36 binsB=70080 liveB=432 capRecords=6519 leakRows=280 outside=118729 wrongSums=236181 omit=123269/123268/121074/255 orientation=22929/22929/22005/255 fresh=12749/497744/121355/31316/30192/4808/49510 jump=10817/436020/101597/22329/25234/3776/38940 blends=17120 outputB=8294400
affine=skew binned=4230 horizontal=1 absent=556 visits=10421 peak=53 binsB=68208 liveB=636 capRecords=5750 leakRows=237 outside=119585 wrongSums=231411 omit=117782/117780/115516/255 orientation=0/0/0/0 fresh=12652/508566/119675/29199/29637/4579/47323 jump=10019/396592/96790/25037/23896/3643/37700 blends=16649 outputB=8294400
case=flat
edges=683083 bandRefs=758264 visits=25580992 packets=6513949 sort=56805843 order=2420929 refine=2687402 undo=6191681 leaves=3387426 applied=5590197 blends=10792384 visible=3424279 merged=2766411 spans=424704 carriers=344823 peakLog=1570 peakPacketInput=14817 bytes=15710076 capacity=20971520
policy=1 checked=6475944 drawReads=10832437 frontReads=7030706 opaque=343532 proofs=0 rounded=0 notConstant=0 endpointPass=0 extraBlends=0 bypass=343532 bypassTerms=878991 transferred=677348 winners=1743468 sameRgb=1525
subPackets=95589 pairs=360612 changes=182489 cutSort=758276 pieces=233164
input=657868 joined=275068 nonhorizontal=382800 horizontal=2843 endpoints=651076 order=17116610 vertexSort=14218605 lookups=243779 rational=95608 liveRational=41488 carriers=346462 retainedB=17093428 capacityB=29968896
affine=quarter binned=177974 horizontal=3382 absent=204287 visits=272851 peak=933 binsB=3081600 liveB=11196 capRecords=23243 leakRows=1080 outside=1309016 wrongSums=1763640 omit=1763640/1763640/1763640/255 orientation=0/0/0/0 fresh=705325/24245536/5233820/1728328/1474438/305418/3168784 jump=263820/6095481/1583885/834646/517371/139171/1444352 blends=1511575 outputB=8294400
affine=mirror binned=202682 horizontal=86 absent=182875 visits=329562 peak=1099 binsB=3519360 liveB=13188 capRecords=28882 leakRows=1080 outside=848871 wrongSums=1772832 omit=1772796/1772456/1771233/255 orientation=1832278/1832278/1832126/255 fresh=920479/32857306/7703035/2292548/2057801/383513/3983847 jump=318504/8127517/2055411/985690/640978/157867/1639694 blends=1982817 outputB=8294400
affine=skew binned=369481 horizontal=91 absent=16071 visits=530154 peak=2142 binsB=6534000 liveB=25704 capRecords=24603 leakRows=1080 outside=509414 wrongSums=1648840 omit=1646453/1633217/1574467/255 orientation=0/0/0/0 fresh=1222265/39787286/9030983/3138641/2558526/557308/5790558 jump=507292/10298285/2654444/1671798/936411/283267/2942220 blends=2204592 outputB=8294400
peakKiB=214396
```

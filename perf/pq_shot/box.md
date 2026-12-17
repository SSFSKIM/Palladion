# Spatial box filtering without reconstructing pixel interiors

The [affine visibility compiler](affine.md) has already evaluated the
ordered paint stack on either side of every visible boundary. Once
that is done, **integration is linear in the jumps**. There is no
need to re-run the polygon fill rule per pixel or sort intersections
per sample on each new view. Does this change the trade-off between
continuous spatial coverage and the point pattern?

This is a new colour estimator for a fixed flat plate in one view.
It integrates the **encoded** Q24 colour field over one pixel. It
does not apply a temporal transfer function, preserve shutter
correlation with changing 3D samples, change point queries, or
reinterpret existing frame keys. A thin feature can be missed by
the original flattening itself. The mathematical target here is the
snapped polyline arrangement, not the source curves.

## Two evaluators

A directed jump vector J at x(y) contributes J to the colour on its
right in that row, with orientation as in [affine](affine.md).
Restrict y to a pixel row and a fragment's actual support. For
column i integrate the scalar clamp(i+1−x(y),0,1) over that interval.
It is zero before the first affected column and the full interval
height after the last. Store **successive differences** of those
weights times J, then prefix-sum once along the output row starting
from the background. An interval wholly to the left updates the
first column. A horizontal edge has zero height; it contributes
no term along this axis. No assumption of geometric uniformity is
implied by the missing term.

[box.cpp](box.cpp) evaluates that clipped ramp in double by separating
the full and linear parts over the interval's x range. It uses the
midpoint for an interval contained in one column. The control scans
along the **other** axis in extended precision. It splits each
projected line at the cell boundaries and distributes each subpart
between adjacent prefix entries according to its midpoint. These
differ in arithmetic and direction, but share the closed field and
exact integer transformation and are not independent validations
of the source geometry. Check unrounded differences in 8-bit code
units, out-of-range drift and rounded disagreements including
near-half ties. Fresh source-mask replay independently checks the
point projector as in the affine study.

For each pixel record whether all 64 final Q24 RGB values are
identical **after** ordered blending. Distinct paint stacks may
have the same value. Compare the box answer to the point picture
on this subset as well as globally. A second diagnostic flags
pixels where a visible boundary enters the open interior; mark
horizontal edges separately, even though the primary derivative
does not need them. A horizontal white strip covering grid y
[129,143] crosses the whole viewport but misses the pattern entirely.
Check the integral against its known 14/1024 height. This checks
a missed-support case, not just floating-point agreement.

## Placement and memory control

Compare two placements for the double integral. The ordinary
construction projects both endpoints once and retains their x/y
values and the jump in the start-row bucket. The linked construction
stores one 32-bit next index per interval plus one head per row.
It traverses intervals backwards to prepend indices. That gives
the same order as appending the projected geometry, which matters
for floating-point accumulation. At activation it reprojects the
source carrier and endpoints, so there is a cost to saving the
geometry buffer. Require bit identity of the pre-pack doubles as
well as the packed result and the support flags. Neither alternative
has to retain a second image to publish the result.

Both placements still scan all intervals and allocate an active
vector plus a row of three-channel differences. The linked version
projects two y coordinates at binning and four coordinates again
on each admission (plus horizontal diagnostics), instead of four
coordinates once at binning. That is two extra divisions per
admitted interval if none are culled. Gathers by index are no
substitute for measuring locality. The comparison includes neither
a hardware timing nor a proof that the smaller version is faster.

## Result

**Keep the continuous integral as the spatial quality comparison for
a frozen flat plate.** It needs no paint work after field construction.
This is not a recommendation to replace the point queries or import
its output under an existing key. Ordered linked bins save substantial
space without changing the primary result. The unmeasured question
is whether native projection, memory access and publication amortize
the cold [affine compilation](affine.md) on a real camera sequence.

Private `2d59ffe01`, runner `box`, GCC 11.4 on Linux. Same f51
placements and reflection as the affine study. The earlier
`b6dd16494` added support flag values instead of counting set pixels
in `sameEdge`. The rerun corrects that diagnostic, tests it on the
known strip and compares the linked construction. All assertions
passed. The earlier RGB results are unchanged.

| 1080p view | Open-edge pixels | Of those, all 64 same | Point vs area >1 / peak | All 64 same: >1 / peak | Axis packed differences |
|---|---:|---:|---:|---:|---:|
| Math base | 12,453 | 556 | 5,510 / 10 | 48 / 6 | 19 |
| Math mirror | 13,391 | 1,569 | 7,989 / 12 | 213 / 5 | 1 |
| Flat base | 190,080 | 13,368 | 32,324 / 10 | 77 / 4 | 0 |
| Flat mirror | 167,996 | 14,393 | 29,625 / 9 | 60 / 3 | 0 |

Maximum absolute RGB channel differences, not a comparison with
the production hybrid builder. The original 64-point integer sums
matched the fresh control. The two box placements match bit for bit
before and after packing. The independent-direction integral differs
by less than 8×10⁻¹¹ of an 8-bit code unrounded. **Not byte-identical
across axes:** the 20 differing math pixels are all within 10⁻⁶ code
of a half threshold on each affected channel, one code apart. Treat
the axis, precision and accumulation order as part of any deterministic
implementation. The study does not settle tie direction for a
hypothetical exact real integral.

No pixel without an open interior boundary changed in these four
comparisons. In math base, **4,011** pixels have only horizontal
contacts, and 269 differ by more than one code. In flat base the
corresponding counts are 11,980 and 90. A repair mask drawn from
only the boundaries feeding a horizontal sweep would miss them.
The synthetic strip changes all eight top-row pixels from 0 to 3,
with all point colours identical. The orthogonal control and the
known strip integral agree. A test of final sample unanimity is
thus not a geometric certificate.

| View | Field point records | Box row visits | Box column steps | Box derivative writes | Ordinary bin capacity B | Linked bin capacity B |
|---|---:|---:|---:|---:|---:|---:|
| Math base | 19,532 | 9,941 | 13,039 | 22,976 | 299,184 | 23,468 |
| Math mirror | 25,234 | 11,253 | 17,937 | 29,185 | 284,304 | 23,468 |
| Flat base | 940,987 | 532,307 | 628,633 | 1,151,609 | 26,072,832 | 1,546,892 |
| Flat mirror | 640,978 | 329,971 | 429,065 | 746,157 | 14,089,728 | 1,546,892 |

A weighted write and a point record are different operations. For
flat base, the point query also has 2,489,227 projection tests,
1,815,356 direct lane divisions and 2,921,650 direction comparisons.
The linked box query scans all 385,643 intervals and admits 378,634;
it does not use the angular table. It adds 144,408 bytes of allocated
active and row storage to the links. The 17,093,428-byte logical
plate remains, with its own capacity slack. All methods still
prefix-scan or write full frames. Each 1080p result requires
8,294,400 output bytes. Peak RSS includes the independent point
compositor, orthogonal integral, support diagnostics, retained
unrounded validation picture and both placements. No GPU or
throughput measurement.

## Output

`checked` counts pixels. `same` counts unanimous colours, `sameEdge`
their intersection with geometric support. `contact` and `sideOnly`
refer to that same primary-axis support in all passes, not an
independent transpose census. `axis`, `pointError`, `unanimous`,
`noEdge` and `onlySide` give different pixels / >1 / >4 / peak.
`nearHalf` counts differing pixels with all differing channels near
a half code. Other point diagnostics and omission controls are
explained in [affine.md](affine.md).

```text
study=thin
input=2 joined=0 nonhorizontal=2 horizontal=2 endpoints=4 order=2 vertexSort=7 lookups=0 rational=0 liveRational=0 carriers=4 retainedB=172 capacityB=160
affine=base binned=2 horizontal=2 absent=0 visits=2 peak=2 binsB=24 liveB=24 capRecords=0 leakRows=0 outside=0 wrongSums=0 omit=0/0/0/0 orientation=0/0/0/0 fresh=0/0/0/0/0/0/0 jump=0/0/0/0/0/0/0 blends=0 outputB=64
box arcs=2 bins=2 rows=2 columns=0 writes=1 peak=2 binsB=96 slotsB=312 contact=8 sideOnly=8
linked arcs=2 bins=2 rows=2 columns=0 writes=1 peak=2 binsB=24 slotsB=312 contact=8 sideOnly=8
transposed arcs=2 bins=2 rows=16 columns=16 writes=32 peak=2 binsB=160 slotsB=304 contact=8 sideOnly=8
checked=16 worstCodes=0 outsideCodes=0 nearHalf=0 same=16 sameEdge=8 axis=0/0/0/0 pointError=8/8/0/3 unanimous=8/8/0/3 noEdge=0/0/0/0 onlySide=8/8/0/3 outputB=64
study=math
input=4835 joined=176 nonhorizontal=4659 horizontal=128 endpoints=9006 order=105799 vertexSort=134347 lookups=332 rational=160 liveRational=160 carriers=4695 retainedB=193860 capacityB=270248
affine=base binned=4584 horizontal=128 absent=75 visits=9866 peak=90 binsB=73824 liveB=1080 capRecords=0 leakRows=0 outside=0 wrongSums=0 omit=0/0/0/0 orientation=0/0/0/0 fresh=12264/440244/95767/26282/25674/4888/50762 jump=9432/337630/72050/20744/19532/3730/38546 blends=12714 outputB=8294400
box arcs=4659 bins=4659 rows=9941 columns=13039 writes=22976 peak=90 binsB=299184 slotsB=50424 contact=12453 sideOnly=4011
linked arcs=4659 bins=4659 rows=9941 columns=13039 writes=22976 peak=90 binsB=23468 slotsB=52248 contact=12453 sideOnly=4011
transposed arcs=4663 bins=4663 rows=11903 columns=14710 writes=29386 peak=68 binsB=491760 slotsB=57328 contact=12453 sideOnly=4011
checked=2073600 worstCodes=4.78327e-11 outsideCodes=8.29415e-17 nearHalf=19 same=2061703 sameEdge=556 axis=19/0/0/1 pointError=11027/5510/830/10 unanimous=248/48/1/6 noEdge=0/0/0/0 onlySide=3659/269/0/2 outputB=8294400
affine=mirror binned=4358 horizontal=0 absent=429 visits=11178 peak=36 binsB=70080 liveB=432 capRecords=6519 leakRows=280 outside=118729 wrongSums=236181 omit=123269/123268/121074/255 orientation=22929/22929/22005/255 fresh=12749/497744/121355/31316/30192/4808/49510 jump=10817/436020/101597/22329/25234/3776/38940 blends=17120 outputB=8294400
box arcs=4787 bins=4433 rows=11253 columns=17937 writes=29185 peak=36 binsB=284304 slotsB=47832 contact=13391 sideOnly=0
linked arcs=4787 bins=4433 rows=11253 columns=17937 writes=29185 peak=36 binsB=23468 slotsB=49176 contact=13391 sideOnly=0
transposed arcs=4787 bins=4787 rows=12351 columns=17933 writes=35897 peak=31 binsB=510160 slotsB=54368 contact=13391 sideOnly=0
checked=2073600 worstCodes=6.99836e-11 outsideCodes=8.29415e-17 nearHalf=1 same=2061778 sameEdge=1569 axis=1/0/0/1 pointError=10864/7989/1666/12 unanimous=954/213/1/5 noEdge=0/0/0/0 onlySide=0/0/0/0 outputB=8294400
study=flat
input=657868 joined=275068 nonhorizontal=382800 horizontal=2843 endpoints=651076 order=17116610 vertexSort=14218605 lookups=243779 rational=95608 liveRational=41488 carriers=346462 retainedB=17093428 capacityB=29968896
affine=base binned=375502 horizontal=2843 absent=7298 visits=529122 peak=1944 binsB=6490560 liveB=23328 capRecords=0 leakRows=0 outside=0 wrongSums=0 omit=0/0/0/0 orientation=0/0/0/0 fresh=1220050/37441748/8044779/3585891/2478647/577758/5996824 jump=506926/9853756/2489227/1815356/940987/281429/2921650 blends=2216626 outputB=8294400
box arcs=382800 bins=378634 rows=532307 columns=628633 writes=1151609 peak=1972 binsB=26072832 slotsB=140760 contact=190080 sideOnly=11980
linked arcs=382800 bins=378634 rows=532307 columns=628633 writes=1151609 peak=1972 binsB=1546892 slotsB=144408 contact=190080 sideOnly=11980
transposed arcs=382342 bins=347588 rows=525918 columns=626190 writes=1253760 peak=1278 binsB=40124240 slotsB=154128 contact=190080 sideOnly=11980
checked=2073600 worstCodes=6.052e-11 outsideCodes=3.9259e-15 nearHalf=0 same=1896888 sameEdge=13368 axis=0/0/0/0 pointError=114941/32324/1060/10 unanimous=2834/77/0/4 noEdge=0/0/0/0 onlySide=5411/90/0/2 outputB=8294400
affine=mirror binned=202682 horizontal=86 absent=182875 visits=329562 peak=1099 binsB=3519360 liveB=13188 capRecords=28882 leakRows=1080 outside=848871 wrongSums=1772832 omit=1772796/1772456/1771233/255 orientation=1832278/1832278/1832126/255 fresh=920479/32857306/7703035/2292548/2057801/383513/3983847 jump=318504/8127517/2055411/985690/640978/157867/1639694 blends=1982817 outputB=8294400
box arcs=385557 bins=203085 rows=329971 columns=429065 writes=746157 peak=1106 binsB=14089728 slotsB=99192 contact=167996 sideOnly=0
linked arcs=385557 bins=203085 rows=329971 columns=429065 writes=746157 peak=1106 binsB=1546892 slotsB=144408 contact=167996 sideOnly=0
transposed arcs=385552 bins=381461 rows=570155 columns=429064 writes=1080006 peak=1292 binsB=43895360 slotsB=155248 contact=167996 sideOnly=0
checked=2073600 worstCodes=7.87313e-11 outsideCodes=1.86618e-14 nearHalf=0 same=1919997 sameEdge=14393 axis=0/0/0/0 pointError=100453/29625/813/9 unanimous=2568/60/0/3 noEdge=0/0/0/0 onlySide=0/0/0/0 outputB=8294400
peakKiB=216368
```

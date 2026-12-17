# Recovering new sample rows from stable visibility packets

The [horizontal camera](camera.md) bakes colour jumps on 64 sample
ordinates per pixel row. A vertical subpixel move can reveal detail
on **none** of those ordinates. Can we compile the actual visible
boundaries on a whole y grid without paying for a dense set of
extra phases?

Use the same frozen f51 pictures and numerical contract. Cover
**all integer y in units of 1/1024 pixel** from one pixel above the
viewport to the bottom, not just the requested 64. Translate down
by 0…1024 grid units before applying the same affine x map. No
specialization for a requested phase, no chronological frame order,
no change to tessellation, mask pattern or any production key.
An unguarded rotation, change of clipping before compilation, or
nonintegral inverse y is not supported.

## Compiler

Start with eight-pixel bands of inclusive integer y values. For
each band conservatively bound every active edge's x through its
clipped endpoints. **Include inactive upper endpoints as links**
when a line terminates inside the band. Keep horizontal pieces at
interior change heights too. Floor both bounds to grid cells and
merge overlapping cell intervals transitively into packets.

1. At any y the crossing order between packets is fixed. Within
   each packet the **net signed winding change for every draw** is
   constant. At a vertex above the low endpoint and at or below the
   high endpoint, all incident pieces share a grid cell. This also
   holds through a horizontal chain. The signed changes at that
   vertex cancel for a closed contour; no other y can change net
   winding. At the low endpoint the inclusive/exclusive convention
   already fixes the incoming state. Two different packets need
   not contain the same number of intersections.
2. A packet is stable if every piece crosses at every ordinate
   and the sorted x order **including tie groups** agrees at both
   ends. Check exact rational order at the first y and every adjacent
   relation at the last. Linear differences ensure the intervening
   order. Emit the colour differences once for the whole range.
3. For an unresolved packet, split y in two and repartition just its
   pieces. Traverse the lower half with the incoming winding and
   active paints. Roll back its crossing journal, restore the input
   colour and traverse the other half. By (1) the outgoing signed
   state is valid for the next packet across the entire range.
   The probe checks that the outgoing colours agree and the band
   ends at zero winding. A singleton always terminates: horizontal
   links are unnecessary when there is no change height.
4. Join consecutive y intervals of one carrier when its colour
   difference is identical. A record is a line index, two grid
   ordinates and three signed Q24 differences. At query time
   translate each interval, intersect it with the sample pattern
   in the rows it reaches, and emit the same derivative as in
   [camera.cpp](camera.cpp). An empty lane set can now reject a
   perfectly valid visible piece.

This is unlike using connected packets as coarse masks on every
query. They are a **construction** tool; the query only needs visible
jumps and their carriers. The harness also keeps the source and
constructor scratch for validation. The price of discovering an unstable order
is charged to building the reusable representation.

## Controls

Independently move every source segment in y and rebuild its lane
bins for each fresh query. Use the strong fresh angular projector
and independent transformed-endpoint side checks from the previous
trial. Require exact unrounded RGB sums at every output pixel,
including borders. Compare with inverse nearest and bilinear reuse
of the packed base in two dimensions on the shared domain. A
source-line position is transformed after applying y translation,
so the inverse removes the x shear using destination y.

The all-tile witness places a horizontal white strip of height
**1/1024 px** on each 16th row at y=[127,128) grid units within
that row, extending beyond both sides. No original point sees it.
Translate down one grid unit and lane 8 at y=128 sees it everywhere.
The base is indistinguishable from an empty picture. Every 16×16
tile must now change, including the last partial row. This is a
deliberate point-sampling falsifier, not a desirable artistic effect
or an error bound on continuous coverage.

## Result

**Prefer stable packets to the fixed-row compiler for this model.**
Building a representation for all 1,024 subpixel phases took fewer
sort comparisons, fewer blends and fewer retained bytes than building
one for the original 64 sample ordinates per row. That is not a
measured speedup. Bounds, subdivision, exact order tests and undo
all have a cost. The controlled affine lookup still saves substantial
projection and paint work on flat art. On math the destination scan
remains disproportionate to the small fresh interval count.

Private `890cf6cb4`, [atlas.cpp](atlas.cpp), runner `atlas`, Linux
GCC 11.4. All ten 1080p results agreed at the integer sums before
packing. 82,944,000 destination bytes including the two synthetic
outputs. The compiler covers the full ordinate range by construction;
the numerical comparison is at **four** views of each captured
position, not an exhaustive render of every phase. One y guard row
above the viewport supports the tested 0…1 pixel range. A broader
integer pan would need matching source bands or an explicit miss.

| Build | Sort comparisons | Additional endpoint-order tests | Paint blends | Retained payload B |
|---|---:|---:|---:|---:|
| Math fixed rows | 1,791,658 | — | 228,373 | 297,616 |
| Math stable packets | 269,415 | 9,333 | 22,614 | 182,620 |
| Flat fixed rows | 430,468,209 | — | 63,228,926 | 17,398,920 |
| Flat stable packets | 67,872,912 | 3,247,980 | 16,063,643 | 14,421,140 |

Flat required 746,756 band entries, 32,395,042 candidate visits in
recursive ranges, 3,524,273 splits and 7,750,966 reversed crossings
besides 7,824,486 forward updates. Of 3,147,899 nonzero changes,
2,773,298 continued a previous interval for the carrier. The final
374,601 intervals and 339,419 lines occupy 24 and 16 bytes each
plus a 12-byte background. Vector capacity was 20,971,520 bytes,
not counting the original source, temporary interval sets, index or
the y-placement output. This isn't a free cache for a single move:
the cold blend count alone exceeds seven fresh affine queries on
flat art. Do not sum unlike counts to predict break-even.

| Flat query | Y shift (grid) | Placement visits / active | Fresh / jump destination records | Fresh / jump direct divisions |
|---|---:|---:|---:|---:|
| Base | 0 | 528,141 / 506,438 | 2,478,647 / 940,229 | 3,585,891 / 1,813,472 |
| X stretch + shear | 779 | 527,945 / 506,096 | 2,392,980 / 898,318 | 3,386,541 / 1,670,127 |
| Y only | 1 | 528,156 / 506,383 | 2,478,793 / 940,178 | 3,587,438 / 1,813,700 |
| Half pixel on both axes | 512 | 527,960 / 506,288 | 2,474,713 / 940,374 | 3,591,927 / 1,813,948 |

The affine x part is the [same camera](camera.md) as before. The
query copies and shifts every retained carrier, walks all spans,
materializes active jumps and then projects them. For the flat
affine view, 506,096 × 24 bytes of placed jumps plus 339,419 × 16
bytes of shifted lines are an additional **17,577,008** logical
bytes. Materializing these alongside the interval representation
is a peak memory liability even before capacity slack, 32-bit
direction slots and the common direction table. A fused row emitter
could stream them but wasn't measured. Fresh also rebuilds shifted
source bins; the proof harness retains control copies. Peak process
RSS 215,824 KiB includes all controls. Each method still writes
8,294,400 bytes per image.

| View | Changed 16×16 tiles | Changed pixels | Nearest wrong / peak | Bilinear wrong / peak |
|---|---:|---:|---:|---:|
| All-tile +1 grid y | 8,160 | 130,560 | 128,640 / 4 | 128,640 / 4 |
| Math affine | 727 | 43,628 | 15,226 / 155 | 25,908 / 108 |
| Flat affine | 6,592 | 1,219,304 | 196,490 / 124 | 295,474 / 73 |
| Flat +1 grid y | 2,690 | 7,913 | 7,912 / 7 | 7,912 / 7 |
| Flat half both | 5,113 | 226,131 | 225,964 / 169 | 307,851 / 84 |

Warp comparisons exclude 1,920 unavailable border pixels except
2,999 for the half-pixel move on both axes. The synthetic example
is deliberately **not** a speed win: both methods issue only 136
destination records. A full dirty-tile count can indicate a poor
match for screen-space reuse without demonstrating expensive fresh
rendering. On math affine the fresh method emits only 15,564
constant intervals even as the jump implementation scans all
2,073,600 output pixels. Keep integer scroll for aligned overlap,
and use fresh evaluation on one-off or unsupported changes.

## Output

As in [camera](camera.md), `fresh` and `jump` are input records /
affected lanes / projection tests / direct lane divisions / output
records / distinct assigned directions / direction comparisons.
`fixed`, `near`, `linear` are nonzero / >1 / >4 / peak absolute
RGB channel change. `placement` shows records visited, empty and
active before x projection. `peakPacketInput` is the largest list
entering a partition, not the final size of a single packet.

```text
study=allTiles w=1920 h=1080
edges=272 bandRefs=272 visits=6392 packets=1020 sort=4624 order=0 refine=884 undo=136 leaves=136 applied=136 blends=68 visible=136 merged=0 spans=136 carriers=136 peakLog=2 peakPacketInput=4 bytes=5452 capacity=10240
placement shift=0 visits=136 empty=136 active=0 srcRefs=0
camera=base fresh=0/0/0/0/0/0/0 jump=0/0/0/0/0/0/0 suffix=0 blends=0 intervals=1080 packedRuns=1080 outputB=8294400
placement shift=1 visits=136 empty=0 active=136 srcRefs=136
camera=verticalTie fresh=136/136/0/136/136/0/0 jump=136/136/0/136/136/0/0 suffix=68 blends=68 intervals=1080 packedRuns=1080 outputB=8294400 fixed=130560/130560/0/4 dirty16=8160/8160 interior=2071680 new=1920 scrollExact=0 near=128640/128640/0/4 linear=128640/128640/0/4
study=math w=1920 h=1080
edges=6003 bandRefs=6895 visits=240787 packets=75702 sort=269415 order=9333 refine=36581 undo=48088 leaves=39121 applied=48982 blends=22614 visible=36130 merged=31552 spans=4578 carriers=4546 peakLog=56 peakPacketInput=565 bytes=182620 capacity=327680
placement shift=0 visits=9860 empty=432 active=9428 srcRefs=12264
camera=base fresh=12264/440244/95767/26282/25674/4888/50762 jump=9428/337602/72046/20722/19524/3728/38524 suffix=12661 blends=12714 intervals=15084 packedRuns=13993 outputB=8294400
placement shift=779 visits=9851 empty=450 active=9401 srcRefs=12247
camera=affine fresh=12247/440234/98108/28340/26084/4897/51306 jump=9401/337624/73281/22328/19787/3737/39207 suffix=13246 blends=13302 intervals=15564 packedRuns=14406 outputB=8294400 fixed=43628/43628/42958/255 dirty16=727/8160 interior=2071680 new=1920 scrollExact=0 near=15226/15223/14237/155 linear=25908/24816/22644/108
placement shift=1 visits=9869 empty=456 active=9413 srcRefs=12264
camera=verticalTie fresh=12264/440276/95764/26323/25690/4891/50791 jump=9413/337638/72057/20723/19520/3731/38555 suffix=12659 blends=12712 intervals=15085 packedRuns=13993 outputB=8294400 fixed=430/430/2/8 dirty16=138/8160 interior=2071680 new=1920 scrollExact=0 near=430/430/2/8 linear=430/430/2/8
placement shift=512 visits=9822 empty=406 active=9416 srcRefs=12227
camera=halfBoth fresh=12227/440244/94286/27062/25545/4897/50857 jump=9416/337602/71341/20920/19479/3737/38619 suffix=12544 blends=12600 intervals=14973 packedRuns=13908 outputB=8294400 fixed=16815/16814/16062/203 dirty16=453/8160 interior=2070601 new=2999 scrollExact=0 near=16815/16814/16062/203 linear=23472/22888/20168/137
study=flat w=1920 h=1080
edges=683083 bandRefs=746756 visits=32395042 packets=8508665 sort=67872912 order=3247980 refine=3524273 undo=7750966 leaves=4984392 applied=7824486 blends=16063643 visible=3147899 merged=2773298 spans=374601 carriers=339419 peakLog=1580 peakPacketInput=14886 bytes=14421140 capacity=20971520
placement shift=0 visits=528141 empty=21703 active=506438 srcRefs=1220050
camera=base fresh=1220050/37441748/8044779/3585891/2478647/577758/5996824 jump=506438/9851185/2488690/1813472/940229/281163/2918880 suffix=2049780 blends=2216626 intervals=423521 packedRuns=236542 outputB=8294400
placement shift=779 visits=527945 empty=21849 active=506096 srcRefs=1220021
camera=affine fresh=1220021/37431152/7616387/3386541/2392980/577676/6003064 jump=506096/9848982/2318536/1670127/898318/281307/2922257 suffix=2001457 blends=2165895 intervals=405811 packedRuns=224367 outputB=8294400 fixed=1219304/1213903/1198852/227 dirty16=6592/8160 interior=2071680 new=1920 scrollExact=0 near=196490/176676/133608/124 linear=295474/242153/161484/73
placement shift=1 visits=528156 empty=21773 active=506383 srcRefs=1220017
camera=verticalTie fresh=1220017/37441878/8043432/3587438/2478793/577848/5997732 jump=506383/9851188/2488140/1813700/940178/281150/2918711 suffix=2049660 blends=2216385 intervals=423510 packedRuns=236549 outputB=8294400 fixed=7913/2827/8/7 dirty16=2690/8160 interior=2071680 new=1920 scrollExact=0 near=7912/2826/8/7 linear=7912/2826/8/7
placement shift=512 visits=527960 empty=21672 active=506288 srcRefs=1219506
camera=halfBoth fresh=1219506/37434602/8025116/3591927/2474713/577892/5998206 jump=506288/9849591/2487022/1813948/940374/281263/2919930 suffix=2046654 blends=2214310 intervals=423092 packedRuns=235983 outputB=8294400 fixed=226131/209607/172719/169 dirty16=5113/8160 interior=2070601 new=2999 scrollExact=0 near=225964/209448/172582/169 linear=307851/262915/190058/84
peakKiB=215824
```

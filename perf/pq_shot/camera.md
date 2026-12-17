# Transport the jumps, not the pixels

A global camera move can change almost every screen tile without
changing a single ordering or colour in the artwork. In a restricted
but useful family, compile the already **composited** colour field
into directed jumps along horizontal sample lines. Moving the camera
then needs no per-drawing winding or blending. Test this against fresh
evaluation of the same transformed picture, not just against a dirty
rectangle. This is not the earlier per-actor [packet](actors.md)
approach: it discards hidden boundaries and bakes all paint choices.

## Which cameras?

Freeze a snapped 2D picture. In grid units of 1/1024 pixel, support

    X' = (A X + B (Y − H/2) + T) / 1024
    Y' = Y

with integer parameters in the tested range and A positive. This
includes fractional horizontal translation, shear and anisotropic
scale together. Do **not** round transformed vertices again. Each
sample keeps its y; points in that row keep their x order and all
ties. The same carrier edge gives the location of a jump in any
supported camera. Retain offscreen crossings too: a camera edit
can reveal unseen drawing, not just old pixels. This does not need
a previous frame or a motion path.

An arbitrary rotation or fractional change in y changes the queried
sample rows. A layer moving independently of its neighbours can change
visibility. Either invalidates the proof. A palette revision can
uncover a previously zero colour difference. Rebuild or bypass in
all these cases. Even in-family, ordinary screen-space flattening,
re-snapping, camera-dependent ink, analytic coverage and capped slot
resolution are **not** the numerical contract of this experiment.

## Construction

Use W-math and W-illus-flat at f51 as in [the initial probe](README.md),
GCC C++ standalone CPU, with the full 1920×1080 grid. Flatten and
snap at the base view once. Both arms get the resulting polylines and
the same exact y-lane membership. Strict sample x greater than the
edge, half-open y, signed winding before fill rule. Q24 encoded
premultiplied paints over the fixed opaque background. No shutter,
labelled alpha, IDs, exposure, device copy or file encoding.

At each of the 64 sample ordinates in a pixel row sort rational line
intersections by exact cross multiplication. Apply each equal-x
group atomically. Maintain the covered drawings in paint order;
composite the suffix from the latest covering opaque paint. Emit
the **signed difference** between this result and the colour before
the group. Keep one of its edges as coordinate carrier and drop zero
differences. Adjacent uses of the same carrier and difference in the
same pixel row can share one record with a mask of affected lanes.
Unused carrier geometry is omitted from the film.

In any new view, start every row at 64 times the background. Each
jump contributes its difference times the number of lanes first
crossed in a given column to the horizontal derivative of the sum.
A prefix pass produces the exact channel sums. This is integer
telescoping **after** source-over rounding, not a reassociation of
rounded blends. Large positive and negative intermediate changes
use signed 64-bit accumulators. Column zero collects crossings before
the viewport; a final sentinel must return to the background.

## Controls

* Fresh uses the same [direction-order accelerator](directions.h)
  as the film: with the transformed slope, extremal projections
  and binary search determine exact lane subsets; enumerate lanes
  directly when the conservative search count would lose. This
  avoids treating independent per-lane division as the only available
  fresh implementation. Both arms charge direction lookups once
  per participating line per query. Translation alone permits reuse
  of those indices on **both** arms.
* Fresh buckets all affected lanes by column per edge and tracks
  signed winding independently per draw and sample. It applies
  ordered mask splits after a whole-pixel opaque cut. No rational
  crossing sort or film binding. To check the shared accelerator,
  transform both endpoints first and independently test every
  emitted fresh lane against the exact 128-bit side predicate in
  the two adjacent columns, including clipped ends. Check every
  lane exactly once and compare all pre-pack sums and full packed
  output. The shared input polygons and lane y bins are not
  independently validated by that comparison.
* Compare each new output to the base, recording changed 16×16
  tiles. Separately inverse-map the pixel centre and sample the old
  packed picture by nearest or linear interpolation in encoded
  values. Do not extrapolate at borders: report unavailable sites.
  A whole-pixel scroll should match exactly in the shared viewport.
  It needs only copying or indirection and fresh exposed borders;
  that is a stronger special case than rerunning all jumps.
* Counterexample: put a white half-plane's left edge at local x=383
  in pixel 2. Lane 8 samples x=384. Move right by **1/1024 pixel**.
  Strict side changes to a miss on equality. The previous packed
  pixel cannot determine the distance of its nearest crossing to
  the next sample. Nearest and linear filtering of the old codes
  are comparison arms, not exact repairs.

## Measurements and verdict

Private [camera.cpp](camera.cpp) at `0715babaa`, runner argument
`camera`, Linux GCC 11.4, untimed serial. Identity, horizontal +37,
+37.5, affine shear and +1/1024 px, in that order but independently
addressed. The affine case uses A=1152, B=−97, T=−64·1920·1024+381·1024,
so it expands x about image centre with a small additional shift.
All pre-round sums matched; the ten full queries wrote 82,944,000
RGBA8 bytes. This tests two fixed drawings and constructed cameras,
not the original time evolution or native renderer.

| f51 | Nonhorizontal source edges | Line × row records | Cold crossings | Rational sort comparisons | Cold blends | Visible jumps before → after grouping |
|---|---:|---:|---:|---:|---:|---:|
| Math | 5,795 | 12,264 | 440,244 | 1,791,658 | 228,373 | 337,602 → 9,428 |
| Flat | 665,856 | 1,220,050 | 37,441,748 | 430,468,209 | 63,228,926 | 9,851,185 → 504,917 |

| Shear query | Projection tests | Direct lane divisions | Column records | Blends |
|---|---:|---:|---:|---:|
| Math fresh | 98,168 | 28,482 | 26,168 | 13,271 |
| Math jumps | 73,179 | 22,398 | 19,825 | 0 |
| Flat fresh | 7,609,644 | 3,380,634 | 2,391,838 | 2,165,941 |
| Flat jumps | 2,312,844 | 1,674,158 | 896,962 | 0 |

Every query writes a full frame. The jump path adds a dense scan of
2,073,600 pixels; the fresh path instead has 405,821 constant intervals
on flat shear and just 15,565 on math. Both could use sparse row
expansion. The accelerators also performed 6,003,763 vs 2,921,996
direction comparisons on flat shear, and 51,213 vs 39,112 on math.
A retained line-direction cache amortizes this only if A and B stay
fixed. It does not invalidate the film when changed. The table itself
is shared (1,268 orders, [actors](actors.md)). No measured runtime
ratio. Even counting **only** blends on flat, the cold compiler uses
more than 29 fresh shear queries' worth. That is a ratio of like work,
not a prediction of the overall crossover.

| f51 | Logical source B | Logical jump B | Allocated line and jump vectors B | Finished RGBA8 B |
|---|---:|---:|---:|---:|
| Math | 307,121 | 297,616 | 469,040 | 8,294,400 |
| Flat | 28,132,979 | 17,398,920 | 25,747,520 | 8,294,400 |

Charge 20 bytes per source edge, 12 per edge-row, 17 per draw;
16 per retained line, 24 per jump, 12 background bytes for the film.
Both have 32-bit row offsets and sentinel. Logical comparison excludes
alignment, separate source asset, allocator, query scratch, dense
destination and the common direction table. Source plus film must
coexist in construction. On flat, retaining the source for edit
fallback adds the film cost, not the difference. A finished integer
pan is much cheaper: the old picture supplies 2,033,640 exact pixels,
leaving 39,960 new ones at the border. A precise scroll or indirection
should handle that case before considering any field.

| Camera | Changed 16×16 tiles / 8,160 | Nearest wrong / peak | Linear wrong / peak | Unavailable |
|---|---:|---:|---:|---:|
| Math +37.5 | 612 | 10,479 / 143 | 12,801 / 111 | 41,040 |
| Math shear | 653 | 9,515 / 139 | 14,046 / 103 | 0 |
| Flat +37 | 6,449 | 0 / 0 | 0 / 0 | 39,960 |
| Flat +37.5 | 6,462 | 193,824 / 112 | 221,328 / 70 | 41,040 |
| Flat shear | 6,581 | 162,795 / 118 | 209,942 / 76 | 0 |
| Flat +1/1024 | 2,611 | 7,065 / 5 | 7,065 / 5 | 1,080 |

Tile counts use actual packed differences, not predicted dirty
bounds. Neither captured shot has all tiles changed. The white
half-plane probe changes 159→155 on an exact tie. Moving the initial
edge back by one more grid unit would leave the old word unchanged
and miss the transition on that same move. Thus the old packed
image cannot decide the correct repair in general.

**Keep only for repeated camera exploration of one immutable plate.**
Math has little occlusion to amortize, the required dense scan dwarfs
its interval count, and many unrelated shots won't keep the same
vertical grid. The affine result isolates a real warm saving on dense
art, not a recommendation to replace dirty rectangles generally.
The restriction is fixed sample y: a fractional vertical pan can
change which edges exist and which order they have. The subsequent
[stable packet study](atlas.md) handles this on an integer grid.

## Output

`fresh` and `jump` tuples give input records / affected lanes /
projection tests / direct lanes / destination records / assigned
directions / lookup comparisons. `fixed`, `near`, `linear` are
different pixels / >1 / >4 / peak, max absolute RGB-channel
difference, compared with the fixed previous coordinate or the two
inverse-warp controls respectively. Peak RSS includes the controls.

```text
study=tie w=5 h=1
sourceEdges=2 edgeRows=2 drawn=1 srcB=89 crossings=128 sort=128 buckets=128 liveChanges=128 suffixTests=64 blends=64 peakCross=2 visible=128 jumps=2 usedLines=2 filmB=100 capacity=104
camera=identity fresh=2/128/10/0/3/2/20 jump=2/128/10/0/3/2/20 suffix=2 blends=2 intervals=3 packedRuns=3 outputB=20
camera=oneGrid fresh=2/128/10/0/3/2/20 jump=2/128/10/0/3/2/20 suffix=2 blends=2 intervals=3 packedRuns=3 outputB=20 fixed=1/1/0/4 dirty16=1/1 interior=4 new=1 scrollExact=0 near=1/1/0/4 linear=1/1/0/4
tie=159->155
study=math w=1920 h=1080
sourceEdges=5795 edgeRows=12264 drawn=2337 srcB=307121 crossings=440244 sort=1791658 buckets=396317 liveChanges=388666 suffixTests=228373 blends=228373 peakCross=64 visible=337602 jumps=9428 usedLines=4188 filmB=297616 capacity=469040
camera=identity fresh=12264/440244/95767/26282/25674/4888/50762 jump=9428/337602/72046/20722/19524/3728/38524 suffix=12661 blends=12714 intervals=15084 packedRuns=13993 outputB=8294400
camera=pan37 fresh=12264/440244/95767/26282/25674/4888/50762 jump=9428/337602/72046/20722/19524/3728/38524 suffix=12661 blends=12714 intervals=15084 packedRuns=13993 outputB=8294400 fixed=35679/35679/35075/255 dirty16=607/8160 interior=2033640 new=39960 scrollExact=2033640 near=0/0/0/0 linear=0/0/0/0
camera=pan37.5 fresh=12264/440244/95625/26447/25694/4888/50762 jump=9428/337602/72039/20792/19552/3728/38524 suffix=12661 blends=12719 intervals=15081 packedRuns=14003 outputB=8294400 fixed=36209/36209/35653/255 dirty16=612/8160 interior=2032560 new=41040 scrollExact=0 near=10479/10477/9848/143 linear=12801/12550/9711/111
camera=shear fresh=12264/440244/98168/28482/26168/4888/51213 jump=9428/337602/73179/22398/19825/3728/39112 suffix=13217 blends=13271 intervals=15565 packedRuns=14386 outputB=8294400 fixed=37584/37584/36944/255 dirty16=653/8160 interior=2073600 new=0 scrollExact=0 near=9515/9512/8329/139 linear=14046/13134/10695/103
camera=oneGrid fresh=12264/440244/95737/26282/25670/4888/50762 jump=9428/337602/72021/20722/19523/3728/38524 suffix=12659 blends=12712 intervals=15083 packedRuns=13993 outputB=8294400 fixed=178/178/4/8 dirty16=107/8160 interior=2072520 new=1080 scrollExact=0 near=178/178/4/8 linear=178/178/4/8
study=flat w=1920 h=1080
sourceEdges=665856 edgeRows=1220050 drawn=10055 srcB=28132979 crossings=37441748 sort=430468209 buckets=17768938 liveChanges=36992078 suffixTests=63228926 blends=63228926 peakCross=1586 visible=9851185 jumps=504917 usedLines=329786 filmB=17398920 capacity=25747520
camera=identity fresh=1220050/37441748/8044779/3585891/2478647/577758/5996824 jump=504917/9851185/2488973/1810230/938503/281282/2920111 suffix=2049780 blends=2216626 intervals=423521 packedRuns=236542 outputB=8294400
camera=pan37 fresh=1220050/37441748/8030862/3618755/2480777/577758/5996824 jump=504917/9851185/2514592/1844120/946294/281282/2920111 suffix=2037731 blends=2206015 intervals=423988 packedRuns=239305 outputB=8294400 fixed=1158432/1152814/1136817/227 dirty16=6449/8160 interior=2033640 new=39960 scrollExact=2033640 near=0/0/0/0 linear=0/0/0/0
camera=pan37.5 fresh=1220050/37441748/8022744/3612946/2477031/577758/5996824 jump=504917/9851185/2517190/1840147/946653/281282/2920111 suffix=2035914 blends=2204019 intervals=424042 packedRuns=239246 outputB=8294400 fixed=1163578/1158097/1141804/227 dirty16=6462/8160 interior=2032560 new=41040 scrollExact=0 near=193824/174458/138462/112 linear=221328/173833/112229/70
camera=shear fresh=1220050/37441748/7609644/3380634/2391838/577758/6003763 jump=504917/9851185/2312844/1674158/896962/281282/2921996 suffix=2001515 blends=2165941 intervals=405821 packedRuns=224344 outputB=8294400 fixed=1216379/1210961/1195784/227 dirty16=6581/8160 interior=2073600 new=0 scrollExact=0 near=162795/137512/94761/118 linear=209942/156265/88734/76
camera=oneGrid fresh=1220050/37441748/8033180/3585896/2477068/577758/5996824 jump=504917/9851185/2487485/1810146/938317/281282/2920111 suffix=2047726 blends=2214598 intervals=423294 packedRuns=236340 outputB=8294400 fixed=7071/2686/4/5 dirty16=2611/8160 interior=2072520 new=1080 scrollExact=0 near=7065/2683/4/5 linear=7065/2683/4/5
peakKiB=117756
```

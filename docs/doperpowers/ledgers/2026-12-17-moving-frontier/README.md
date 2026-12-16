# Stationary gaps between moving contributions

**Try raw 8×8 tile tickets with deferred gaps, not pixel tickets, for
a fixed camera and local movers.** In the [follow-up](routes.txt) at
da1e1c9e4 the 1080p tile queue used 46,298 tickets per shutter instead of
2,818,081. This cost just 1.7% more visible layer folds. Only one extra
tile-step was marked by discovering work **before** rejecting samples
behind the stationary opaque surface. No claim about device timings.

## Ticket granularity versus knowing the region in advance

Movers f17, 1920×1080. All arms agreed on final ordered sums and opening
IDs. No raw moving hit fell outside either predetermined region. Counts
of retained stationary records are logical requirements **after opening**,
not a reduction in peak allocation. Every arm below still pays 22,188,208
merge comparisons, identical sort costs and every moving triangle.

| schedule | pixel resolves | visible layer folds | stationary samples retained |
|---|---:|---:|---:|
| stream every pixel | 16,588,800 | 85,051,427 | 8,060,184 |
| swept box per draw | 8,535,552 | 66,363,128 | 5,390,427 |
| swept box per patch | 5,486,912 | 54,190,184 | 3,651,435 |
| raw tile gaps | 4,668,928 | 49,425,459 | 8,060,184 |
| depth-filtered pixel gaps | 4,542,230 | 48,614,764 | 8,060,184 |

If memory binds and storage really can be partitioned or reclaimed after
opening, try the patch plan. Four draw boxes were cheap (256 projected
corners, 235 tile-row range adds), but left 14,424 tiles active. The 658
patches take 190,162 vertex visits to fit, 31,584 B of double bounds,
42,112 corner projections, 6,017 range adds and one scan of the 32,400
tiles. They left only 7,619 active. By contrast the live tile queue needs
all moving coverage to mark 46,298 tickets over eight steps; a naïve
atomic per covered sample would issue 24,985,916 updates. The CPU model
marks by grouping current hits by pixel, not by racing atomics. It does
not establish whether compaction and contention are cheaper than a
conservative precomputed plan. At 320×180 f17, live tiles added 7.5%
more folds than pixel tickets; queue granularity is not free.

[Tile controls](route.h). Bound each moving mesh once or fit an
object-space AABB to every 16×16-cell patch of the original grid,
including all 17×17 vertices. For each group and each of eight actual
transforms, project the eight corners and take one swept screen box.
Positive camera depth makes the box conservative by convexity; a possible
near-plane crossing selects the whole screen. Pad outward one subpixel,
mark row intervals on an 8×8 tile grid, prefix-scan once. No inference
between times. Compare against every **raw** moving hit, not just accepted
layers. Outside the resulting region resolve static just once at opening,
append all eight terms immediately and drop the stack. Inside it stream
every step normally. No deferred IDs or queue scans per step.

A competing live tile schedule marks a tile on **any raw** moving hit
before static opacity rejection; one progress field per tile suffices
since all its pixels are advanced together. The checker uses per-pixel
sum states to compare outputs. Close gaps as for pixel tickets but
without needing a post-depth predicate. The test scans all pixels in
the verifier; visit counts reflect just the scheduled resolves. The
queue can instead contain every tile with an upper bound known at
allocation, avoiding a new overflow mode. This does not remove any
node or edge overflow required by the actual renderer.

## Pixel-ticket control

[Observed](observed.txt) at f3423be8f, Linux standalone CPU. All sample
terms, front and opaque outputs, final ordered sums and opening IDs
matched the full sort. Not production pixels or a speed measurement.

| pixels, frame | stream resolves | dirty tickets | static gaps | deferred resolves | visible layer folds stream → deferred |
|---|---:|---:|---:|---:|---:|
| 320×180, 17 frozen | 460,800 | 0 | 57,600 | 57,600 | 2,361,304 → 295,163 |
| 320×180, 7 | 460,800 | 69,402 | 49,025 | 118,427 | 2,386,118 → 1,399,653 |
| 320×180, 17 | 460,800 | 79,556 | 47,729 | 127,285 | 2,362,386 → 1,357,608 |
| 320×180, 51 | 460,800 | 59,263 | 50,276 | 109,539 | 2,513,439 → 1,354,353 |
| 320×180, 83 | 460,800 | 54,037 | 50,882 | 104,919 | 2,564,682 → 1,386,782 |
| 1920×1080, 17 | 16,588,800 | 2,818,081 | 1,724,149 | 4,542,230 | 85,051,427 → 48,614,764 |

1080p: the full sort took 116,253,442 comparator calls. Both other
arms needed 6,475,324 static and 26,720,345 moving sort comparisons,
plus 22,188,208 merge comparisons. Both retain 8,060,184 stationary
sample records after opaque clipping and peak at 3,098,934 movers. At
the checker's 12 B/record these alone would cost 133,909,416 bytes
if held across the full image. Production links are not these records.

The 1080p deferred arm sets bits for 24,742,769 surviving moving samples
before coalescing, scans 518,400 mask words and needs at most 353,500
32-bit pixel tickets per step here. Flagging all moving coverage **before**
static depth filtering would issue only 15,781 extra tickets across all
eight steps. Holding the prior step when no mover remains instead of
closing a gap is wrong at 1,506 pixel transitions; taking picks at the
last step changes 10,539. The bitset and full-width queue can be sized
a priori; no artificial short-allocation result is claimed.

## A priori bound and a cheaper scheduling competitor

For each pixel let D be its number of touched steps and G the number of
maximal untouched runs (including leading/trailing). It needs D + G resolves,
never more than eight. If a conservative union covers A of P pixels over
all steps, total resolves are at most P + 7A. This bound holds even if
every pixel of a touched tile runs on each of its eight steps, not just
the dirty ones. From e9b084939's shutter/observed.txt, Movers f17 at 4K,
A=1,477,504 and P=8,294,400 give at most 18,636,928 vs 66,355,200 pixel
resolves. That is **not** a count of avoided layers, shading or drawing;
that same region attracts 83.5% of the swept triangle/tile pairs. This
uses the prior study's verified coverage for those particular poses, not
a general guarantee about fitted motion. It does not require a new sparse
geometry producer, or pricing the earlier fit as free.

A cheaper queue granularity is a tile with one progress field. Using
8×8 tiles, a bitset over the entire 4K frame takes 16,200 bytes, one
32-bit progress value per tile takes 518,400 bytes, and even allocating
one 32-bit ticket per tile costs 518,400 bytes. For pixels these rise
to 1,036,800, 33,177,600 and 33,177,600 bytes respectively. One can
instead reuse space in existing structures, subject to actual lifetimes.
Dynamic tile-level atomic contention and extra mixed-layer visits may
erase the advantage. The active-tile counts price work admission, not
the whole tile resolve. No tile kernel is run here.

## Why defer a gap instead of reusing the previous pixel?

Assume one fixed view, unchanged shading and sample positions, no overlay,
and all moving draws known. All opaque and transparent static geometry is
available without the movers. Sort each static sample list once, truncating
only behind the **static** opaque winner. A moving opaque can subsequently
hide more, never expose a deeper static layer than this cutoff. If no
moving sample survives the static cutoff at a pixel in step t, the exact
result there is the stationary stack alone. This is not necessarily
the preceding step's result: a mover could have just left.

[Checker](frontier.cpp). Three arms receive identical coverage and colours.
The input is a fixed opening camera within each frame, four moving meshes
(the sphere, torus, saddle and band) or none, 13 W-3d mesh draws total.
[Projection](projection.h) is blob ae26b3d4a from bb4edbfbc, including its
static ground clipping and two-sided snapped 4× scan conversion. W-3d
constructors are extracted only from the hashed repository source by
[run.sh](run.sh). From an authorized Linux CPU checkout root:
`bash docs/doperpowers/ledgers/2026-12-17-moving-frontier/run.sh`.

* **Fresh** sorts the combined raw hits per sample per step, then folds
  to the first opaque. **Stream** sorts static once and movers once per
  step after the static cutoff, merging those sorted lists at every pixel
  every step, stopping at opaque. This stronger control already avoids
  replaying static geometry and sorting fixed lists. The verifier shares
  raster inputs; its fresh counters are not eight separate projections.
* **Defer** uses the same lists but schedules only pixels where movers
  survive. While generating moving hits, set one bit per pixel if any lane
  qualifies. Compact the set bits into a work queue; a pixel gets at most
  one ticket in a step. Each ticket closes any pending stationary interval
  before adding that step. One final full-image traversal closes tails
  including the pixels never visited. If a pixel has skipped g steps, fold
  the static list **once**, add its result g times in the original step
  and sample order, never multiply the accumulated colour by g. No retained
  static colour or opening redraw. The opening pick comes from the first
  actual term, which can be computed late. No output can be published
  before the close.
* Architecture boundary: this is for a private ordered consumer, not a
  request for eight separate views. An observable per-step capture, varying
  overlay dependence, change of light, moving camera, shadow caster or a
  later reader of skipped intermediate outputs can defeat this schedule.
  A dirty pixel has at least one moving fragment but its front can still
  be static. Queue admission **must** include opaque movers, and a moving
  fragment only tied at the static depth can still win. A real pipeline
  must compare the production draw keys, handle edge and node budgets and
  partial failures, or refuse and restart the whole private consumer.

### Exact boundary and accounting

Within this model compare **every** sample of each step (including gaps),
front IDs and nearest opaque depths to the full sort. Compare final ordered
RGBA accumulators and opening picks exactly. Float reciprocal depth from
current snapped barycentrics, later draw then later face for ties. Colour
is a deliberate diagnostic: base RGB × (1 + reciprocal depth), draw alpha,
black backdrop and float front-to-back over, four lanes times eight steps.
No GGX, native packing, entity remap, coplanar same-key colour election,
cards, video, timings or GPU execution. Geometry is processed in bands of
16 rows for verifier memory, not submitted once per band in a renderer.
In particular its 9th moving pose and assertion-only truth arrays are not
part of any proposed device product.

Counts are not cycle estimates. The sparse arm retains the stream arm's
static lists, reruns all moving geometry, and still does **all** ordered
sample additions. It adds static-depth checks, a mask OR per surviving
moving hit, mask clear and scan, compaction, queues, per-pixel step state,
plus final close. Directory and node costs common to the controls are
not a saving. The ticket high water and model counters
do not establish a production allocation bound or speedup.

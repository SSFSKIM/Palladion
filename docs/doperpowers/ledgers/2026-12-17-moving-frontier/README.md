# Stationary gaps between moving contributions

**Question:** after sorting stationary layers just once, can a moving
raster trigger only the pixels that actually need another resolve, without
caching their last colour or applying it after disocclusion? The test at
429aa269e is authored but not yet run. The bound below is analytical.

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

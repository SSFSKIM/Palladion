# Compiling a flat shot as paint expressions

**Keep the representation for further tests on flat palette revisions, not as a
replacement for general frame rendering.** The math shot needs only 16,320 more
packed bytes than retaining final spans to be recolourable. On parallax the premium
is 8,367,340 bytes for just 12 positions. Most of the cost of building the table is
still paid on a cold job. No timing inference.

Private, no change to C12. The proposal under test is to make the primary product of a
sequence a program answering **which ordered mixtures occur, and where?** A position is a
slice, not a dependency on an earlier picture. Contrast two things that can be mistaken
for the same reuse:

* A completed picture book stores the answer to *one* palette. It handles arbitrary colours
  but not the same motion under another palette.
* A shared program can map geometrically unrelated samples at different times to one
  expression. The final words may all change together. This is useful only if getting the
  program costs less than the work it replaces over the **whole** job.

## Follow-ups, with distinct numerical domains

* [Camera transport](camera.md) — carry already-composited colour
  jumps through affine x motion, not pixels or retained drawing masks.
  Exact on a fixed sample-row grid, expensive to compile. Integer
  scroll is a stronger special case. [Stable visibility packets](atlas.md)
  handle new vertical phases with fewer cold sort comparisons and
  blends on both captures. A one-grid-unit move can change every tile.
  [Prior occlusion](shield.md) can skip whole packets in dense art;
  neither rounded alpha nor an equal RGB value proves pick identity.
  [Zoom](zoom.md) needs the order between integer y values; the
  rare subgrid intervals can be expensive to represent eagerly.
  [Closing the visible field](affine.md) restores horizontal jumps
  by conservation. One fixed plate then serves rotations and
  reflections as well as zoom, with no warm paint ordering.
  [Box integration](box.md) evaluates continuous spatial coverage
  from the same boundaries; equal point colours don't prove
  uniform coverage. Linked row bins preserve accumulation order.
  [Rigid horizontal exposure](rigid.md) merges the shifted boundary
  knots, then integrates the decoded response of each quadratic.
  Query cost depends on the number of motion legs, not travel length.
  [Endpoint phases](phases.md) amortize nonlinear evaluation when
  fractions repeat; identical integer-shifted motion can instead
  reindex the finished exposure.
  [Square-law acceleration](dwell.md) tests what changes when the
  time spent per unit of distance is no longer uniform.
  [Eligibility](eligibility.md) returns to the actual placements:
  all illustrated motion groups change scale and inferred horizontal
  math matches do not persist as moving multi-draw blocks.
  [Original layer boundaries](boundaries.md) preserve the globe’s
  clip-local rejection and, conditionally, a shadow derived from the
  clip mask. They do not permit transporting filtered pixels through zoom.
  [Atmosphere arithmetic](atmosphere.md) shows when filtering alpha
  alone changes shutter boundaries, even at identical point alpha.
  [Byte residuals](residual.md) recover exact output via bounds and
  replay; sparse exceptions still need almost all horizontal work.
  [Layer scratch](support.md) executes the original isolated geometry,
  gradients, clip and filters using transformed row support, against
  separately cropped stage rectangles. [Direct emission](push.md)
  avoids retaining the root's filtered children by preserving partial
  sample state at the parent. Capacity and traffic can diverge.
  [Filtered blanks](blank.md) bound every contribution before
  certifying a zero RGBA8 output, not individual kernel terms.
  [Reverse demand](demand.md) can kill whole draws and live Gaussian
  taps behind an opaque globe. The W-3d overlay offers a small
  exclusion ceiling; picks, classifier input and faults survive.
  [Terminal selection](terminal.md) isolates 93% of the measured
  filter-work saving in one V-only cut using existing mask runs;
  the new wiring is source-only, not a second measured result.
  [Implicit exposure gaps](gaps.md) use the archived layer-count
  census to price deferred accumulation under camera motion without
  assuming a held view, matching fingerprints or zero background.
  [Pre-round view means](moment.md) preserve all four ordered sample
  contributions for uniform point weights without a four-sample store.
  An arbitrary future overlay still requires the raw samples.

* [Tile phase](phase.md) — G2 spike semantics can change the classifier
  after an integer translation. Straight and eight-edge witnesses;
  do not use global sample-mask identity as a hybrid reuse proof.
  [Opaque cuts](cut.md) account for most changes. [Colour impact](impact.md)
  separates these from actual RGB changes and includes a 4×4 lone-edge
  coverage census for the 2D lane. [Ranked masks](ranked.md) improve
  isolated lines but can introduce holes at geometrically exact seams.
  [Joint area](joint.md) separates opacity from geometry and tests
  an alternative against independent clipping and layer splitting.
  [Captured chords](field.md) compare it with pinned ranking where
  several surviving drawings interact in the same pixel. The
  [two-axis area reference](slab.md) covers every such site in both
  tested placements, including multi-segment paths. Reject its
  full-band scans as a fast construction. A [local winding trace](trace.md)
  reconstructs both point and area inputs without those scans.
  A [fractional colour coordinate](fraction.md) gets closer to joint
  area, but constructing it also needs marginal area and can invent
  overlaps. Keep the joint integral as the quality reference.
  [Serialized replay](replay.md) prices random access and fixed-alpha
  recolouring of those interacting sites: many fewer blends after
  construction, but continuous weights dominate the payload.

* [Strict winding compiler](winding.md) — an end-to-end alternative using
  [the sample lattice](lattice.md) to emit a sparse derivative instead of
  sorting sample intersections. Both packed palettes verified. The
  [actor-space field](actors.md) was a competing solution to parallax;
  stop merged packets, which enlarge the uncertain region.
* [Eight-step exposures](exposure.md) — overlapping span streams rather
  than independent pictures. Reuse colour evaluations locally; building
  a persistent dictionary of joint tuples loses on the dense case.
  [Overlay-only fold](overlay_fold.md) compares an exact 32 B
  state with reading already-live records at final consumption;
  point-alpha splits can change an output byte even without a view.
  [Package comparison](no_view_fold.md) checks both against the dense
  recurrence on 15 real w_math frames. The common directory result
  is specific to the earlier wide mask. [Fused strip consumption](fusion.md)
  prices the narrower retained-program path: keep the opening atlas
  and compare 4×4 cells across poses instead of replaying eight wide
  lists per thread.
  [3+4 CPU comparison](split.md) carries state only on lanes that
  diverge from opening. The measured cell depths make an uncut
  4×4 comparison worth testing, subject to real dispatch costs.
  A [bounded channel table](channel.md) helps only with opaque states;
  [whole-path streaming](front.md) loses on producer memory. A different
  [source-curve order](cursor.md) recovers much of that cost at 1080p,
  but concurrent fronts are still expensive at 320 wide.
* [Actual strip observer](observe.md) — zero spills on six real positions.
  The [finite-slot experiment](finite.md) and [exact continuation](peel.md)
  characterize a risk under stress, not grounds for a production fork.

## Experiment, not a render preset

From git `5197ba019`, W-math (all 120 positions of the captured Manim play) and W-illus
(positions 0–11 of 60). 1920×1080. Use the existing W-illus-flat simplification
(`5bbf22547:spikes/tier0n/tools/flat_illus.py`): fold layer opacities, replace gradients
by rounded stop means, no isolation, clips or effects. The parallax, paths and paint
order are authored. The edit is a constructed nonlinear recolouring of every paint,
keeping the opaque background, draw order, geometry, alpha and visibility unchanged.
The paint index participates so a global transformation of the finished image isn't a
general solution. This is a stress for reusable placement, not a forecast of edit mix.

Both arms use the same standalone input model. Transform and recursively subdivide curves
(0.05 px control-to-chord criterion), snap endpoints to 1/1024 px, take exact integer
edge comparisons on the 64 S1 positions. Per draw, sort the changes to signed winding by
column and sample; output an event when a pixel's coverage mask changes. Both fill rules,
open contours closed. Merge those streams across draws in each scanline. The interval
between adjacent distinct columns has one ordered mask list everywhere. The independent
resolve recomputes every covered sample in draw order on those intervals for both
palettes. It shares geometry and paint arithmetic, **not** the stack partition,
expression table, placement or lookup. It shortcuts all-full intervals to one sample.

The numerical domain is fixed-point 2^-24 premultiplied encoded RGB over the opaque
background, round-half-up source-over each step, exact integer sum over the 64 samples,
then one rounded RGBA8 code. It does **not** attempt engine parity. In particular,
Hybrid64 uses analytic lone edges, a different flattening implementation, transparent
overlay rounding, point alphas, and finite fragments. [S1](../../docs/doperpowers/ledgers/2026-12-05-p1-s1-findings.md)
§4 measures a 0.044 worst straight-edge sampling error for the pattern alone, not an
error bound against curves or this implementation. No reduced-error claim; no reuse of
production keys. No GPU, shader, view, shutter, encoder, file, timing or speed claim.

## What is sufficient?

Split the set of all 64 lanes by each mask, retaining the stack identifier on the
uncovered side and interning `(previous, style)` on the covered side. A style here is
a paint slot plus exact opacity bits, **not** its current RGB. An opaque paint resets
the stack. At the end, count equal stack labels together. The sorted histogram of
stack labels is an expression. By induction each lane in a label has identical
ordered colour operations in either palette. Integer sums let us discard the labels'
sample positions **only after** this partition. Two half-covered paints can cover
the same half or opposite halves: adding their independent coverage counts is wrong.
The witness in `shot.cpp` checks both arrangements and their sample permutation.

A frame-local compiler uses precisely this same reduction, fresh dictionaries and a
fresh mask sweep. The shot compiler interns across positions and reuses an entire
previous row only on exact equality. A second construction in `volume.h` inverts the
sweep: a scanline of the *whole shot* is a set of intervals on the time axis carrying
ordered masks. A coverage change affects just the enabled time ranges of its draw.
Split ranges at the two ends, flush the rectangles they terminate, update masks and
merge equal neighboring states with equal starts. No rasterization of a draw per
enabled frame. Reject on the first group with differing enabled matrix or opacity.
This is separate from finding reuse in a scene evaluation program: the group table is
already evaluated, as it is in PDL. A strong competitor also generates coverage once
per draw but scatters events into per-frame lists. The `frameScatter` count gives that
competitor the identical geometric savings; only the subsequent work can be credited
to the time sweep.

The [format](../../tests/reference/PDL-FORMAT.md) and captured metadata
`5197ba019:spikes/s1/data/W-math.pdl.json` imply an upper limit on the gain from
amortizing **draw starts** alone: 8,814 observed starts / 2,337 stored nodes = 3.77×
if all are used. It is not an estimate of segment, crossing, or whole-job savings.
With five opaque paints plus the background there are at most six surviving stack
labels. Even with arbitrary intersections there are at most C(69,5) = 11,238,513
histograms; for at most two labels, only 6 + 15×63 = 951. This is an exact
candidate for direct indexing if support is sufficiently small. It says nothing
about the number of pixel runs needed to **address** those labels.

## Accounting

* Discovery: all draw records scanned, visible transforms, segments, sample crossings,
  per-draw and merged sorts (reported `sum n × bit_width(n)` scales, not comparisons),
  mask events and interval visits. Charge reverse prefix checks, partition tests, link
  lookup attempts, population entries before final expression lookup, and one lookup per
  interval. These are not equal-cost operations. `maxParts` includes distinct masks
  before collapsing equivalent stacks. It is **not** the production overflow count.
* Logical packed bytes: 8 per style and stack link, 4 per expression plus 5 per term,
  4 per stored row plus 6 per span (u16 end, u32 expression), 4 per frame-row reference,
  two 4-byte end offsets. Dimensions and scope supplied externally. This is a costed
  encoding, not the in-memory layout. Dictionary scratch, source, vectors, reverse
  queries and verification buffers contribute to the process high water, not that
  encoding. `admitted16` is a hypothetical 16 MiB prefix, reporting bytes at the first
  failure; continue the uncapped comparison, never present an incomplete prefix as a
  full shot. A failed build plus fallback would owe both costs.
* For a palette, evaluate all links in creation order and all weighted sums. Budget
  12 bytes per RGB stack and 4 per final word alongside the index. The oracle also
  retains pre-round sums for comparison. The first query for a new palette pays the
  whole evaluation, even one random query. A warm position takes one index read per
  row, each span and its word, **and all output stores**. No predecessor chain. Test
  every position in shuffled order, both palettes, with independent fresh per-frame
  compilation and per-sample sums. A stale palette must visibly fail on every frame.
  A geometry, raster, order or opacity edit is a miss; rebuilding is the control,
  not a claimed saving.
* Compare final-word runs and adjacent 4×4 dirty cells including cold; the latter is
  an oracle for post-resolve reuse, not a free discovery algorithm. The full RGBA
  output floor is 995,328,000 bytes for 120 positions and 99,532,800 for 12 at this
  extent, per palette. Sparse output and codec internals are outside this probe.

## Untimed CPU evidence, fc83f08ae

GCC 11.4, Linux, one process, no engine. After two load refusals before compile and
one after compile, the admitted run completed. SHA-256: math
`c6bedefdd8654f3697d0107c9461a20a6fdc47306cd764f98747ad28cb61bbc7`, illustration
`e08f08051f30209be7bedce2ab30d30f245d84eb816590252695fe739b0606c5`.
Both palettes matched from either compiler, 2,189,721,600 bytes plus exact
pre-quantization sums. Stale colours failed on 2,965,752 and 24,883,200 pixels.
This is resolve agreement, not validation of shared geometry.

| Cost | W-math 0–119 | W-illus-flat 0–11 |
|---|---:|---:|
| Fresh interned expressions, sum of frames → shot | 36,598 → 1,004 | 953,155 → 382,233 |
| Bytes of per-frame dictionaries summed, **without** placement | 531,237 | 17,518,047 |
| Shared **with** placement | 4,831,808 | 25,837,634 |
| Finished spans, not recolourable | 4,815,488 | 17,470,294 |
| Paged finished picture history, not recolourable | 6,200,576 | 32,671,168 |
| Peak KiB, whole diagnostic process so far | 51,900 | 193,832 |

The last storage control charges the 4×4, 8×8-page layout of `3707c1524`:
full roots, changed pages, inline uniform colours, changed nonuniform payloads only.
All pixels are opaque; a page changes exactly when any of its tiles changes.
Counted on the output of this model, not the different arithmetic of the original
history run at `008888e9c`. Finished spans use the identical row-sharing rule but
coalesce by packed word rather than expression. For edits, the fresh compiler can
retain all frame-local dictionaries with the same span placement, or discard them
and rebuild; it need not re-run coverage gratuitously. A single random parallax
frame needs at most 1,464,252 logical bytes of local dictionary versus almost
8 MB shot dictionary before placement. A sparse contact sheet need not build a shot.

The time sweep on math cut 54.25M crossings to 20.03M (also available to a mask
cache), 1.83M mask events to 0.75M updates and 1.74M classifications to 0.76M.
But it performed 1.33M time searches, 80,824 splits and still scattered 1.74M
intervals into the row encoder. All 120 bands were active at peak. Parallax
failed admission after 14 group reads; its ordinary compiler tried 26.24M stack
lookups after 444M crossings. The eighth position exceeded 16 MiB after
17,995,411 logical bytes. No default-on publication is warranted. On both shots
even a perfect warm table still writes the complete output.

Reproduce only on a granted lane (probe.sh enforces the named directory, compile
and execution load, free space and process limits). Pipe
`git archive 5197ba019 spikes/s1/data/W-math.pdl spikes/s1/data/W-illus.pdl`
to `tools/on <assigned-host> 'nice -n 18 bash perf/pq_shot/probe.sh'` and
remove the named tree's `.probe-runtime` afterwards.
Triples are stack links, expressions, terms. The first fresh triple counts
reachable links; localStackTotal counts every constructed link, even dead ends.

```
math 1920 n=120 first=0 last=119
scan=280440 visible=8814 segments=733895 crossings=54249806 drawRuns=1451179 events=1828030 peakRow=169 maxFrameEvents=16770 sortScale=460450246+10529803
pxLayers=3281078 intervals=1735777 directLayers=1441084 partial=1132959 maxParts=6 prefixChecks=1441084 splitTests=1589154 internLinks=1447985 internTerms=2703488
fresh=595,36598,74865 maxB=4957 shot=5,1004,2444 slots=5 exprB=16236 rowB=4815484 payloadB=4831808 admitted16=120 firstOverflowB=0
runs=1710499 stored=700274 sameRows=105740 outputB=995328000 wordsB=4016
volume groupReads=23520 periods=265 segments=254593 crossings=20026690 changes=570369 frameScatter=1828030 visits=663303 searches=1326606 splits=80824 copied=1629 joins=59288 equality=445897 peakBands=120 updates=749819 rectangles=763786 emitted=1735777 splitTests=625613 links=623207 terms=1219486
localDictB=531237 maxLocalDictB=5005 localStackTotal=595 localExprTotal=36598
checkedB=1990656000 stalePixels=2965752 editTiles=328505 adjacentTilesInclCold=197596 allTiles=15552000 finalRuns=1710499 savedRuns=1010225 historyB=6200576 rawSpanB=4815488 processHighKiB=51900
parallax 1920 n=12 first=0 last=11
scan=120660 visible=120660 segments=8161435 crossings=444123846 drawRuns=12913408 events=16142851 peakRow=3907 maxFrameEvents=1347415 sortScale=3697127282+181281818
pxLayers=184184872 intervals=5086499 directLayers=24213968 partial=10976196 maxParts=29 prefixChecks=24213968 splitTests=29848414 internLinks=26242312 internTerms=8016289
fresh=27596,953155,2656959 maxB=1447612 shot=2378,382233,1285048 slots=2052 exprB=7954172 rowB=17848014 payloadB=25837634 admitted16=7 firstOverflowB=17995411
runs=2957389 stored=2957389 sameRows=0 outputB=99532800 wordsB=1528932
volume refused changing group. groupReads=14
localDictB=17518047 maxLocalDictB=1464252 localStackTotal=27943 localExprTotal=953155
checkedB=199065600 stalePixels=24883200 editTiles=1555200 adjacentTilesInclCold=553548 allTiles=1555200 finalRuns=2894435 savedRuns=0 historyB=32671168 rawSpanB=17470294 processHighKiB=193832
```

## Could a related quotient preserve the actual resolve?

Yes algebraically, **not the terminal histogram above**. Source inspection:
`shaders/tier0/tier0_resolve_common.slang` at `9c77bf928` and `008888e9c` is identical.
Keep simple/complex selection, the original ordered opcodes (including ALPHA bytes),
the exact paints/slot bindings and point bits for every command. For complex masks
one may rename all samples of a pixel by **one common permutation**, preserving
the four labelled point tests separately. Beginning with all samples in slot zero,
the sets in each slot remain images under that permutation: intersection, complement,
union, empty tests and counts commute with it. Every split, lowest-free-slot choice,
equal-colour reuse and distance tie therefore sees exactly the same inputs in the
same slots, including overflow means. Re-run those choices on every new palette;
a colour-dependent merge from an old palette is not reusable. Final reductions,
point-alpha updates and picks then agree given the same point bits and current
entities. In a simple pixel only counts and labelled bits are consumed for masks.
This argument preserves arithmetic; it does not prove compiler, guard or GPU behavior.
It excludes spatial paints, other sample-sensitive consumers, and ID reuse across
entity bindings. Scope it to the overlay, **not** the composite: changing a backdrop
can make two otherwise equivalent pixels disagree.

A candidate discovery algorithm splits canonical blocks by masks in order (uncovered
before covered) and retains populations and joint incidence; independent sorting of
each mask is invalid. Compare first against plain ordered-command caching and a
per-frame class table, charging the cost to form classes. This is a different
experiment than the unlimited-fragment model.

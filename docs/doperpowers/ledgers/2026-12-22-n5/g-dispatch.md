# N5 G — pricing and bounding a dispatch

Paper proposal for [G and request C](../../specs/2026-12-22-c12-n5-2d-function-design.md).
No new device measurements. Start only after the overlay node is on main.
[The lowering ledger](gpu-driven-rendering.md) gives the data flow, clears,
and logical traffic. Here the question is whether **one** dispatch fits,
including the case where only one thread has much work.

## What G is built to be fast at

**The main speed target is a fresh frame of illustration: no kept coverage,
every pass run.** In the illustration video counted on 2026-12-22 only 45 of
285 changes touched a tenth of the draws or less, so most of its changing
frames may have little to reuse. Maths frames are nearly empty and are held
by [the empty-tile rule](#what-an-empty-tile-costs).

The reference is the spike on the L4 (2⁻¹⁰ grid, RGBA8 to device-local
memory), 1080p / 4K:

| Fresh frame | Whole | Fine pass (P6) | All other passes |
|---|---|---|---|
| `W-illus-flat` | 3.87 / 7.51 ms | 3.16 / 6.10 | 0.70 / 1.41 |
| `W-illus-flat-paint-f1`, where the opaque cut removes nothing | 5.27 / 11.50 ms | 4.56 / 10.06 | 0.71 / 1.44 |

- **P6 is 81–87% of these frames, so work goes there first.** Its cost is
  spread over the edged entries and is highest in 64-sample pixels.
- G.2 adds what the spike lacked: half rounding, the pinned transfer, first
  writer clears, checked sizes and dispatch cuts. Time each addition
  against these rows, on both files. A slower row is explained, not gated.
- `W-math` is still timed first, as the spec says, because fixed costs show
  there. It is a check on overhead, not the target to tune for.
- On the Mac the fresh path is P's CPU coverage plus the G.1 composite.
  Tune the pair, by whole-frame time.
- **Time G.2 on illustration first.** It is the only one of the four videos
  the CPU half holds back: 250 fps on the L4 at 1080p with 16 threads, where
  recap gets 7,100 ([times](#what-r-would-keep-and-how-it-finds-it)). The
  maths videos then check that G.2 is not slower there than P + G.1.

### What bounds the fine pass, and what could be saved

Counted with F's reference at `3493daedf` on the timed frames of
`W-illus-flat` (median of ten), with no change to its pixels. Entry, cut and
complex-pixel counts equal the spike's. Here an *entry* is one draw in one
tile, and it is *edged* if one of its segments meets the tile.

| 1080p / 4K | Count | Share |
|---|---|---|
| Segments × tiles, all | 593,958 / 833,711 | |
| hidden below an opaque solid, already skipped by P6 | 100,616 / 186,061 | 17% / 22% of all |
| &nbsp;&nbsp;in tiles where one opaque solid covers everything | 1,968 / 9,722 | 0.3% / 1.2% of all |
| **evaluated by P6** | 493,302 / 647,503 | 83% / 78% of all |
| &nbsp;&nbsp;of edged entries with no visible pixel | 25,471 / 21,219 | 5% / 3% of evaluated |
| Edged entries evaluated | 43,836 / 76,931 | |
| &nbsp;&nbsp;with no visible pixel | 4,999 / 5,490 | 11% / 7% |
| Edge pixels evaluated (entry × pixel) | 739,365 / 1,347,190 | |
| &nbsp;&nbsp;taking 64 samples | 643,007 / 1,139,641 | 87% / 85% |
| &nbsp;&nbsp;**hidden by a later opaque draw** | 186,451 / 234,246 | **25% / 17%** |
| Tiles showing only solids | 3,045 / 18,171 | 37% / 56% |
| &nbsp;&nbsp;one opaque solid | 2,062 / 10,922 | 25% / 34% |

On the file where nothing is opaque (`-paint`, frame 1) the hidden shares
are zero, so occlusion can't help there.

**Most of what P6 evaluates is visible.** What skipping hidden
edge pixels can save is in [the expected result](#expected-result).
One-solid tiles are common but hold almost no segments: the cut has already
taken them.

**The larger cost is what each visible edged entry takes.** P6 takes 72 ns
per evaluated edged entry at 1080p and 79 ns at 4K, on both illustration
files, although one evaluates 1.4–1.6 times as many as the other (stress:
65 / 84 ns). On `-paint` frame 1, P6 takes 4.56 / 10.06 ms, and compositing
the same frame from kept records takes 0.78 / 1.71 ms, so about 83% is
coverage.

### Where the lanes go

One tile is a group of 256 lanes, or eight subgroups of 32. The spike's
kernel (`g2_fine.slang`) goes through these phases for each entry. A *slot*
is one subgroup for one round, counting subgroups that wait at the barrier.
Counted with F's reference, not timed; a slot's length differs by phase.

| Phase, per entry | Lanes | `W-illus-flat` slots, 1080p / 4K | Lanes with work |
|---|---|---|---|
| A: each segment on each of 16 pixel rows | 16 per segment | 22% / 18% | **about 6%**: a segment reaches 1.8 / 2.2 rows |
| B1: corner winding of each pixel | 256 | 16% / 14% | all |
| B2: edge pixels | **already queued**, one subgroup per pixel | 39% / 37% | see below |
| Composite, solids included | 256 | 22% / 29% | about half: pixels the entry covers |
| Complexity, once per tile | one per segment | 2% / 2% | nearly all |

**Edge pixels are already packed within an entry.** What a queue shared by
the whole tile can still remove is the last, partly filled round of each
entry, and waiting for the slowest pixel:

| Edge-pixel phase, 1080p / 4K | `W-illus-flat` | `-paint` | `S-60k` | `W-math` |
|---|---|---|---|---|
| Slots today ÷ one queue per tile | 1.17 / 1.14 | 1.16 / 1.14 | 1.25 / 1.24 | 1.02 / 1.02 |
| The same, each entry weighted by its segments | 1.12 / 1.11 | 1.12 / 1.12 | 1.20 / 1.20 | 1.08 / 1.10 |
| Segment tests on the slowest subgroup, today ÷ per tile | 1.34 / 1.24 | 1.32 / 1.23 | 1.41 / 1.43 | 1.03 / 1.03 |
| One queue per tile ÷ perfect packing across tiles | 1.02 / 1.03 | 1.02 / 1.03 | 1.02 / 1.03 | 1.07 / 1.07 |
| Edged tiles with 16 edge pixels or fewer | 12% / 15% | 9% / 9% | 0.3% / 6% | 23% / 24% |
| share of the segments they hold | 1% / 2% | 1% / 1% | 0% / 1% | 10% / 12% |

The weighted row compares with one subgroup per edge pixel, without rounding.

- **The tile queue's ceiling is small:** 4–6% of all slots on illustration
  and 9% on stress. Waiting subgroups may also be free lanes for another
  tile, so the real gain can be lower.
- **Packing per tile is enough.** Packing across tiles adds 2–3%, and 7% on
  `W-math`, where P6 is not the limit.
- **Phase A has more idle lanes than B2.** One lane per row a segment
  reaches, in place of 16 per segment, would need 28,401 / 44,230
  subgroups in place of 486,100 / 777,292 slots. That is a ceiling of
  about 20% / 17% of all slots. It needs a prefix sum over the segments,
  and the corner corrections of segments left of the tile need their rows.

**No phase has a time of its own on the L4 yet, so the order below is
provisional** until [G's first run](#gs-first-run).

1. **Skip hidden edge pixels** (25% / 17% above), one subgroup each. Find
   each pixel's last fully covering opaque draw first. This is exact: such
   a draw resets the colour, all four point alphas and the id. A hidden
   draw's edges **still count** when deciding whether the pixel is complex.
   Kept records and the test that compares records need the hidden coverage
   too, so the skip is only for fresh frames that write no record.
2. **Phase A by reached rows.**
3. **One edge-pixel queue per tile.** It is worth building if the profile
   shows waiting in B2, or if 1 and 2 need it anyway. 1 does: the last
   opaque draw is known only after every entry's B1.
4. **Tiles showing only solids,** one evaluation each. They hold no coverage
   work, and are 8% of tiles in the counted illustration video and at most
   0.01% in the three maths ones.

### Expected result

**Plan on about 3.3 ms at 1080p and 6.7 ms at 4K for `W-illus-flat`, against
3.87 / 7.51 in the spike. The ceiling of items 1–3 is 2.7 / 5.8 ms.** That
is 15% / 11% less time, and 30% / 23% less at the very best.

| Share of P6 removed at most, 1080p / 4K | `W-illus-flat` | `-paint` |
|---|---|---|
| Skip hidden edge pixels: 25% / 17% of B2 | 10% / 6% | 0 |
| Phase A by reached rows | 20% / 17% | 19% / 15% |
| One edge-pixel queue per tile | 6% / 5% | 5% / 4% |
| Whole frame at that ceiling | 2.7 / 5.8 ms | 4.2 / 9.5 ms |
| **Whole frame planned on, half of that** | **3.3 / 6.7 ms** | **4.7 / 10.5 ms** |

Assumptions, none of them measured on the L4:

- Every slot of P6 costs the same time, so a share of slots is a share of
  time. If B2's slots are dearer than A's, item 1 gains and item 2 loses.
- The three savings add up. They overlap in part, since a skipped pixel also
  leaves the queue.
- Half of a ceiling is a guess at what survives the prefix sum, the second
  pass over a tile's entries and lanes that were busy with other tiles.
- The passes before P6 stay at 0.70 / 1.41 ms.
- Nothing is charged for what G.2 adds to the spike: half rounding, the
  pinned transfer, clears and checked sizes. Those can use up the gain.

### The real illustration video is lighter than its test file

Six frames of the illustration package at 1080p, counted with a scratch copy
of P (`9ac7b045a`) on palladion-cpu:

| Per frame | Real video | `W-illus-flat` |
|---|---|---|
| Edged entries | 8,700–9,000 | about 44,000 |
| Segments × tiles | 73,000–76,000 | 593,958 |
| Edge pixels hidden by a later opaque draw | 14–15% | 25% |

- **At the test file's 72 ns an edged entry, P6 would take about 0.65 ms on
  a real frame,** and the whole GPU frame perhaps 1–1.5 ms. That is an
  estimate from counts. P needs about 39 ms of one L4 core for the same
  tiles, so what G.2 saves on this video is mostly CPU time.
- **Skipping hidden pixels is exact:** 0 pixels and ids differ on all six
  frames. In P it saves about 8% of the tile time (18.6 to 17.1 ms on that
  machine). A skipped record can't be kept or compared with F's, because
  what is hidden depends on opacity, which the key leaves out.
- On this video item 1's ceiling for P6 is therefore nearer 6% than 10%.

### If the segment walk or the sampling holds most of P6

**Fewer samples are already ruled out.** 64 samples stay (findings §22.2,
2026-12-12): 32 cost accuracy, and on Metal skipping every sample test took
only 4–13% off the frame. There the cost of an edge pixel was fetching and
walking its segments. The L4 may differ; the first run tests it.

**A cheaper form for the same pixels has many to work on.** Share of sampled
edge pixels, by the segments that meet them, 1080p / 4K:

| | `W-illus-flat` | `-paint` | `S-60k` | `W-math` |
|---|---|---|---|---|
| **One segment, straight through** | **69% / 72%** | 73% / 77% | 49% / 71% | 43% / 53% |
| Two | 20% / 18% | 18% / 16% | 50% / 29% | 45% / 41% |
| Three or more | 12% / 10% | 9% / 7% | 1% / 0% | 12% / 6% |
| Mask all ones or all zeros | 7% / 7% | 7% / 8% | 59% / 70% | 22% / 24% |

- **Pack more of these pixels into a subgroup.** Today each takes 32 lanes at
  two samples a lane. A pixel with one segment has one fetch and one corner
  test, so eight samples a lane would put four such pixels in one subgroup.
  The tests are the same, so the bytes are too. If the tests themselves are
  nearly free, as on Metal, this removes at most about half of B2's slots,
  or 20% of P6's. If they are the cost, it removes little.
- **Edges that lie on the pixel's border** give a uniform mask. On the stress
  file that is most of them. Testing for it first is exact and cheap, but
  illustration has few.

### G's first run

It starts once the overlay node is on main, in a slot from the L4's queue, on
an L4 nobody else is using. It runs the spike's existing binary and no G
code. [`g-phase-run.sh`](g-phase-run.sh) holds the arms:

- **Files:** `W-illus-flat` (the ten timed frames), frame 173 of the real
  illustration video, `W-illus-flat-paint` (frame 1), then `S-60k` (frames 0
  and 4) if time is left; 1080p and 4K. Where the test file and the real
  frame rank the phases differently, the real frame decides.
- **Arms:** setup only, then one more phase at a time up to the whole pass,
  twice, the second time in reverse. The complexity marks and the segment
  walk are also taken out alone. A cycle profile gives a second view of A,
  B1 and B2.
- **What reuse could save on the GPU:** the whole pass, timed on six real maths
  frames (the median and the 90th-percentile frame of `linearity`, `recap` and
  `projectile`). On the CPU executor 89–100% of their tile time lies in tiles
  the frame before already holds (L4, `n5-cpu-pairs` at `65e2dc821`), against
  0.2% on illustration's frame 173. So on these frames P6's own time is close
  to all that reuse could save, before its lookups and copies. If that is a
  few tenths of a millisecond, reuse stays off the GPU.
- **What it cannot do:** take phase A or the composite out alone. B2 needs
  A's lists. For those only the chain and the profile exist.
- **Reading it:** where the chain and the profile disagree on which phase is
  larger, the order stays open. Pixels of switched-off arms are wrong on
  purpose. The arms with everything on must first repeat 3.16 / 6.10 ms for
  `W-illus-flat`'s P6 within 5%, or the run is void.
- **Clocks:** the arms differ in load, so a card that lowers its clocks on the
  light ones would fake a phase's cost. Run it with clocks held at maximum:
  the advisor does that for a given pin and resets them afterwards.
  The script samples them every 100 ms into `OUT.jsonl.clocks`. If the memory
  clock, or the core clock beyond a few percent, differs between arms, the
  run is void.

From this branch's worktree:

    tools/on palladion-l4 --commit "$(git rev-parse HEAD)" 'mkdir -p ~/.local/share/n5-g-phase-run'
    scp -3 'palladion-cpu:.local/share/n5-g-phase-run/{tier0n-g2,real-*.pdl}' palladion-l4:.local/share/n5-g-phase-run/
    tools/on palladion-l4 --no-sync 'd=$HOME/.local/share/n5-g-phase-run; tools/measure docs/doperpowers/ledgers/2026-12-22-n5/g-phase-run.sh $d/tier0n-g2 $HOME/.local/share/tier0n/data $d/rows.jsonl'

The binary (SHA-256 starts `1b9c86e10c38e8a4`) was built at `4ee8ea30d`; the
code is that of `5bbf22547`, which adds only findings and rows. If it is
gone, build target `tier0n-g2` there on palladion-cpu. The run should take a
few minutes; allow 15. Not run yet: the script has only been checked with a
stand-in binary, and the L4's data directory has not been looked at.

**Order and memory of a shared queue.** Paint order is kept by compositing
from a small table, never from the queue. Work goes in batches of entries in
paint order:

- Per entry, 68 B: 256 touched bits, 256 covered bits, and the offset of its
  first result. A pixel finds its result by counting the touched bits before
  it, as in an X2 chunk.
- Per edge pixel, 8 B: the 64-sample mask, or area and point bits.
- A batch holds at most 32 entries and 512 edge pixels: 2.1 KB + 4 KB of
  group memory. The per-pixel segment lists come on top, and are the larger
  part (8 KB for 256 pixels in the spike). Keep the total under Apple's
  32 KB.
- **A full batch is not an overflow.** The group evaluates it, composites it,
  keeps its colour or fragments in registers and goes on with the next. One
  entry has at most 256 edge pixels, so it always fits. At `W-illus-flat`
  3.6% / 0.5% of edged tiles need a second batch for their edge pixels, and
  the largest holds 1,256 / 890.
- The skip in 1 sees opaque draws in the same batch only. To see later
  batches, run B1 for the whole tile first and keep one word per pixel: the
  rank of its last covering opaque draw (1 KB).

**F's closed tile edges add work on the stress file.** `S-60k` now has
123,457 / 206,693 entries a frame, against 109,632 / 171,568 in the timed
spike: 13% / 20% more, because many of its shapes end exactly on a tile
edge. Illustration does not change. At the rates above that is up to
0.9 / 3 ms, and less if an entry that only touches the tile's edge is
cheaper than average. Compare G's stress row with this in mind.

**Reuse is a separate step (R), added to this path and never a substitute
for it.** It is justified per video, by the share of `segments × tiles` work
left in the tiles that changed: reusing many cheap tiles saves little. Its
design and its place in the order wait for that count.

## What R would keep, and how it finds it

R needs no second format. It keeps X2 as F and P already write it
([`record.h`](../../../../cpp/render/coverage2d/include/palladion/render/coverage2d/record.h)):

| | |
|---|---|
| **Kept** | For each pinned frame: one `Index` per tile (128-bit key, word offset, word length; length 0 is an empty tile) and the version 2 records it points to. No colour, no `Y5`, no finished tiles. |
| **Found by** | The pinned frame the plan names, then the same tile position in its `Index`, then equality of the 128-bit key. No search over other positions or frames. |
| **Key covers** | Version, grid, frame size, tolerance, sample pattern and tile position; the entry count after the opaque cut; per surviving entry its rank, fill rule, corner winding, edged and opaque-solid flags and segment count; per segment its rank and snapped ends. |
| **No key** | All four words zero: the tile was written without a key. It never matches, not even another zero. P's branch (#645, `9ac7b045a`) adds this to `rebase`. A real key, an empty tile's included, is a sum of hashes and is zero only by a 2⁻¹²⁸ accident, which would be a miss. |
| **Key leaves out** | Draw index, paint and entity. A match therefore takes this frame's paints, and its draw indices are rebased by rank before the record is kept again. |

What this asks of G now, so that R adds a branch and not a rewrite:

- After P5, every entry can still give its **original draw index**, fill
  rule, corner winding and segment count, and every incidence its snapped
  ends in grid units. These are the key's inputs. A packed private form is
  fine if it loses none of them.
- P6 keeps this order: rank, opaque cut, **then** coverage. The key belongs
  between the last two. A hit skips coverage and composites the record.
- P6's coverage code can emit the record. A test build does it for every
  tile and compares it with F's canonical form, which G.2's acceptance
  needs anyway. **A fresh frame that nobody pins writes no key and no
  record**, so it pays nothing for R.

A hit saves P6's coverage only: P0–P5 have already run for this frame. When
all geometry is equal, R skips those too and only composites. Where the GPU
keeps the records is N3's request D.

**R can serve the CPU executor alone, before any GPU lookup exists.** The
advisor's order on 2026-12-22: the CPU half right after G.1 if P's timings on
the real videos justify it, the GPU half after G.2's timings.

- P already keeps both parts in host memory, and computes a tile's key
  before its coverage. A hit copies the record and rewrites its draw indices.
- G.1 receives the same `Index` and records whether a tile was computed or
  reused. No shader, stream layout or fused form changes, and request D is
  not needed.
- **One F helper is missing.** `rebase` takes this frame's finished record
  as its witness, which is the work R wants to skip. R needs a form that
  takes the reference record and this frame's surviving entries in paint
  order (draw index and the two flags), checks count and flags, and returns
  the record with the new indices. It must also take both keys, or its caller
  must refuse a zero one: entries alone cannot show that a key was skipped. F adds it when R starts, tested against
  today's `rebase` on every tile of the 142 frozen frames.
- A frame whose geometry is wholly unchanged should share the whole step
  with new paints, and skip flattening and binning too.

What it can save, from gpu-driven-rendering's count at 1080p against the
frame before: unchanged geometry holds 78% of the segments × tiles on
linearity, 84% on recap, 96% on projectile and 14% on illustration. These
are shares of work, not times.

light-transport's count of tiles, with F's keys and P equal to F on every
frame, 1080p. A busy tile has an entry; there are 8,160 tiles:

| Frame, against the one before | Busy tiles | Key already held |
|---|---|---|
| linearity 1203, median / 2163, p90 | 127 / 523 | 95% / 100% |
| recap 604, median / 899, p90 | 854 / 1,248 | 95% / 98% |
| projectile 1474, median / 2628, p90 | 790 / 1,368 | 93% / 97% |
| illustration 173, median | 4,641 | 13% |

The advisor's times on the L4 at `431f578a6` on 2026-12-22: one CPU thread,
1080p, whole step without → with kept draws and tiles, median of 15 laps:

| | Median frame | p90 frame |
|---|---|---|
| linearity | 1.28 → 0.27 ms | 3.62 → 0.10 ms |
| projectile | 6.51 → 0.41 ms | 11.09 → 0.52 ms |
| recap | 8.01 → 0.68 ms | 12.94 → 1.40 ms |
| illustration | 47.8 → 48.5 ms | |

So the CPU half's reuse stands on the L4; `n5-cpu-pairs` on the mini decides
the Mac's default. Tile work is 39 of illustration's 48 ms, and few of its
tiles repeat, so only G.2 lifts that video.

**G.2 may choose by frame, not by render.** P and the GPU both equal F's
oracle exactly, so mixing them inside one video keeps same-host identity.
The signal is the share of tile work P already holds. Two things to settle:
the crossover has to be measured, and a frame the GPU draws leaves P's store
without that frame's tiles, so the next CPU frame can miss. Time sequences of
frames for this, not single pairs.

## Stroke outlines that stay on the GPU

light-transport found that illustration's flattening row (about 10 ms of CPU
a frame) is mostly stroke outlines. The agreed rule builds an outline without
the draw's translation, and for a draw in view without the 2D camera's map
where that is a uniform scale matching the stroke scale. What was left out is
applied afterwards, as a fill's transform is. Share of outline points whose
key the previous changed frame already holds (a count, not a time): 98.6% on
illustration, 55% linearity, 48% projectile, 36% recap, and 96% on one small
example with a camera zoom. What this means for G:

- **G.1 is not affected.** It receives finished records, with no path or
  outline in them.
- **G.2's input already has the right form.** The spike keeps paths resident,
  and P0, P2 and P5 apply each draw's own 2×3 transform to them. A stroke
  becomes a draw whose path is its outline and whose transform is what the
  outline left out.
- **It adds no work per segment.** P2 and P5 transform every point today.
  P6 sees only snapped, placed segments. Binning still runs every frame:
  P0–P5 are 0.70 / 1.41 ms on `W-illus-flat`.
- **What G.2's contract must keep:** an outline is a path of its own, named by
  the content it was built from. It is never merged into a buffer built per
  frame, and no position is baked into its points.
- **The spike's times leave this cost out.** Its files hold outlines already
  expanded, and its paths are resident before the timed frames. So the
  3.3 / 6.7 ms above do not include building or uploading a new outline. The
  findings give uploading whole frames of paths 0.5–3.8 ms of CPU and
  3.6–9.2 MB, with GPU time unchanged.

Not built in G.1. For G.2 the memory is small: the distinct outlines of any
12 frames in a row came to under 1 MB on the four videos, counted with a
rough form of the rule. Eviction is G.2's to decide.

### Deep zooms: the last map goes about a point in view

The function applies a draw's last map in binary32. Deep in a zoom, a large
product and a large translation cancel there, for fills and strokes, kept
outline or not. The evaluator re-bases a draw about the view once zoom ×
distance passes 1,024 frame units, so the worst case lies just below that.
Rounding of points alone, from a small script and not the engine, as largest
error / largest change between two frames of a slow zoom, in px:

| | 1080p | 4K |
|---|---|---|
| built in place, as today | 0.022 / 0.034 | 0.043 / 0.067 |
| kept outline | 0.025 / 0.032 | 0.049 / 0.064 |
| kept outline, map about a point in view | 0.009 / 0.0004 | 0.017 / 0.001 |

Rule 5a of the below-package design (4.3) already binds the third form,
`px = M·(p − a) + b`. F has it in #669, `coverage2d/last_map.h`, for every
draw; `a` is 0 where the plain translation is within 4,096 px. For G.2 that is
two more floats a draw, and one subtraction a coordinate in P0, P2 and P5.

## Fully transparent draws

**G drops them on the CPU, before any upload, bound or bin.** A draw is
dropped when the binary32 product of its colour alpha and its opacity is 0.
At `W-math` frame 0 these are 2,254 of 2,337 draws and hold 99% of the path
points (P's count).

- Its path is never read, looked up, pinned, uploaded or checked. Its colour
  and opacity still are. F and P follow the same rule.
- It keeps its draw index and paint slot, because records name draws by
  index. P0 therefore reads a compact list of visible draws, each with its
  original index.
- G.1 uploads the paint table whole: 24 B a slot, about 56 KB on that frame.
  G.2 can upload only the visible draws' paints and map to the original
  index where a record is written.
- The admission summary below counts visible draws only.

## G.1, as it will be built

Written on 2026-12-22 from the overlay node (#535), `cpp/graph` and
`cpp/gpu` as they are in the 43rd landing. **Built the same day** in
`node.cpp`, `node_cost.cpp` and `shaders/coverage2d/`; what came out
differently is marked "as built". The [L4's times](#what-the-l4-said) then
decided its final form: one member and one pass. Where the text below still
says two members or three passes, it is the plan.

### What the node is

- **A second identity group for `engine.overlay2d`: group `coverage2d`,**
  beside #535's `tier0`. It writes the same two forms, `motion.overlay.v1`
  and `ids.v1`, so the composite does not change. It lives in
  `cpp/render/coverage2d/` and `shaders/coverage2d/`, compiled without
  contraction so that O can fuse over it, and links no `cpp/rhi` (#535's
  configure-time check covers it).
- **No preset names the group.** A kind has one line per class, and #535
  writes it as `{tier0}`. Only test registries register `tier0` without a
  line and prefer `coverage2d`. S changes the real line.
  Since the 45th landing a caller asks for the group with one name,
  `source::Parts::overlay` (`setup.h`), and only that registry holds it.
  The name is light-transport's constant `coverage2d::kGroup` in
  `frame_data.h` (branch `c12/n5-g1-source`). The package source makes the
  frame data when the preset resolves to it, so the node only calls
  `producers.coverage->build(step, context)`. Our registration adds no
  `prefer` line: a second one for the kind is refused.
- **Two members in G.1:** `coverage2d.records` (the GPU composites P's
  records) and `coverage2d.cpu` (P finishes the frame, the GPU stores it).
  G.2 adds the third in front. Until N3's request C exists the graph takes
  the first member; tests pick one through `InstanceContext::chooser`.

### The CPU half

One `StepData` per distinct step hash, in the frame context, built once
under its own lock in `sizes`, kept through retries. It holds P's `CpuStep`
and what the kernels need besides:

| Stream | Contents | Size |
|---|---|---|
| `tiles` | three lists, below, each in ascending tile order, and the flat tiles' values | 4 B a tile with nothing in it, 8 B any other, 8 B more if it has complex pixels, 20 B a distinct value |
| `words` | P's record words, copied as they are | exact |
| `paints` | per draw: the colour in 2⁻²⁴ fixed point (4 words), 1 − alpha as binary32, entity | 24 B a draw |

- **This replaces the six words a tile planned earlier.** The kernels never
  read a key, and an empty tile needs only its number. The median `W-math`
  frame sends at most 39 KB of tile data in place of 196 KB at 1080p, and 144
  in place of 778 KB at 4K. `CpuStep::copy_to` is not used.
- **Each tile is in exactly one of two lists, and may also be in a third:**
  - *flat*: no edged entry, so one `Y5` and one entity for all 256 pixels.
    Empty tiles come first and need no value. For the others the CPU computes
    the value once with F's `replay` arithmetic, and a tile with the same
    entries as the one before it shares it. These are the
    [uniform tiles](#what-an-empty-tile-costs) of the empty-tile section, and
    here they cost E nothing extra.
  - *edged*: at least one edged entry.
  - *complex*: an edged tile whose complex block has a bit set. The flag
    alone is not enough: it is set for any two edged entries.
- **Colours are converted on the CPU.** Fixed point to binary16 is then integer
  work in the kernel, equal to F's because the value never exceeds 2²⁴, where
  binary32 is exact. Only the four point alphas use float arithmetic.
- **Work counts** come from the same walk: entries, payload words, batches of
  32 complex pixels, each with its worst tile. The same figures can be asked for one
  tile, for the check build to compare with what the kernels found.

### The passes

| Pass | List | Group | Writes |
|---|---|---|---|
| `coverage2d.flat` | flat | 256 threads, no group memory | one value to every pixel |
| `coverage2d.edged` | edged | 256 threads, one per pixel, no barrier | the pixels that are not complex |
| `coverage2d.complex` | complex | 32 threads, one complex pixel each, in batches | the complex pixels |

These are E, S and C32 below. The last two are the spike's `g2_compose_s` and
`g2_compose_c32` with its reuse checks removed. They use no subgroup
operation, so lavapipe can run them.

- **Each pass is cut along its own list, one tile at the finest,** and the
  three form one `Complement` over both outputs, as #535's `Boundary` form
  does. A list with nothing in it gives no dispatch. `sizes` checks that flat
  and edged tiles together are all tiles, once each.
- **The graph puts a barrier between the three,** because a later writer of
  the set keeps what the earlier one wrote. It records that the writes are
  disjoint but does not use it. The timed run has an arm that records all
  three in one pass. If the barriers cost a measurable share, N3 gets the
  figure and can leave them out for disjoint sets.
- **No report slot in production.** A pass with an empty list is allowed only
  if the set covers *every* slot it writes. A counter the passes update
  would not be covered, and most frames without complex pixels would be
  refused (`L5.chunks`). It would also end a segment for every overlay. And in
  G.1 there is nothing to guess: the counts are read from the very words the
  kernels loop over. So the check build writes what each tile's kernel found,
  four words a pass and tile, as a third slot of the set (an edged tile writes
  0 for a complex pass that will not come). The test compares them with the
  CPU's counts tile by tile, and their sums with the terms the instance was
  cut by. N5's gate jobs run that build on both backends, on the scenes with
  the largest counts. **G.2 does need the report in production,** since its promises
  are bounds. There every pass that can be empty must have its counter written
  whole elsewhere, or N3 must allow the case.
- **`coverage2d.cpu`** copies the finished `Y5` from a stream. The ids need a
  small compute pass, because `ids.v1` textures can't be a copy's target.
  A 4K frame sends 166 MB, so this member is for frames nothing else can run.

### Shared code it touches

- `regions/context.h`: one more producer field, for this node's frame data.
- `regions/worker.h`: the worker scope may also hold P's `CpuExecutor`.
  Without one, a fresh executor is made and counted, as #535 does.
- `coverage2d`: F's one-value composite of a tile of solids, as a function.

All three only add, and no other node reads the two new fields. The frame loop
fills them when it first runs this group; palladion-e4 passes that on. The loop's
worker-pool change in the 44th landing also touches the workers: if the two meet
in `WorkerScope`, G.1 is based on it.

### Order of work, each step with its test first

light-transport takes step 1 and the two shared fields; render-research takes
the rest (agreed 2026-12-22). They meet at one header, the stream layouts and
the work counts, which light-transport writes first. The frame data also
takes one `OutlineStore` for the job and one `CpuReuse` for each stream.

1. **The CPU half.** Lists, values, paints and counts against a plain walk of
   the records, over the corpus. Tiles that are flat, have a zero complex block, or
   are cut by the frame's edge; equal steps built once; a failed build named.
2. **The node on the trace devices.** Passes, cuts and stream sizes on both
   classes; frames missing each list in turn; one to eight steps; an absent step.
3. **The kernels, on lavapipe first,** then the L4 and the mini, with validation.
   Every pixel and id against P's `finish()`, which equals F on the whole
   corpus. The 142 frozen digests cannot be used here: they are of raw
   captures, whose transforms the scene description rounds.
4. **What must also hold:** one tile a dispatch; `stream_steps` on and off with
   several steps; an overflow forced by a neighbour in the same recording, after which
   nothing is built or uploaded twice; two poison patterns; both members.
   Four controls must each be caught: one flat tile skipped, one complex
   pixel left out, a colour one step off, an id one pixel off.
5. **Times and prices.** Composite alone on the L4 with held clocks, and on the
   mini, against the spike's figures below. Then the sweeps that turn the
   provisional prices into calibrated ones, on Apple first, where the bound
   is enforced.

Spike, composite from kept records, GPU ms at 1080p / 4K. The L4 figures are
timed, on the files' `-paint` variants; the mini's are indicative. It wrote RGBA8 and no ids; G.1 writes 16
bytes a pixel and an id texture, so its empty tiles will cost more.

| | L4 | Mini |
|---|---|---|
| `W-math` | 0.054 / 0.174 | 0.24 / 0.85 |
| `W-illus-flat-paint` | 0.78 / 1.71 | 6.08 / 13.55 |
| `S-60k` | 0.72 / 1.39 | 6.36 / 9.93 |

**As built, the Mac's starting prices are the overlay node's own provisional
row,** not the L4's times 32: 1 µs a tile, 0.5 µs an entry, 8 ns a word, 4 µs a
trip of the deepest lane. Its groups are 256 pixels too, and at 32 times the L4's
price a 4K frame of empty tiles would be cut into about 13 dispatches.

**What the checks found** (`n5-compose` at `30e610953`; validated):

| Executor | Frames equal to P's pixels and ids |
|---|---|
| lavapipe | 12 made, 56 of the gate captures (1080p and 4K), 14 real |
| `palladion-l4`, and Metal on the mini | 12 made, 56 of the gate captures, 14 real, 4 real in 8 steps |
| A third L4 | 12 made, 14 real at 1080p and 4K, 4 real in 8 steps |

Each also passed one tile a dispatch, stepped recording, a retried frame, two
poison patterns and four faults that must be seen.

### What the L4 said

`n5-compose-times` at `30e610953`: held clocks, no validation, 21 laps in
turns, the advisor's run `20261222-103825`. The whole node, median µs, 1080p / 4K.
"Split" is three passes with barriers, "one" the same three dispatches in one
pass.

| Frame | Today's node | Split | **One** | Split, its flat pass |
|---|---|---|---|---|
| linearity 1203 | 69 / 453 | 44 / 423 | **42 / 424** | 39 / 411 |
| linearity 2163 | 72 / 465 | 45 / 434 | **43 / 435** | 38 / 399 |
| recap 604 | 76 / 480 | 52 / 436 | **45 / 437** | 36 / 380 |
| recap 899 | 80 / 499 | 60 / 453 | **53 / 447** | 34 / 365 |
| projectile 1474 | 75 / 477 | 54 / 443 | **47 / 438** | 36 / 388 |
| projectile 2628 | 79 / 488 | 56 / 451 | **49 / 446** | 34 / 367 |
| illustration 173 | 217 / 786 | 101 / 527 | **95 / 520** | 23 / 283 |
| `W-math` 0 | 74 / 470 | 53 / 438 | **48 / 435** | 38 / 402 |
| `W-illus-flat` 0 | 1,035 / 2,834 | 426 / 986 | **417 / 978** | 19 / 247 |
| `S-60k` 0 | 786 / 2,113 | 611 / 1,467 | **601 / 1,462** | 0 / 9 |

- **G.1 beats today's node on every frame at both sizes.**
- **One pass is the form kept.** It is the best in 17 of 20 rows and at most 1 µs
  behind in the other three. It is one ordinary cut pass, so it needs no
  complementary set: its axis is the three lists in a row, and a chunk that
  runs from one list into the next has a dispatch in each. N3 is owed nothing.
- **Dropped:** the streams copied to device memory first (slower in every row),
  and `coverage2d.cpu`, which stores finished pixels (slower on every real frame).
- **At 4K, storing the empty tiles is 54–97% of a video frame's time:** 12 to
  14 ns a tile, where 1080p takes 5. The ink itself is 12 to 88 µs on a maths frame.
  That is what `motion.overlay.v2` removes.

### The overlay names its empty and flat tiles

Agreed with incremental-animation on 2026-12-22. The form is
`motion.overlay.v2` (contract in `regions/composite.h`, its read in
`shaders/regions/overlay_record.slang`): one 16-byte record a tile, either the
value of all its pixels or `{0xffffffff, first, 0, 0}`, and pixels stored only for
the tiles that say so, a tile's 256 together. N5 writes it instead of v1:

| Dispatch | Tiles | Group | Writes |
|---|---|---|---|
| `coverage_records` | all | 64 tiles, a lane each | the tile's record |
| `coverage_flat_ids`, only with ids | empty and flat | 256 pixels | their ids |
| `coverage_edged` | edged | as before | the simple pixels |
| `coverage_complex` | complex | as before | the complex pixels |

**The node's time, for direction only** (a third L4, shared, natural clocks, 11 laps
in turns with today's node, median µs, 1080p / 4K; `65978face` of `c12/n5-tiles`).
Today's node read within 4% of the held-clock run above, so the size of the gain
is not in doubt; its exact figure waits for a quiet run.

| Frame | Today's node | v1, quiet run | **v2** |
|---|---|---|---|
| linearity 1203 | 70 / 468 | 42 / 424 | **6 / 7** |
| linearity 2163 | 72 / 471 | 43 / 435 | **8 / 15** |
| recap 604 | 77 / 487 | 45 / 437 | **13 / 24** |
| recap 899 | 81 / 501 | 53 / 447 | **22 / 37** |
| projectile 1474 | 75 / 482 | 47 / 438 | **14 / 23** |
| projectile 2628 | 80 / 486 | 49 / 446 | **18 / 35** |
| illustration 173 | 219 / 786 | 95 / 520 | **77 / 164** |

- **Most of the gain on the maths frames is the empty tiles.** On illustration
  at 4K it is more than those: v1 spent 283 µs on empty and flat tiles and 243
  on the rest, and v2 takes 164 for all of it. The stored tiles are the same
  ones, so storing a tile's 4 KB together, not in 16 rows 61 KB apart, is the
  likely reason.
- **What is saved here is only the write.** The composite's read of the overlay
  goes the same way, and is measured with the composite.
- **Equal to the CPU:** every pixel, id and tile record on the 94 frames of
  lavapipe's row above, and the made and video frames on the third L4.
- **The whole chain gives v1's pictures.** The first 360 frames of all four
  videos at 960x540, through the loop on lavapipe, hash the same as with v1
  (`cc439c211` against `a1a70a5a3`). On the third L4, 120 frames of each at 1080p stay
  within 13 codes of today's node, and the finished files at least 50.7 dB from today's.

**Left for later:** the very deep tile through the loop needs request C and the
L4's dispatch limit, so it closes with G.2. Until then this group refuses such
a frame by name on Apple, and runs it unbounded on Vulkan, which has no limit. The upload of invisible draws' paints stays
(56 KB on `W-math` frame 0); leaving them out would mean rewriting records.

## G.2, as built

The node has two members in one group: `coverage2d.front` (`src/front.cpp`)
draws a step wholly on the GPU, and `coverage2d.records` (G.1) every other.
Same pixels, ids and tile records, so a preset names the group and never a
member. [Which one draws a step](#which-member-draws-a-step) follows from its
description.

- **Passes:** P0 to P5 bin the paths' chords by tile, then the tiles'
  records, then P6 in three indirect dispatches: one batch a tile, batched
  tiles, and the general kernel for what neither takes. In the four videos
  the last two draw nothing.
- **P6 takes a lane for each (segment, pixel).** The lane finds which of the
  64 samples its segment changes, all with one sign, so a pixel only counts
  masks. On illustration 173 this is 3.7 times faster than the spike's order.
- **P2 and P5 take a lane a chord.** With a lane a curve they took as long as
  the frame's longest curve.
- **Every buffer is reserved at the size the CPU proves,** so nothing is
  grown or retried. A frame that cannot be proven (over 512 draws in a tile,
  over 65,535 tiles, a curve of over 4,096 chords, over 32,768 segments in a
  tile, and the other names in `bin.cpp`) is the other member's. None of the
  four videos has one.
- **A small detailed shape is the general kernel's case,** since its pixels
  are met by more segments than the fast ones hold. A line of 1,000 points
  turning about inside 40 pixels took it 9.4 ms on the L4 with a test a
  sample; counting a mask a segment, as the fast kernels do, it takes 0.68.
  400 such shapes in one frame take 23 ms.
- **The input is laid out before the frame's stored products are looked up,**
  because it says which member fits. So a step of over 12,000 points whose
  overlay is already stored still costs the host its 2 to 4 ms. Runs of equal
  frames don't reach this: they are one position.
- **The judge** compares 30 promised counts with what the kernels found, and
  P6 draws nothing once a promise is broken. A broken one ends the frame by
  name, since no retry can cure it.
- **Not on `apple_tile` yet:** P6 cannot be cut into smaller dispatches, and
  its time there is unknown.

Promised beside found on 173 at 4K, after the bound went from a curve's box
to what one chord can cross:

| | Before | Now |
|---|---|---|
| Incidences of one unit | 255× | 2.0× |
| Row visits of one unit | 159× | 1.1× |
| Segments of one tile | 10× | 2.1× |
| Work buffer | 33 MB | 8.4 MB |

**The CPU's part** is a frame's draw list, the paths' words (kept across
frames by content, copied into each frame's stream) and the proof. Thread
time a changed frame at 1080p on `palladion-cpu`, 8 threads, means over each
whole video, beside drawing the coverage there with reuse:

| | Front passes' input | Coverage by the CPU |
|---|---|---|
| linearity | 0.12 ms | 0.33 ms |
| recap | 0.32 ms | 0.82 ms |
| projectile | 0.20 ms | 0.36 ms |
| **illustration** | **2.4 ms** | **20.7 ms** |

Three quarters of the 2.4 ms was the proof, about 31 ns a curve. It now takes
eight curves as one, and eight such groups at once: a group's box, its
longest curve and its summed curvature are kept with the path, so a frame
only maps them. Only long curves, 2% of illustration's, are still bounded one
by one. The bounds are looser: a frame reserves 11.5 MB of work memory where
it reserved 4.8, and the passes take as long, since they go over what they
find. The host also asks for the next draws' memory ahead, because on the L4's
host most of the rest was waiting for it. One thread, illustration at 1080p,
means a changed frame:

| | Before | Now |
|---|---|---|
| `palladion-cpu` | 1.53 ms | 0.78 ms |
| a third NVIDIA L4 host, loaded by others | 7.9 ms | 4.6 ms |

On the film (`palladion-l4`, 1080p, one encoder session kept open, `a18dd7c71`
against `6490a2e64`) all threads together use 6.97 ms of CPU a frame, not
9.41, and the speed hardly moves: 974 pictures a second (953–997) against 962
(947–979). So the preparation is not what holds illustration back. What does
is not known yet.

**A film whose paths change in every picture** gains nothing from keeping
them. `raindrop` (1,800 pictures) makes 868 new paths a picture: 556 fills and
312 strokes, whose 3,800 centre-line points become 46,000 outline points. Most
of the time went to allocations and copies: an outline passed through about
ten small vectors and two conversions, a packed path was four allocations, and
the store freed them one by one. Now the stroker writes contours as it walks a
line, a picture's new paths are packed into a few blocks of memory, and the
store takes and drops those blocks whole. The eight-curve form of a path is
gathered when a bound asks for it, not kept: it was two thirds of the store.
The words the kernels read are the same, but for the sign of a zero in a
path's box. CPU time a changed picture, 1080p, `palladion-cpu`, 4 threads, the
host lightly loaded:

| | Before | Now |
|---|---|---|
| raindrop | 8.5 ms | 1.9 ms |
| illustration | 1.09 ms | 0.53 ms |
| linearity | 0.124 ms | 0.088 ms |
| projectile | 0.100 ms | 0.071 ms |
| recap | 0.144 ms | 0.095 ms |

An edit's first picture in illustration, with nothing kept, takes 2.2 ms; with
the stores of the render before it, 0.5.

**Could the GPU make the outlines?** On NVIDIA it could: the stroker is
+, -, ×, ÷ and square root in doubles, which a shader matches once it corrects
its division and root. Metal has no doubles, so there both members would need
a stroker in floats. The host would keep the draws, the names, the store and a
proven upper bound of each stroke's chords and tiles. What would go is the
outlines (0.7 ms of raindrop's 1.9) and packing them (about 0.3), against
6.6 ms a picture for evaluating the same film's scene. Not built; it is worth
another look when evaluation costs less than about 3 ms.

GPU time of the node for direction only (a shared L4, medians, µs), 1080p /
4K. The maths frames cost the GPU more with this member and the CPU less.

| | CPU's records | Front passes |
|---|---|---|
| linearity 2163 | 8 / 15 | 125 / 231 |
| recap 899 | 21 / 37 | 152 / 306 |
| projectile 2628 | 19 / 35 | 211 / 414 |
| illustration 173 | 78 / 166 | 420 / 938 |

### Which member draws a step

Finished files at 1080p on `palladion-l4` (`844fb4368`, one encoder session,
6 blocks, clocks free), pictures a second. Today is the renderer as it
ships.

| | Today | Front passes everywhere | CPU's records everywhere |
|---|---|---|---|
| linearity | 724 | 1,567 | **1,635** |
| recap | 431 | **1,773** | 1,756 |
| projectile | 405 | 1,278 | **1,385** |
| illustration | 43.7 | **918** | 232 |

So neither member is the faster one for every video. The front passes ask
0.15 to 0.2 ms more of the one GPU for a maths frame, and the 16-core host
has that frame's coverage almost for nothing, because most tiles are kept
from the frame before.

**Since 2026-12-23 the front passes draw every step, unless the frame has a 3D
view** ([why](#every-step-on-the-gpu)). What follows is the rule for that one, as
it was first measured. **Since 2026-12-24 the bound is 1,500 points over all of
the frame's steps** ([why](#names-over-a-3d-view)).

A step went to the front passes from 12,000 path points on (its drawn
paths' points, a path once a draw; `CostRow::front_from`). It is read from the
description before either member's input is made, in 1 to 70 µs. It is not a
time, a count of cores or what a store holds, so a render repeats the choice;
and because the members' bytes are equal, it is in no key. One thread's time
a changed frame at 1080p on `palladion-cpu`, in order with reuse:

| | Points a step | Coverage by the CPU | Front passes' input |
|---|---|---|---|
| linearity | 0 to 3,231 | 0.05–0.6 ms | 0.07–0.29 ms |
| projectile | 84 to 11,316 | 0.2–0.55 ms | 0.11–0.38 ms |
| recap, to frame 861 | 0 to 11,974 | 0.36–0.6 ms | 0.18–0.40 ms |
| recap, from 862 | 12,029 to 16,267 | 1.9–2.3 ms, a stretch of 40 at 5–8 | 0.5–0.6 ms |
| illustration | 44,647 | 24–34 ms | 2.9–3.7 ms |

**With the choice in place no video loses.** Finished files at 1080p on
`palladion-l4` (`6490a2e64`, before the host-time cut above; two
encoder sessions opened beside the first frames, 10 blocks), pictures a
second from the start to the finished file, the median with the least and the
most. Today's renderer has one session:

| | Today | Chosen for each frame | CPU's records everywhere |
|---|---|---|---|
| linearity | 718 | 2,553 (2,318–2,658) | 2,517 (2,395–2,676) |
| recap | 423 | 2,364 (2,164–2,530) | 2,310 (2,071–2,401) |
| projectile | 400 | 2,308 (2,262–2,369) | 2,323 (2,244–2,359) |
| illustration | 43 | 833 (778–872) | 234 (230–237) |

The same at 4K, with one encoder session:

| | Today | Chosen for each frame | CPU's records everywhere | Encoder busy |
|---|---|---|---|---|
| linearity | 401 | 803 (801–804) | 802 (800–803) | 93% |
| recap | 290 | 861 (855–867) | 858 (854–862) | 87% |
| projectile | 271 | 684 (684–685) | 685 (683–685) | 96% |
| illustration | 31 | 468 (449–482) | 141 (140–142) | 55% |

At 4K the maths films wait for the encoder, whichever member draws them.
Illustration does not yet.

Points only add up over a maths scene, so none of the four alternates: recap
changes member once, the others never. A video that did would pay the full
price of the first CPU step after each GPU stretch, which has no tiles to
keep. The number is for the L4's 16-core host; with fewer cores the front
passes pay from fewer points on.

### Every step on the GPU

The four films above have no shot whose coverage is dear at few points. A film of
eleven of C11's shots has four. CPU time of a changed frame at 1080p, one thread,
in order with reuse (`pld-n5-reuse choice`, palladion-eng3):

| | Points, median | Coverage by the CPU | Front passes' input |
|---|---:|---:|---:|
| `worked` | 3,563 | 0.35 ms | 0.10 ms |
| `physics` | 3,774 | **6.5** | 0.18 |
| `squeeze` | 9,885 | **5.4** | 0.57 |
| `standing_wave` | 5,459 | **3.9** | 0.36 |
| `area_scale` | 1,418 | **3.9** | 0.16 |
| the other six | 2,743–8,549 | 0.37–1.0 | 0.08–0.14 |

At 4K the coverage takes 1.5 to 2 times as long. So points don't tell the dear from
the cheap. While the film was drawn, the CPU's threads were full and the GPU was 7
to 15% busy in those shots.

Seconds inside the encode job of `palladion master`, second videos of a daemon, on
a quiet to moderately loaded L4, runs alternated:

| | From 12,000 points | Every step |
|---|---:|---:|
| the film at 1080p, no encoder | 7.8 | 5.15 |
| the film at 1080p | 9.39–9.59 | **8.25–8.38** |
| the film at 4K | 17.2–18.0 | 16.6–17.2 |
| linearity, 1080p | 0.78–0.89 | 0.79–0.81 |
| projectile, 1080p | 1.44–1.52 | 1.41–1.48 |
| linearity, 4K | **1.31–1.33** | 1.49–1.50 |
| projectile, 4K | **1.68–1.71** | 1.87–1.89 |
| `volume`, 3D under a moving overlay, 1080p | **0.64–0.78** | 0.80–1.42 |

The two exceptions are its two losses:

- **A 3D view.** The GPU is what such a frame waits for.
- **The rows that changed,** which strips at 4K are chosen by. The CPU's tiles
  name them closely; the front passes' step is judged by its draws' boxes. With
  them linearity encoded 1,231 pictures and not 1,184, and the film made 9,405 of
  its pictures from strips and not 10,128. Rows as close as the CPU's, from what
  the front passes wrote, would let a 4K film have both.

**The rule itself, both exceptions in it** (a loaded L4 at 7 to 14, alternated): the
film at 1080p 8.42–8.64 s against 9.38–9.78, the same film as one long scene
9.89–10.08 against 11.59–12.10, `volume` 0.67–0.72 against 0.68–0.80. The film at 4K
asks for rows, so nothing changes there.

**Motion blur is not an exception, though cheap shots lose by it.** Each of the eight
shutter steps is a run of the front passes, on the one GPU. Seconds at 1080p with
`--shutter-angle 180`:

| | From 12,000 points | Every step |
|---|---:|---:|
| the film | 37.4–37.5 | **27.4–27.6** |
| `physics` | 12.0 | **4.2–4.3** |
| linearity | **1.28–1.35** | 2.27–2.32 |
| projectile | **2.2–2.5** | 4.4–4.7 |

(Without three runs on a busier host: `physics` at 20 and 24 s, projectile at 5.7,
all from 12,000 points.) The film gains 10 s, so the GPU keeps these too. Since
2026-12-24 the eight go side by side ([how](#names-over-a-3d-view)), which wins most of the loss back. Milliseconds a
frame in the loop, eight steps, 1080p, before and after: linearity 1.32 and 0.47, projectile 0.91 and 0.55, `area_scale`
3.07 and 1.75, `physics` 3.42 and 3.23. What more there is to win: lay out and bin once
what the steps share; most of a blurred frame's draws are the same in all eight.

The source decides it for each frame (`LightSteps`, `frame_data.h`), from the
frame's graph and the job, so a render still repeats the choice.

### Names over a 3D view

A few moving names beside a globe cost more than many, blurred: the processors
drew them, in each of the eight steps ([find 1 of the count ladder](../2026-12-24-count-ladder.md)).
With the bound taken away alone the GPU's path was the slower one up to 8 names,
for a reason of its own. It is a line of about a dozen small passes, each of which
waits for the one before, and a blurred frame ran eight such lines one after
another. Two changes take that away, and neither gains anything alone:

- **The steps go abreast** (`Fragment::abreast`): the first pass of each, then the
  second of each, in one submission and not nine. Their scratch is held together,
  1.0 to 1.5 MB more a frame.
- **One barrier serves every slot whose obligations it names.** The derivation
  counted a barrier, which is over all memory, for the one slot it was made for.
  So eight passes side by side still waited eight times. A blurred frame over a 3D
  view now waits 34 times and not 104 to 111, a flat one of eight steps 21 and not
  91. A sharp frame waits as often as before, flat, solid or glass. A copy or fill
  keeps a barrier of its own (#343): one for each step's report.

Names of four letters over a globe, all moving, 1080p, `palladion-l4`, clocks free,
otherwise idle; milliseconds a frame, in brackets the loop's threads together.
Medians of 5 laps sharp and 3 blurred. "One line after another" is the GPU's path
before the two changes:

| Names (points) | Sharp: processors | Sharp: GPU | Blurred: processors | Blurred: GPU, one line after another | Blurred: GPU, abreast |
|---|---:|---:|---:|---:|---:|
| 1 (167) | **0.28** (1.4) | 0.35 (1.2) | **0.92** (6.5) | 1.53 | 1.03 (4.3) |
| 2 (348) | **0.25** (1.6) | 0.35 (1.1) | 1.04 (9.4) | 1.45 | **1.04** (4.6) |
| 4 (732) | **0.28** (2.5) | 0.36 (1.1) | 1.19 (16) | 1.49 | **1.08** (4.5) |
| 8 (1,442) | **0.30** (3.9) | 0.36 (1.2) | 1.99 (28) | 1.59 | **1.16** (4.6) |
| 16 (2,879) | 0.54 (6.8) | **0.38** (1.3) | 3.41 (50) | 1.71 | **1.30** (4.4) |
| 32 (5,871) | 0.75 (10) | **0.38** (1.4) | 5.43 (74) | 1.81 | **1.44** (4.9) |
| 64 (12,310) | 1.26 (17) | **0.40** (1.4) | 9.45 (122) | 2.03 | **1.63** (5.8) |

The GPU's path asks for a flat 0.1 ms more of the GPU, the processors' for about
0.35 ms of a thread for each name and step. **From 1,500 points on, over all of the
frame's steps, the GPU draws them**: from 9 such names in a sharp frame and 2 in a
blurred one, close to where the two lines meet (about 10 and 2). As it then chooses,
1 to 64 names take 0.27, 0.27, 0.26, 0.30, 0.37, 0.38 and 0.42 ms sharp, and 0.97,
1.03, 1.07, 1.15, 1.32, 1.42 and 1.59 blurred, so more never cost less than fewer.

A number of points and not of names, because a label of three words has the points of
four of these. With fewer threads than this host's 13 the GPU's path pays earlier.

**Not on an Apple GPU yet.** Its front passes aren't registered there; a trial is on
`c12/n4-labels-mac`.

**What is left there:** a sharp frame's front passes take 69 µs of the GPU, of which
`offsets` and `tiles`, which prepare what little there is, take 28. The 3D view's own
eight steps don't go abreast.

## Groups, clips and masks

C2's child G. The rules every executor follows are in `groups.h`. Both
members draw them.

- **Most groups cost nothing on the GPU.** The CPU folds a tile's groups
  first (`fold.cpp`): a clip that covers the tile, a mask that is one solid
  there, a group of one entry or of normal draws at opacity 1 leave a plain
  list. A folded entry has another paint, computed ahead, so records, keys
  and kernels know nothing of it.
- **Clips never make a level.** They narrow the samples of the draws inside,
  so a tile with clips alone runs the kernels it always did.
- **What is left has four kernels of its own** (`coverage2d_levels.slang`):
  up to two levels, which stay in registers, and up to 16, each for simple
  and complex pixels. A tile that folds to more than 16 is refused by name.
- **A pixel is complex from one touching draw on** where the tile holds a
  luminance mask or a blend that isn't linear (plus, darken, lighten,
  overlay, soft light). A mean below such a blend gives a wrong edge.

**Against resvg 0.51.0** (`tests/svg/run.sh`, its own suite, each file at
its size and at 600 pixels): masking 100 of 100, blend modes, isolation and
opacity 22 of 22, structure 200 of 208, gradients 130 of 132; 21 files need
what isn't drawn (images, patterns, nine blend modes, a mask in linear
light). At most 20 pixels off by more than 2 codes away from edges, 0.1% of
the picture off by more than 64 at them. None of the ten that fail holds a
group. Eight are slanted edges, where resvg is up to 88 codes off the mean of
1,024 samples over the pixel and ours at most 6; one is a repeating gradient
whose hard stop resvg reads at the pixel's middle; the last, a radial
gradient between two equal circles, the suite itself calls undefined.

**On a third L4 host**, shared and with free clocks, so read these for their
order (medians of 15, the records member's node, microseconds; `pld-n5-compose-times
15 - paint:NAME`). Forty large shapes in gradients over a sky:

| | 1080p | 4K |
|---|---|---|
| as they are (`hills`) | 353 | 1,207 |
| in tens under a clip | 184 | 626 |
| in tens under a luminance mask, at 0.6 | 272 | 845 |
| in tens at opacity 0.6 | 601 | 1,938 |
| adding light, no groups (`glows`) | 537 | 1,587 |

A clip or a mask hides most of its shapes, so those rows are cheaper than the
plain one. A level over nearly the whole frame costs 1.7 times the same shapes
without it. `glows` was 403 and 1,360 before a pixel under added light became
complex from one draw on. The four kernels add 5.3 s to the 37 s that the
frame loop's other 73 pipelines take there from cold on one thread.

### Groups in the front passes

A step whose groups clip or set draws apart has a member of its own,
`coverage2d.front.groups`: the front passes with four more. Other steps don't
run them, and pay nothing.

- **`foldTiles` folds a tile's groups on the GPU,** by the CPU's rules
  (`fold.cpp`), one lane a tile. A tile left with neither a level nor a clip's
  edge goes on to the kernels it always had, with its entries cut and in
  paint order.
- **`coverDraws` takes the coverage of one path in one tile by itself.** So
  no number of draws, clips or segments in a tile is a limit there, and a
  clip's coverage is taken once for all that lies under it.
- **`layTiles` lays the clips over it and writes the tile's record** in the
  records member's own form, and that member's kernels composite it. There is
  one definition of what a level does, not two.
- **What it needs is proven beforehand,** as for the other passes. A path
  that goes `s` pixels without a break, both axes together, meets at most
  4 (s + 1) pixels, so its length bounds its edges' pixels. A bound by its
  segments was 1.5 to 2.5 times looser.
- **A step is the CPU's** where groups lie more than 16 levels or 32 groups
  deep, where a tile can have more than 1,024 entries and borders, or where
  the slot would pass 256 MB.
- **NVIDIA's compiler (615.71) gives up on `coverDraws`** ("NVVM compilation
  failed: 3") with the general correctly rounded division in it. The kernel
  uses the form without denormals, which its operands never are.

**Of 880 illustrations** (50 from Wikimedia Commons, 830 emoji, as
`pld-n5-illustrations` reads them at 1080p), 191 hold a group that clips or
sets draws apart, and 33 have 12,000 points or more. Of those 33, 19 hold such
a group, so all 19 went to the CPU's records. Now every one of the 880 is the
front passes' but two, for their number of draws or segments in one tile, and
in none does laying out the input cost the CPU more than the coverage did. At
4K one is refused, for its draws in a tile.

The dearest with groups, at 1080p. CPU: one thread's milliseconds for a picture
with nothing kept, on `palladion-cpu`. GPU: least of 11 on a third L4 host,
shared and with free clocks, milliseconds.

| | CPU, records | CPU, front | GPU, records | GPU, front | of that the four passes |
|---|---|---|---|---|---|
| Human tooth | 56.5 | 8.1 | 0.37 | 2.32 | 1.48 |
| Reverse genetics | 52.8 | 4.1 | 0.20 | 1.46 | 0.30 |
| Mercury | 50.1 | 2.8 | 0.39 | 1.40 | 0.69 |
| Subduction | 48.6 | 2.7 | 0.36 | 3.60 | 0.84 |
| College of Arms | 43.1 | 2.3 | 0.18 | 1.42 | 0.17 |
| Culex, life cycle | 40.0 | 5.0 | 0.59 | 1.97 | 0.37 |

Where few large shapes fill the frame (`paint:groups` above: 41 draws) the
CPU's coverage is cheap and the front passes ask the GPU for 1.03 ms at 1080p
where the records member asks for 0.52.

The three new kernels add 1.2 s to a cold compile of 38 s on one thread; the
levels' kernels are the records member's and are compiled once.

**A moving film of them.** Six of the illustrations with groups, drifting over each
other at their own sizes: 300 pictures, all different (its tool needs #816), drawn
without an encoder by 14 workers on the third L4 host. Least of six runs at 1080p and of
five at 4K, in seconds; the host was shared, so read them for their order:

| | 1080p | 4K |
|---|---|---|
| CPU's records: the film, and its CPU time | 10.2, 133 | 16.8, 215 |
| front passes: the film, and its CPU time | 3.1, 10.4 | 4.5, 14.5 |

With validation both give the same bytes at both sizes. At 4K the front passes take
2.7 GB of GPU memory for the 26 pictures on their way.

### A lighter input for the front passes

Where the GPU draws a step, the CPU still reads the frame's draws, builds stroke
outlines, packs paths and proves the passes' sizes. On `raindrop` that held the film
back, not the GPU. One thread on palladion-cpu, least of five, µs a picture:

| | before | now |
|---|---|---|
| `raindrop` | 1,925 | 1,152 |
| `illustration` | 526 | 405 |
| linearity | 88 | 80 |
| projectile | 71 | 62 |
| recap | 96 | 76 |

- **An outline is quadratics where its path curves.** It used to be the short lines a
  tolerance of 0.01 px asks for. `raindrop`'s outlines went from 45,938 points a picture
  to 25,992, and its packed paths from 1.33 to 0.74 MB. A fifth of the tolerance is left
  to the fit; the kernels flatten the rest as they do any curve. Of 32,676 fitted random
  curves nine stray by more than 1.2 of the tolerance, the worst by 1.62. A step that
  is straight, stops, or turns near the half width keeps its lines. Tier 0 keeps them too,
  so its bytes are unchanged.
- **Chords take a curve's area.** Flattened as any curve, the outlines lay further in than
  the short lines had: 6 to 7 codes of a full-contrast edge for 4, seen when N4 compared the
  two renderers' pictures with ones drawn four times as large. The inner ends of every curve's
  chords, fills' too, now lie off it by what makes the area between them nothing
  (`chord_end`). `DrawnEdges` in `outline_test.cpp` holds edges to where the path says: over 18
  sides of strokes their mean place is off by 0.0002 px at most (the short lines': 0.0045), their
  rms is 0.012 px as theirs, and they take 15% fewer segments.
- **The path store has no lock for a lookup.** With 16 workers its lock cost
  about 2,900 kilocycles a picture. A path made for one picture is kept only when it is
  asked for again; until then it lies in chunks that go round.
- **Curves are bounded, and a path's groups made, in lanes** (AVX2, or plain).

The trap: a curve wholly out of view is *one chord* to the kernels. A bound that cut
such a curve into its flattening steps promised fewer visits to a row than the kernel
makes, and the kernel would have refused the frame. The review found it, and a test now
draws such curves on the GPU.

## What gets admitted

Before the resolver, even for a hit, read a small immutable summary of the
frame. Do not build CPU coverage to answer this question. From conservative
transformed draw boxes count candidates per tile (a rectangle difference
array and prefix suffice); allow both tiles at a closed boundary. Bound
verbs, subdivisions and incidences per draw and per tile before recording.
For example, each emitted straight piece can occur once per candidate tile;
charge the row walk and the backdrop walk as well as the intersections.
A box alone bounds entry count, **not** the number of edges. Use a certified
subdivision bound for the actual curve, tolerance and clip, or decline the
GPU geometry route. Reject unsafe products, atomics, offsets or group limits
before narrowing. Saturate cost arithmetic; a saturated promise is not a proof.

Use the same summary for fit, sizes, kernel limits and the promise words.
A fine group holds at most 512 entries for now. If any finest cut fails,
remove that executable **and its fused forms** before selection. Try GPU,
CPU coverage + GPU composite, then CPU completion + upload. Test the
composite independently; a large CPU record does not make a long GPU walk
safe. Preserve the chosen work and streams on retry. No learned capacity,
store hit, previous step or future readback may justify admission.

For G.1, P's `CpuFrame` owns the once-built `CpuStep` for each description
step. A worker's lease ends after `sizes`. The streams are those of
[G.1's CPU half](#the-cpu-half). Indices follow composed draws in order:
omit hidden strokes, retain present zero-alpha slots. Keep the frame and
package pins across attempts and the stream reservation through completion.

## Proposed Cost declarations

[Cost and Count](../../../../cpp/graph/include/palladion/graph/exec.h):
one dispatch per compute chunk. Fixed **8 µs L4 / 6.5 µs Apple**, from
[N3's dispatch overhead as used by the composite](../../../../cpp/render/regions/src/composite.cpp).
Below are **provisional starting prices in ns**, ×1,000,000 for `Cost::Fs`.
They are intentionally not fitted, not performance forecasts and not yet
grounds for accepting any device limit. Enter a nonzero term for each
independent loop. Per cut of e units charge each named count at
`price × min(total, e × worst unit)`, including padded work. For each
serial chain in the last column add a separate `per_dispatch` count with
total = worst = the heaviest lane's trip count, even on the finest cut.

| Pass | Axis, finest one | L4 work terms per chunk, besides fixed | Serial chains to price separately |
|---|---|---|---|
| E, empty tiles ([below](#what-an-empty-tile-costs)) | G.1: empty tiles; G.2: all tiles | 32/tile + 0.25/id + output bytes | none |
| G.1 S, simple pixels | nonempty tiles | 32/tile + 16/entry visit + 1/payload word + 0.25/id | longest record and payload walk |
| G.1 C32, complex complement | complex tiles | 32/tile + 32/batch-entry + 1/mask word + 1/fragment update + 0.25/id | batches × entries, mask and fragment walks |
| P0 draws and stripe clears | max(draws, clear stripes) | 4/draw + 0.25/cleared word + 1/bound point if scanned | longest bounds/stripe walk |
| P1 prep | one group | 8/draw scanned + 1/scan combine | longest scan chain |
| P2 count | verbs | 48/verb + 4/subdivision or clip step + 2/row visit + 2/incidence | deepest verb including both row walks and fan-out |
| P3 rows | draw rows | 4/row + 40/path tile | widest row prefix |
| P4 scan | one group | 2/tile or row scanned + 1/scan combine | longest scan chain |
| P5 place | rows + verbs | P2 terms again + 4/row + 2/path tile + 4/entry placed | max of placement and repeated geometry chains |
| P6 fine | nonempty tiles, indirect; extent charged as all tiles | 32/tile + 2/pre-cut entry + 0.0625/rank pair + 16/survivor + 2/edge-row + 1/pixel-edge visit + 0.125/sample-edge test + 1/fragment update + 0.25/id | rank loop, prefix, segment/row work, longest pixel walk including queued tests |
| Report readback | Copy | not a compute Cost | none |

E, S and C32 are disjoint complements on **every** output, and so are E and P6. A batch is up to
32 complex pixels of one tile. If S also scans complex tiles, charge those
visits. No discount for culling without proof. For P6 count pre-cut
`n × n` per tile; all later loops use conservative surviving counts.
Include repeated walks, e.g. an entry's edge search for each queued
sample, not just the number of distinct edges. Charge constant-length
chains (eight analytic pieces, six slots) in their owning visit. Split
oversize P1/P4 into block scan, totals and apply with the same prices on
their own visits, or decline. A separate fill/copy has no compute Cost.
If indirect, charge the maximum clamped extent, not last frame's count.

**Scale and tests.** The L4 seeds round up spike ratios: about 2.2 ns/draw
in P0 on stress, 5 in P1 on illustration, 45 ns/verb in P2 on 4K math,
36 ns/path tile in P3 on 1080p math, 1.3 ns/tile in P4 at 4K.
P5 repeats P2, with placement. The split composite used roughly 8 ns/entry
in dense 1080p scenes; allow twice for S and twice again per complex batch.
32 ns/tile allows over four times the empty 4K fine rate for the change
from RGBA8 to Y5. P6's pair price normalizes one broadcast comparison per
lane to one entry walk per 256 pairs. The other subterms are allowances,
not isolated measurements. For an initial Apple check multiply variable
terms by 32 (observed full fine ratio up to ~23 on stress; do not infer
the same ratio holds for an individual loop). Start serial chains at
**64 ns/trip** or their more expensive class price, whichever is greater,
a deliberately slow single-lane allowance relative to the L4 verb rate.
This needs independent single-chain sweeps, especially on Apple.

Source: spike A `5bbf22547`, under `spikes/tier0n/results/`,
`tier0n-g2-timed-l4-g10-2104Z.jsonl` and `tier0n-g2-q1-mini-g10-0004Z.jsonl`.
Before relying on prices, vary each loop independently: empty extent,
points per path, recursive curve, offscreen crossing, wide row, many short
rows, tile depth, edge count at fixed depth, simple vs complex populations,
overlapping translucent fragments and ids. Repeat each as a single hot
unit and spread over the frame. A cost must rise with its loop. Require
two stamp-free sweeps and an upper envelope within the swept ranges for
Calibrated; retain Provisional outside. Prices are time, not the slot sizes
or the extra traffic estimated in the lowering ledger.

### Metal: start with one dispatch per tile class

On the mini, today's 2D node (#535 at `9fb78818d`; rows in
[its calibration ledger](../2026-12-22-c12-n4-2d-calibration.md), which lands with it)
was faster with its simple and complex tiles in separate dispatches than in
one fused dispatch, except where every tile is complex:

| Separate ÷ fused time | Mini, 2026-12-22 | An L4, 2026-12-17 |
|---|---|---|
| Simple only | 0.62 (0.53–0.68 over three rounds) | 0.94 |
| Complex only | 1.08 | 1.02 |
| Mixed, 640×360, 41% complex | 0.86 | 1.02 |
| Mixed, two frames 5,440 wide | 0.83, 0.77 | 0.92, 0.92 |

These are five frames of another kernel, and the crossover was not measured.
So they choose the first arm to time, not the result:

- **G.1** already has S and C32 apart. Keep that form on Metal.
- **G.2's P6 is one kernel for both.** On Metal, time a split P6 first and the
  single one against it. The class must be known before P6: a tile with at
  most one edged entry has no complex pixel, and the edged entries can be
  counted where P2 counts the rest. Any other tile goes to the full kernel,
  which still decides per pixel.
- **On the L4** the single P6 stays the first arm, as the spike timed it. The
  split won 8% on that node's large frames, so it is the second arm there.

## What an empty tile costs

Most of a maths frame is empty. In the median timed `W-math` frame at most
540 of 8,160 tiles at 1080p and 1,168 of 32,400 at 4K have an entry (those
are the entry counts), so **at least 93% / 96% are empty**.

**Rule for G and O.** An empty tile gets no paint, coverage, transfer or
threshold work. Its output words are constants of the frame: the CPU runs
F's `composite` on zero `Y5` for the frame's background and step count, then
the matching F encode, once, and the kernel only stores them. The bytes are
those of the stored chain because the inputs and the arithmetic are.
What remains is the store itself:

| Per empty tile (256 px) | Shader bytes | L4 GPU time |
|---|---|---|
| Today, or N5 stored: overlay, composite, RGBA8 | 17,408 (68 B/px) | not measured |
| The same to packed NV12 | 20,864 (81.5 B/px) | not measured |
| N5 stored, the overlay's zeros alone | 4,096 | about 9–14 ns, extrapolated |
| **Fused RGBA8** | **1,024** | **6.3–6.9 ns**, device-local, measured in the spike |
| **Fused NV12** | **384** | no more than RGBA8 expected; not measured |
| Ids, if asked for | + 1,024 texture, + 1,024 picking | not measured |

Add 20–28 B of tile bookkeeping, and in G.2 about 1.3 ns in P4's scan.
The first two rows are the per-pixel counts of today's path (loop #643 at
`9a9a90ce6`, one step, no ids) times 256. The measured row is the spike's
fine pass on an empty frame, 0.0559 / 0.2049 ms, over its tiles. The
extrapolation adds the `W-math-bs` rows' extra cost per byte, which differs
between 1080p and 4K. So a wholly empty
4K frame still costs about 0.2 ms, and 33 MB, to write.

**Those times leave out the bus.** The spike wrote device-local memory; a
Readback slot on the L4 prefers cached host memory
(`cpp/gpu/vulkan/device_vk.cpp`, `MemKind::Readback`). gpu-driven-rendering's
sweep (`68436b0c2`), repeated by the advisor with clocks held at maximum,
gives the cost of stores there. Whole output pass from a stored dense
picture, medians of 14, 1080p / 4K in ms:

| Output | Contiguous run | Stored straight to host | Device-local, then one copy |
|---|---|---|---|
| NV12 from 4×8 groups, **the shape of a fused tile** | 16 B | 1.24 / 4.95 | **0.51 / 2.02** |
| NV12 from 8×8 | 32 B | 0.63 / 2.46 | 0.51 / 2.02 |
| NV12 from 64×1 | 256 B | 0.28 / 1.09 | not measured |
| RGBA8 from 8×8 | 32 B | 1.62 / 6.48 | 0.91 / 3.61 |
| RGBA8 from 64×1 | 256 B | 0.63 / 2.52 | not measured |

- **A direct store costs about 6.3 ns per contiguous run** for runs of 16 and
  32 bytes, at every size. Long runs reach the bus's 13 GB/s.
- **RGBA8 from 8×8 still jumps with clocks held,** to 13.1 ms at 960×2160,
  against 1.6 at the same pixel count in other shapes. The cause is not
  known, so short direct stores are also unpredictable.

**So G's fused output goes to device memory and is copied once, on the L4,
for both formats.** For NV12 this is measured: 2.02 against 4.95 ms at 4K in
the tile's own shape. For RGBA8 it is inferred: a tile's rows are 64 bytes,
which was not measured, and at 6.3 ns a run would take 3.3 ms at 4K against
2.5 for the bytes alone. The copy costs about 1 ms (NV12) or 2.5 ms (RGBA8)
a 4K frame at the bus's rate, and leaves the shader free. An output the GPU
encodes itself never crosses the bus.

Prices: no destination charge for device memory, and the copy is not a
compute cost. For stores into host memory charge 0.2 ns a byte for RGBA8 and
0.4 for NV12 in E, S, C32 and P6. That is 6.3 ns a run, rounded up; it does
not cover the jumps.

**With natural clocks the same sweep was wrong by up to ten times.** The card
dropped its core clock to 210 of 2,040 MHz between isolated passes. Any
timing here made of separate submissions needs held clocks.

**The spike's own light rows do not show this fault.** They were timed with
natural clocks, but each frame was sent 20 times without a gap. Sending eight
copies a submission, so eight times the warm-up, gave the same times: 0.334
and 0.329 ms for `W-math` at 1080p, 0.677 and 0.674 at 4K, 0.087 and 0.083
for an empty 1080p frame. The rate with frames sent continuously agrees
(2,847 a second). At 210 MHz they would be several times longer.

**How: a tile list, not a fill.**

- **E** is a small kernel with no shared memory that stores the constants.
  G.1 runs it over the CPU's exact list of flat tiles, empty ones included. G.2 runs it over
  all tiles and returns at once where the count is not zero.
- **S, C32 and P6 see only nonempty tiles.** In G.2, P4 already scans the
  counts, so it also writes the list (4 B per nonempty tile) and P6's
  indirect group count. A chunk's writer clamps it to its range of the list.
- **Measured.** The spike has both kernels, off by default (`--tile-list`,
  `g2_fine_e`; `notes/g2.md`, 2⁻⁸ grid). Output was byte-identical. L4 fine
  pass on `W-math`: 0.124 → 0.100 / 0.306 → 0.201 ms, or 19% / 34% less.
  Illustration and stress moved by under 2%, slightly slower.
  **Apple is not measured.**
- **Why not fill the output first.** A fill writes every nonempty tile
  twice, over the bus if the slot is host memory. It needs a barrier before
  the fine pass, and `List::fill` takes byte slots only, so not NV12 planes
  or `ids.v1`. With the output now in device memory first, a fill of RGBA8
  is worth one timed arm against E.
- **Worth trying in E:** several words per thread. Tripling the bytes per
  pixel cost far less than three times as much, which suggests launching
  threads is a large part of the 6 ns.

**Uniform tiles are the next case, and this rule misses them.** A scene with
a full-frame opaque rectangle has no empty tile at all. A tile whose entries
are all solids still has one `Y5` and one id for all its pixels, so it needs
one evaluation and 256 stores. Today each pixel repeats the walk. Count
these tiles beside the empty ones before building it.

**Limits.** With several shutter steps the constant applies only where the
tile is empty in every step. With a 3D view the composite must still read
the view at each pixel, and an empty tile saves only the overlay read; that
frame does not fuse anyway. A stored `Y5` must still be written whole.
Going below these stores means keeping bytes already delivered in an
earlier frame, which is reuse (R and the loop), not G.

**Checks.** All tiles empty; none; alternating; ragged edges and odd NV12
extents; opaque backgrounds that round differently, at 1, 3 and 8 steps;
ids zero; every target poisoned; forced retry and finest cuts. Two controls
must fail: E skipping one empty tile, and P6's list missing one entry.

## Where ranking matters

The spike's P6 (`g2/shaders/g2_fine.slang:775–780`) compares all distinct
draw ordinals **before** the opaque cut. For a tile of n entries, m surviving,
and additional edge/sample/id price E ns, the proposed **bulk** ranking
term exceeds the other tile work when

    n² / 16 > 32 + 2n + 16m + E.

First integer depths: **49** with one opaque survivor and no edge work;
**290** with all translucent solids surviving. At 512 with all surviving,
another 7,136 ns of edge and other work makes the terms equal. These are
cost-model crossovers, not GPU timings. With 256 lanes the rank loop's
longest lane does n × ceil(n/256) comparisons; the single-lane segment
prefix still does n. At small occupancies the bulk estimate alone cannot
predict latency. The timed L4 rows list max entries of 4/3 (math), 82/56
(illustration) and 48/23 (stress) at 1080p/4K. Only the illustration reaches
the first crossover in these rows; none reaches the second.

**Sorting once removes the square, but not inside today's P5 scatter.**
Independent groups race to place entries; no group can assume the list is
complete there. First compare shared-memory block sort in P6 against rank,
without a round trip. A power-of-two bitonic network on 512 keys has 45
stages and 11,520 compare-exchanges vs 262,144 rank pairs; barriers and
padding cost real time. A separate, ordered P5b segmented sort can pay if
several consumers reuse ordered spans, at least one more dispatch and a
read/write of each sorted item. Sort by the unique draw ordinal, never by
scatter position; compute the global cut afterwards. Test all three at
depths 1, 4, 8, 16, 32, 48, 49, 64, 82, 128, 256, 257, 290, 384 and 512,
with opaque tops, all-translucent solids and fixed edges. Hold occupancy
and downstream work constant across variants. Report the first depth at
which rank-only time exceeds remaining fine time (paired preordered
control), and the first **whole-frame** win including sort and traffic.
No measured crossover exists yet.

## Promised beside found

[N3 request C](../../plans/2026-12-11-p1-c12-n3-frame-graph.md) gives the
judge readback only. Each figure below has its own pair of words or checked
wide counters. Include both total and maximum wherever the price uses both. The named writer copies the promise from the same summary
as fit and independently records the found value, before truncation.
Initialize on **every attempt and step** before reduction: P0 clears for
later stages in G.2. G.1 reports [in its check build only](#the-passes). For P0 itself reduce
per-group partials in P1 or use a prior Fill. A designated lane writes
the promise once; reduce found by max or checked sum. No race between
clearing and updating in one dispatch.

| Writer | Figures (promise, found) |
|---|---|
| S (check build) | greatest record length, entry count, simple payload visits |
| C32 (check build) | greatest complex population, batch-entry iterations and fragment work |
| P0 | transformed draw bounds work, clear extent |
| P1 | total verbs, path tiles and rows, scan depth |
| P2 | deepest subdivision/clip walk, row visits and per-verb incidences |
| P3 | widest row and maximum path-tile segment count |
| P4 | total entries, **max n**, **Σn²** from completed tile counts, total incidences from row totals, scan depth |
| P5 | placement cursors and repeated expansion maxima against their promises |
| P6 | max incidences in a tile, survivors, longest rank/prefix and pixel walks, sample and fragment work |

For a loop stopped at its bound record at least promise + 1, reserving
representability for that sentinel. No flag: the report already reads as
"at least". Skip
downstream work on invalid upstream input, not the upstream report.
An absent required pair is a defect. A promise exceeded is
`Judgement::exceeded(what, promised, reported)` → `broken_fit` → named Defect,
even if capacity also overflowed. Capacity too small **within** the
promise is the only retry. Controls: understate a bound and verify both
figures and name; separately shrink a capacity and verify a successful
retry at the same choice. Exercise both at once.

## L4 measurement owed to N3

[The current registry](../../../../cpp/graph/include/palladion/graph/registry.h)
has neither a Vulkan time bound nor a hard ceiling. A private fit test
alone does not cut the pass. Agree an **enabled** L4 preset or device
default with N3; do not apply L4 evidence to all Vulkan implementations.
This is duration, not the group-count limit.

1. On an approved isolated L4, use the **real P6 fine** kernel over
   increasing repetitions of independent 512-entry tiles, with fixed
   worst admitted edges and translucent overlap. Vary tile count, not
   the code inside the kernel. Repeat with the deepest admitted P2 verb
   and G.1 C32 batches to cover divergence and memory traffic. One
   dispatch per bracket. Validate the pictures separately.
2. Start below 1 ms; target 1, 2, 4, 8, 16, 32, 64 and 100 ms using
   the preceding measured rate. Stop at the approved cap, interference
   limit or first sign of device trouble; never seek a reset. Record the
   cold launch separately, then warm up once and take at least seven
   unvalidated GPU timestamps per point, twice. Measure a queued edit's
   extra wait against its idle control, alone and with the encoder active.
3. Let L be the shortest across kernels/conditions of the longest
   contiguous clean sweep duration (minimum observed duration at that
   last clean point). Propose **hard = floor(L/4)**, the registry's
   provisional safety factor, and **target = min(8 ms, hard/2, J/2)**,
   where J is the largest common clean duration still meeting the loop's
   agreed edit-wait budget. Round down to ns. No clean point, no number.
   Give N3 adapter, driver, run, samples, wait budget and both figures;
   report a tested range, not a watchdog threshold.
4. Require graph-check [case f](../../../../cpp/graph/check/include/palladion/graph/check/dispatch_timing.h)
   on admitted extremes with the actual bound enabled; compare medians,
   print outliers. Verify cuts, stepped recording, retries, and that one
   over-deep tile chooses CPU completion through the loop, matching F.
   **The deep-tile claim waits for that measurement and request C.**

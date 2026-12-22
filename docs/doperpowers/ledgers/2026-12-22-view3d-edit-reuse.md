# W-3d edit reuse: restrict the view first

**Recommendation (reasoned). Do not port the packed ray-hit cache to the GPU.**
Try a restricted raster and resolve on fresh shutters first. Only then
test whether keeping **one completed linear picture and its opening IDs**
saves more across local edits. The raster-only L4 results are below.

## What could actually disappear?

**Measured, earlier renderer.** W-3d on L4, 3840×2160, eight shutter
steps, four spatial samples, GPU ms/frame. Use [K6.f a2, not 4× the
1080p figure](2026-12-10-archrev-ground/g4-perf-evidence.md#L577).
The later 27.918 ms is K6.g at **1080p**. A separate [warm C1 replay](../../../perf/baselines/c1-recomposition/takes/palladion-l4/w3d-take2/replay.jsonl)
at 4K reports 99.673 ms GPU median, 107.133 ms elapsed/frame, one slot,
no pass split.

| Opaque | Shaded list build | List resolve | Composite | Other by subtraction | Total |
|---:|---:|---:|---:|---:|---:|
| 4.82 | 28.42 | 34.00 | 27.80 | 4.83 | 99.87 |

**Read in code at 72d4d784f.** [view3d](../../../cpp/render/view3d/src/view.cpp)
draws opaque, clears heads and initializes pools, builds translucent
mesh and card lists, resolves shallow pixels, dispatches tails and reports
demand. It writes full views. [Swept composition](../../../shaders/regions/compose.slang)
already skips middle work outside moving regions; it reads opening IDs
at step 0 and reconstructs held colour from step 7 in the original addition
order. [New path checks](2026-12-13-c12-motion-findings.md#L254) establish
parity, not 4K rates. The [capacity runs](../specs/2026-12-11-below-package-design.md#L794)
and [native 4K pressure](../../../perf/c11/resolution.md) count demand
and retries. I found no comparable timed, whole W-3d 4K pass split for
this producer. Do not assign K6's times to its shallow/tail kernels.

**Reasoned ceilings in the old buckets, not predicted savings.** Let
`d` be the fraction of pixels redrawn over the shutter. Even eliminating
*all* 3D and composite work leaves 4.83 ms. Uniform-cost examples below
are sensitivities; a small region can contain almost every deep list.

| Change | Work that can go away | Gross limit, GPU ms |
|---|---|---:|
| One mesh moves | Opaque, build, resolve and fold outside damage; redo all draws inside, including revealed surfaces | ≤95.04; uniform model 95.04 × (1−d) |
| One local material | Same regional rule if influence is local. For fixed opacity class, visibility could survive, not shaded values or tie winners | Same; visibility alone at most 33.24 of raster/build, **before** reshading |
| Global light | No clean-region claim. Independent visibility could avoid raster/list discovery, not lighting, recomposition or necessarily sorting | 0 on proposed path; <33.24 from discovery alone |
| Camera | Keep resident meshes, not visibility or image results | 0 incremental pass savings |

**Measured discrepancy.** The private CPU study on `trial/n4-lane-group`
(`448b15426`, `docs/doperpowers/ledgers/2026-12-20-motion-transfer.md:710–860`)
cut 80.4 M tests to 3.0 M over
two six-edit chains at 320×180. It still retests triangles and shades.
Hardware raster does **none of that ray search**. The CPU blocks are
not native depth, interpolation, coverage or [colour-dependent tie](../../../shaders/tier1/tier1_list.slang#L14)
records. A [light-only CPU witness](2026-12-14-c12-edit-reuse.md#L31)
also requires keeping coincident contenders until after shading.

**Reasoned cost check.** On the mini's measured 4K movers, 1,428,617,547
accepted raw links over 16 pictures at [32 bytes/link](../../../shaders/view3d/raster.slang#L29)
average 2.86 GB/picture. At a hypothetical 100 GB/s effective traffic
rate, one extra write and read of that volume cost 57.1 ms; even six
reads amortizing one write cost 33.3 ms/edit before recomputation.
This is a scale check, not a lower bound: existing writes could be pinned,
a different record could be smaller, and these links are already shaded.
Compression trades traffic for decode and cannot supply missing attributes.
Do not scale the CPU compression ratio by image area.

## One trial, two decisions

**Measured precedent.** In the [paired shutter experiment](2026-12-13-c12-motion-findings.md#L126)
a torus swept a median 21.40% rectangle. With all draws still submitted,
full composition and steps 1–7 restricted, L4 4K GPU time went
91.84 → 69.63 ms (four movers 91.61 → 77.55). That is **within** a
shutter, not an edit result. With full views a finished-frame cache saves
none of the 67.24 ms 3D bucket (71% of the 95.04); even 27.80 is too
generous for composition now. Restricting six middle views alone targets
39.64 ms in the uniform torus model (67.24 × 6/8 × .786), not a forecast.

**Proposed test.** Extend [ViewControl.LargeColour](../../../cpp/render/view3d/tests/pixels.cpp#L1457)
on L4, W-3d movers 317/321, camera and cards fixed, no overlay, eight
steps, pinned arithmetic. Separate validation/readback from timing.

1. Compare today's fresh recycled `Fold::Swept` against **fresh restricted**.
   Keep first/last views whole. For private, single-consumer middle views
   restrict raster, shallow resolve and tail work to a conservative
   intra-shutter sweep S of **all** movers. Use the original viewport
   and a scissor, not a shifted projection. Keep shared, published,
   retained and otherwise observed views whole. Never expose partial Y10
   as complete. Poison outside S and require unchanged film; deliberately
   under-cover a contributing edge by a pixel and require a mismatch.
   Include a moving camera (full fallback) and check actual regional pool
   demand, forced overflow and retry on both backends. Charge
   full clears, remaining vertex work, retries and region setup. Stop
   here if the restriction loses on ordinary local motion.
2. Beat the **faster fresh route**, not K6 or a forced full fold.
   Move the sphere at interior poses only; also test opening-only and
   removal. For each edit take D, one outward tile-rounded rectangle
   enclosing **old and new** [projected bounds](../../../cpp/render/regions/src/regions.cpp#L10)
   at all eight sampled poses, including support padding. Endpoint-only
   inference missed 5,832 changed pixel-frames in the CPU witness.
   Redraw 0/7 in D and 1–6 in D ∩ S. Rebuild from clear with every draw
   and card in original order, all lanes, depth ties, edge records and
   tails. Fold in order; patch IDs from the true opening even when colour
   holds. Copy unchanged pixels from the immutable donor into a fresh
   complete result. On retry discard tentative output and restart safely.

**Refuse** a stale or unpinnable donor, changed camera, lights, card or
overlay, reordered draws, changed entity mapping, preset, sample schedule
or global state, invalid projection, nonlocal shading/filter influence,
unbounded deformation or broad damage. No in-place edits to shared outputs.

**Price and stop (reasoned).** RGBA32F + uint32 ID = 165,888,000 B
(158.2 MiB) per pin, plus metadata; old and new overlap. Budget a full
copy each for seed and repair: 331.8 MB traffic apiece, 3.32 ms each at
the illustrative rate. At d=.214 the old uniform model leaves 20.34 ms
of regional redraw. Against a fresh six-middle restriction to the same
21.4%, the residual opportunity in **3D** is only the outer two views:
67.24 × 2/8 × .786 = 13.21 ms, or 6.58 ms after both copies on edit one,
before fixed costs or any extra composition saving. Measure actual net as fresh minus
(repair including copies, ordering, proof and retries + extra seed cost
divided by uses). Compare every linear word, RGBA8 byte and opening ID
against independent fresh, including a forced retry. Reject any mismatch.
Rotate paired runs, same output sink and queue depth; report GPU interval,
completion latency and peak charged bytes. Drop the pin if even six local
edits including seed cannot beat the faster fresh sequence beyond noise,
or if it costs admission. Report first-edit break-even separately.

## First cut: raster only, not a partial stored image

**Implementation decision.** N3 grants the composite's declared input
rectangle only for a private recycled product without IDs. Use the
enclosure of the fold's actual tile list, including the overlay; request
whole inputs on the outer steps, broadcast or dense path. This is opt-in
(`ViewReads::ActiveTiles` plus `ViewStorage::Recyclable`). Scissor opaque
draws and both translucent draws; retain full attachment clears, heads,
resolve, slot sizes and dispatch pricing. Outside the scissor there are
no fragments, so no tickets and no edge records. Resolve still writes
defined background. An empty grant skips draws, not initialization.
Any later unwritten exterior would require a different graph contract:
the grant would have to qualify the whole-write requirement for every
reused component, with no future read, keep or carry of undefined words.

**Measured geometry, not GPU speed.** The 3840×2160 trace lowering on
both device classes at the trial poses grants six of eight views. Compare
the box with the tile union before considering a list of scissors:

| Pose | Half-open scissor | Box | Tiles | Exterior Y10 bytes still written |
|---|---|---:|---:|---:|
| 317 | (656,192)–(3208,1712) | 46.77% | 45.78% | 635,811,840 |
| 321 | (408,192)–(3432,1584) | 50.75% | 49.01% | 588,238,848 |

**Arithmetic.** Six exteriors × 24 B (two half4, edge, depth) per
pixel. Versus writing nothing, 6.36/5.88 ms at an illustrative 100 GB/s.
These are logical stores on both backends, not observed memory traffic
or a timing prediction; no separate exterior-clear dispatch is issued.
Keeping the same clears in both arms prices the raster change alone.

## What the scissor leaves in place

**Measured on L4, bd484c570.** [Region jobs](../../../ci/jobs.d/n4-view3d-regions.toml),
3840×2160, eight shutter steps, four spatial samples. Whole and restricted
use the same recycling, fold, trained capacities and pick root. Validation
and colour capture passed and are not time samples. Eight alternating-order
pairs per pose. GPU ms per warm submission, not delivery rate; subtract
within each pair before taking the median and range.

| Camera, frame | Whole | Restricted | Paired saving (range) | Raster area removed | Deep pixels removed / whole |
|---|---:|---:|---:|---:|---:|
| Fixed, 317 | 189.71 | 183.56 | 6.41 (3.88 to 8.78) | 39.92% | 702 / 4,283,540 |
| Fixed, 321 | 183.71 | 175.45 | 8.15 (5.59 to 10.95) | 36.94% | 1,302 / 4,045,541 |
| Moving, 317 | 199.78 | 199.66 | 0.02 (−1.76 to 1.49) | 0% | 0 / 4,286,251 |

All 48 submissions drew 7,948,224 triangles each. Sum granted tickets,
not reserved pages, over all eight views: every deep pixel used tail32,
and the smaller scissors still kept 99.98% and 99.97% of them. This
predicts little change in sorting, **not** the number of links built or
the cost of shallow pixels. Metal comparison pending; leave defaults alone.

**How to read the [breakdown job](../../../ci/jobs.d/n4-view3d-breakdown.toml).**
Use each round's outer (0, 7) and middle (1–6) sums together. Opaque
includes attachment clears and geometry. Clear/init is the full heads
fill plus counter upload. Build includes translucent geometry, shading
and link writes. Shallow visits the full raster even with a grant. Tail
includes argument generation and all reserved indirect pages; tickets
count actual work by class. Report copies counters. Fold uses active
tiles on the fixed camera's middle views, not the scissor rectangle.

Each boundary serializes GPU work. Compare the instrumented submission
with its adjacent uninstrumented control, not a sum of pass medians.
`residual_ns` is the signed difference between instrumented duration
and first-to-last stamp span, including work outside the stamps and
clock disagreement. `closed=0` flags more than 1% of span; do not
assign that difference to a pass. Compare `pixel` (one raster pixel
per view) with `empty` (no draws) within the same round, separately
for opaque and build. This probes draw and geometry cost with minimal
fragment work, not a separable vertex time to add to the frame. Both
are deliberately different pictures and neither is a rendering option.

**Metal:** even a closed span can put a queue delay in the wrong
bucket. [StampGaps](../../../cpp/graph/check/include/palladion/graph/check/dispatch_timing.h#L180)
found about 100 µs at fixed commit positions starting at the 13th.
Treat short stages in the full split as unresolved. Cross-check with
`view_sparse`: one step bracketed in a fresh matched submission, at most
12 commits including an empty bracket (`empty_ns`), for each of the
eight steps and four arms. The remaining steps still run. These single
observations show scale, not stable rates. Do not add them to the full
split or infer a copy cost below the empty-bracket noise.

## Tight active tiles instead of an "empty" mark

**Measured on L4, 09baccf3d.** Medians of four rounds, ms; all 48 instrumented
arms reconcile with their submission. 4K, eight steps, frame 317, serial
tail sort. Outer views are steps 0 and 7.

| Stage | Outer | Middle, whole | Middle, scissored | Middle, no draws |
|---|---:|---:|---:|---:|
| Build | 15.8 | 47.5 | 44.8 | 0.1 |
| Shallow resolve | 5.9 | 18.0 | 16.1 | 8.0 |
| Tails | 21.6 | 66.7 | 66.1 | 0.1 |
| Fold, fixed camera | 7.3 | 6.4 | 6.4 | 5.8 |
| Fold, moving camera | 7.8 | 14.4 | 14.4 | 13.5 |

Geometry is about 1.3 ms of the frame (one-pixel scissor against no
draws). The middle fold costs 0.28–0.29 ns per pixel with either camera:
the moving one folds 49.8M pixels, the fixed one 22.8M.

**Measured geometry.** A CPU rasterization of the prepared matrices at 4K
with four samples reproduced the GPU's counters at step 3 (534,976 deep
pixels against 535,310; 11.37M links in the scissor against 11.39M), so
its answers for other regions can be trusted. It left out the cards.

- 41% of the 8×8 tiles hold no triangle, the same ones at all eight
  steps, moving camera included (38–42% over five orbit frames).
- The draws' axis-aligned rectangles cover every one of them. Their
  boxes' projected silhouettes cover 62%, against 59% exact.
- 99.4% of deep pixels lie on the tiles that moving draws touch. No
  choice of region reduces the tail sort. Building only on those tiles
  rather than their rectangle would drop 4% more links.

**Decision.** An empty tile holds through the shutter, and the fold
already skips tiles that hold. So no GPU mark: `project_spans` follows
each box's silhouette in 8-pixel bands, and `visit_backdrop` lets a
moving camera or card change only what some draw or card covers. No
shader, graph or arithmetic change; a held tile adds the same values in
the same order. Active tiles at frame 317: 45.8% to 21.9% with the fixed
camera, 100% to 63.9% with the moving one. #636's scissor encloses the
tighter set.

**What it relies on.** Background, environment and lights are given once
per shutter in the description. A box that reaches the camera plane, a
kernel or a missing bound falls back to the whole frame. Card bounds come
from the uploaded glyph quads, margins included, so a producer that
widens a quad widens its bound.

**CPU cost.** W-3d at 4K on a shared engineering host: 0.13 ms a frame
fixed, 0.40 ms moving, next to 0.89 ms for the view's preparation. It is
linear in moving draws, about 3 µs each for 900-pixel-tall boxes at eight
poses, so `footprint` allows 64 of them or one per 32,768 pixels (253 at
4K, about 1.2 ms). Past that a moving camera folds the whole frame, at no
cost, and a fixed one bounds the remaining movers by rectangles. The limit
is a count, so a frame always folds the same tiles. Marking also stops
once an eighth of the tiles or less is left.

**Expected, not timed.** Middle fold about −3.4 ms fixed and −5.2 ms
moving, from the rate above; about −3 ms of build through the scissor
with the fixed camera. Time it with the same breakdown job.

## Resolve only what is needed

**Decision.** With N3's relaxed contract (`RecordContext::needed`, branch
`c12/n3-needed-region` at 7358fed46) a granted view may stay unwritten
outside the rectangle its reader declared. The shallow resolve dispatches
that rectangle, per chunk; its origin shares `first_row`'s word. The pass
stays declared and always dispatches, one group where a chunk needs
nothing. The strided entry for small group limits narrows rows only.

**A stale `edge` never becomes an address.** `edge` indexes the view's
store, so a fold that read outside its declaration would follow whatever
the memory held. The fold takes the store's record count from the
recorded slot and treats any index past it as no edge: one unsigned
compare in place of the test for zero. Shutter steps and view transform
moved into one word to make room for the count.

**Checked on validated software Vulkan.** Colour and IDs match the whole
fold. The same holds in a scratch merge with 7358fed46 with every granted
view filled first (`lifetime_fill` 1 and 2). A resolve one group too
narrow fails there on its missing sort tickets, before colour is compared,
so this did not show the fill itself catching a fault. A fixture that leaves indices one past the store,
2^31 − 1 and 2^32 − 1 on every even pixel matches the clean picture, and
fails without the compare. #636's poisoned exterior no longer reaches
outside the grant, since the resolve that wrote it does not go there; its
one-column undercoverage case still does.

**Expected, not timed.** 0.16 ns a pixel left out, from the floor of a
view without draws: about 5.7 ms of the fixed-camera W-3d frame at 4K and
eight steps, 1.4 ms moving. Nothing at one step, where no view is granted.

# Exact transparency after restricting the shutter

**Recommendation (reasoned): test the 9–32-link resolver first on L4.**
Keep the common 0–8 path and the builder unchanged. On Apple the larger
opportunity is to restore a tile-local producer, not tune that compute path.
Both proposals keep exact transparency. No new run or native speed claim.

## What is paid

**Read, main `72d4d784f`.** [view.cpp](../../../cpp/render/view3d/src/view.cpp#L139)
registers a per-pixel A-buffer on **both** classes, not the old Metal tile
path. After 4× opaque raster, head/count clear and pool initialization:

* [Build](../../../shaders/view3d/bind.py#L61) rasterizes meshes and cards.
  After face culling, test the four coverage bits
  against opaque depth and draw order **before** shading. Vulkan is pixel
  rate; Metal gates to first covered sample. Shade once per surviving
  fragment, not per lane; drop all-zero stored cards. Bump eight words,
  exchange head, count raw links (granted or requested variant). One node
  = next, centre depth, two slopes, draw/subkey, two packed half-colour
  words and mask. Opaque-hidden samples already lose; duplicate keys and
  layers behind a nearer translucent stack are still shaded. Do not cull
  by alpha alone: zero stored alpha can carry radiance, and colour breaks ties.
* [Shallow](../../../shaders/view3d/shallow.slang) uses 32 threads for
  eight pixels. Four lanes follow one chain, sort covered links in registers
  and combine through group memory. Longer lists get placeholders and a
  ticket; args → indirect [tail](../../../shaders/view3d/tail.slang)
  pages for ≤32/128/512/4096 raw links. Beyond that the attempt fails,
  never truncates silently. One group per ticket gathers links once, caches
  sample depths, sorts a power-of-two permutation **four times serially**
  and folds covered winners. The largest class borrows dead head storage.
  Resolve writes Y10, optional sample-zero entity, and a 64 B sample record
  only on disagreement. Raster→compute, queue→args→indirect and report-copy
  dependencies remain; a judged pool miss costs replay. Recycling saves
  capacity, not list traffic.
* Compared to [K6.f a2](2026-12-10-archrev-ground/g4-perf-evidence.md#L577),
  per-pixel nodes, early opaque mask, packed halves and fused sample combine
  are unchanged. Main removes repeated walks to find the next eight
  layers, not the lists. It adds counts, ticketing and barriers. It selects
  dynamic `fsBuild`/`fsBuildGated`, not the old mesh light-count variants.
  The coefficients at view.cpp:171 are
  provisional, not a new benchmark.

**Measured, separate populations.** No comparable new 4K pass timing found.
Old L4 4K ×8 build/resolve 28.42/34.00 ms of 99.87. New
[mini mover counts](../../../perf/c11/resolution.md#L14), 195–210,
128 accepted 4K views: 1,428,617,547 nodes, 14,604,403 edges,
53,094,811 tail32 tickets, 148 larger. That's 1.35 nodes/pixel-view,
not layers/sample; 5.00% of pixels account for **at least 33.4%** of nodes.
Even positions 317–328 had 47,794,595 tail32 tickets in 96 views.
Neither distribution establishes L4 timings.

**Arithmetic, not predictions.** Assume whole first/last and six restricted
views as proposed at `7197bb120`. Use the [paired old RHI four-mover run](2026-12-13-c12-motion-findings.md#L126)
for sensitivity: restricting **seven** views to 30.81% left L4 4K build
28.71 → 24.34 ms and resolve 34.08 → 24.90. Taking 6/7 of each saving
leaves **24.96 ms build, 26.21 resolve**. These are gross budgets in that
model, not new rates. A later run saw 62.67 ms full resolve with the
same shader. Don't combine runs or assume camera fallback gets the saving.

Uniform work at the [later scissor](2026-12-13-c12-motion-findings.md#L166)
gives q=(2+6×.3309)/8=.4982, just **14.16/16.94 ms** on K6.f. This
ignores fixed draws and concentrated overlap; get regional histograms
before sizing. Applying q to the mini counts for scale only:
44.5 M nodes/frame, 1.42 GB writes and another 1.42 GB at one read/node,
before atomics, opaque reads, sort revisits or outputs. Four lane loads
may coalesce; these are logical bytes, not DRAM. Full head/count clear
alone is 66.4 MB/view if not restricted.

## Ranked alternatives (reasoned; limits overlap, never add them)

1. **NVIDIA, largest ceiling: direct first slot plus sparse spill.** Give
   each active pixel an implicit first record; a unique ordinal from the
   per-pixel atomic count elects its writer without a spin. Spill every
   later record to guarded lists. Read the first directly, bypass the
   general sort for singleton pixels. Include that arbitrary first record
   in *every* multi-link sort, regardless of arrival order. Targets parts
   of both buckets (<51.18 ms); saves one pool claim and head exchange
   per nonempty pixel, ≤31.3 M each at q (at least eight extra nodes/ticket).
   Use requested counts including refused spills, saturating at 4097.
   A packed 28 B slot costs 232 MB/full view even when empty; needs
   87.5% occupancy to break even on node storage. No shading saved.
2. **NVIDIA, first experiment: parallel tail32.** Targets only the
   unknown tail32 share of 26.21 ms. At q about 1.65 M tickets/frame.
   9–16 links cost 320 compare pairs and 40 sort stages per ticket across
   four lanes; 17–32 cost 960 and 60. Cache keys/packed colours/masks as
   well as depths once; sort four independent permutations concurrently.
   Same comparisons, 10/15 synchronized stages instead of 40/60. Avoid
   repeated global colour/key lookups in [tailCompare](../../../shaders/view3d/tail_order.slang#L44).
   Cost: shared storage 768 → 1536 B/group (replace node pointer with
   four payload words, add three permutations), plus register pressure.
3. **NVIDIA or portable Apple fallback: specialize mesh lighting** for
   0/1/2 lights, dynamic otherwise. Targets only part of build (<24.96 ms
   in the L4 model); check contraction, tie colours and pipeline cost.
   Don't prioritize peeling or interlock: both lost in the old
   [L4 comparison](2026-12-10-archrev-ground/g4-perf-evidence.md#L381).
   Its old resolve was memory-bound (sort 0.26 of 1.40 ms at 1080p);
   that's a reason to remove loads, not evidence about today's tail.

**Apple ranking:** (1) one render encoder with opaque fetch, one local
fragment per sample and exact spill, tile resolve to the same Y10; (2)
parallel tail32 on the portable path; (3) light specialization. The
[old Metal implementation](../../../cpp/render/tier1/src/tile_mtl.mm#L8)
is evidence for (1), not a drop-in: need N2 imageblock/raster-order/tile
support under the native-pass rule, guarded spill and the raw pixel-link
limit even when different samples see different subsets.
K6.f mini **1080p** ×8 A-buffer build+resolve 100.56 ms versus tile
55.05 + depth .60 including opaque; whole frame 117.83 → 70.35.
Uniform q scales that historical frame gap to 23.65 ms, not a 4K forecast.
At that scale (2) touches part of 19.47 ms resolve; (3) has a
[9.1 ms precedent](2026-12-05-p1-c1-k6-report.md#L627) before restriction
(4.53 ms at q). No direct-slot DRAM allocation where tile storage works.

## Smallest falsifier (proposed)

Extend [ViewControl.LargeColour](../../../cpp/render/view3d/tests/pixels.cpp#L1457)
at 317/321, both arms on the same restricted views, pinned arithmetic,
recycling, count policy and capacities. A current; B change **only**
`TAIL_LIMIT==32`: same bounded gather, 32 threads, four shared index arrays,
flatten (sample, pair) over the group, one barrier per stage. Fold each
permutation in its own owner; synchronize before reusing index storage.
Keep overflow, placeholder and retry rules. Add 8/9/16/17/32/33, shuffled
submission with stable keys, same-key unequal colours, crossing depth, partial
masks, forced pool miss and moving-camera fallback. Require zero differences
in Y10 and dereferenced samples (not allocator offsets), depth, IDs,
linear bits and RGBA8. Preserve descending z/key/ba/rg, dedup against the
last **covered** z/key only, and ordered front-to-back arithmetic.
Opening sample zero picks the first positive stored alpha, else opaque
then background. For the larger alternatives change only B to direct
slot/spill on L4 or tile/spill on Apple; match memory budgets, not pool
layouts, and force an overflow and a >4096-link refusal separately.

Stop on any mismatch, lost guard or admission regression. Only with later
authorization, rotate matched warm A/B runs without validation/readback
in timing; charge args, tails, retries and full frame. Drop B if the paired
frame gain does not exceed repeat spread on the restricted workload, even
if the isolated sort wins.

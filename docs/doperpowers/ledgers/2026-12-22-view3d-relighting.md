# Light-only edits: redraw the view

**Verdict (reasoned): no GPU visibility-cache trial, including for a
one-step intensity preview.** Reuse resident meshes and card outlines.
One steady camera and stationary geometry need only one fresh view for
a new static light, even when the overlay has eight steps. For eight
different poses, use the faster fresh route, including restricted middle
views when available. This is direct lighting without cast shadows.

## What a replay would have to store

**Read in code, `c62f2e87b`.** [View recording](../../../cpp/render/view3d/src/view.cpp)
uses the A-buffer on both classes. The [opaque pass](../../../shaders/tier1/tier1_opaque.slang)
has already rounded the lit colour to halves; its draw and depth do not
recover the interpolated normal or view vector. The
[mesh](../../../shaders/tier1/tier1_build.slang) and
[card](../../../shaders/tier1/tier1_card_build.slang) builders mask four
samples against opaque depth and shade once per surviving fragment. The
32-byte node stores the mask, link, depth plane, key and two packed colour
words. It is not a visibility buffer. In particular:

* A lit card with **positive** paint coverage can round to all zero and
  be dropped. New radiance can bring it back even if its stored alpha
  stays zero. Exactly zero coverage cannot do that. Capture before the
  drop and reapply it after shading. Preserve the *unrounded* factor.
* [Ordering](../../../shaders/tier1/tier1_list.slang) is descending depth,
  key, then packed BA and RG. Keep *all* equal-depth, equal-key contenders
  until relighting; a different one can win. Storing only the previous
  frontmost layer or the already combined Y10 misses that case.

**Reasoned design.** With a matching camera, sample layout, shutter
poses, materials, geometry, transforms, culling, card policy and arithmetic,
pin per-lane opaque winners and the raw gated fragments. Keep the actual
oriented normal and view used by [sceneRadiance](../../../shaders/tier1/tier1_geometry.slang),
not a position reconstructed at a sample corner. Orthographic view is
uniform. Retain display-referred payloads unchanged. Replace opaque and
transparent raster, head clear, allocation and linked-list discovery with
a traversal of that immutable store. Re-shade, round, reselect ties, and
run the four ordered folds, Y10 disagreement/edge allocation, opening
picks, and film again. Presorting per-lane depth/key groups is possible
with another index, not credited here. Neither tail queues nor edge
addresses are stable under a change in surviving nodes. A miss, incomplete
attempt or lack of pin budget must use fresh rendering.

## Cost ceiling, not a prediction

**Measured elsewhere.** Use the same [K6.f a2 readout](2026-12-10-archrev-ground/g4-perf-evidence.md#L577)
as the transparency and edit studies (source pins `c41c3b86e` and
`7197bb120`). There is no corresponding new 4K pass split. These are
earlier A-buffer GPU milliseconds for eight steps:

| Device | Opaque + list build | Resolve still owed | Frame |
|---|---:|---:|---:|
| L4, 4K | 4.82 + 28.42 | 34.00 | 99.87 |
| mini, 1080p | 2.33 + 61.47 | 39.09 | 117.83 |

**Reasoned.** Discovery alone saves **less than 33.24 ms and 63.80 ms**
respectively: those buckets include the shading replay still does. Do
not multiply the mini row by four. The separate [4K light ramp](2026-12-13-c12-motion-findings.md#L88)
recorded 70.42 ms L4 and 149.31 ms mini for *all* eight Step3D calls
including resolve (Metal tile path). These are looser ceilings, not
additive. Its light varied within the shutter, unlike today's one light
set per description. Only 2.83% of occupied pairs matched in colour
despite matching visibility. A [CPU control](2026-12-14-c12-edit-reuse.md#L31)
also flipped a tie by reversing the light.

**Storage model, decimal GB.** 3840×2160×8 = 66,355,200 pixel-views.
Use the [mini's measured 195–210 mean](../../../perf/c11/resolution.md#L14)
of 1,428,617,547 / 16 raw links per frame for scale, not a device
capacity bound. A simple fixed-stride layout is:

* 8.49 GB: dense four opaque slots per pixel, 32 B each (two float3s,
  draw and depth; reuse the payload for unlit colour).
* 0.53 GB: one 32-bit head and one count per pixel-view.
* 5.00 GB: 56 B per link (24 B topology/depth/key/mask, two float3s
  and two words for card coverage/flags or an unchanged packed colour).

**14.02 GB** before extra dropped contenders, slack, edits in flight,
outputs and scratch. One scan alone is 14.02 GB; fitting it in the gross
L4 discovery budget would take 422 GB/s before shading. That is a traffic
scale, not incremental DRAM: some old list traffic disappears, and
a sparse layout need not read dense empty slots. A six-middle restriction
to 33.09% of the screen would halve the dense part; do not assume links
scale the same way.

**Single-step preview (reasoned).** For one fixed directional light keep
float RGB BRDF and cosine separately, in the original multiply order,
in place of the normal and view. At the same mean link density, 24 B per
opaque slot and 48 B per link plus the directory cost **1.40 GB** for one
4K pose. Even erasing both opaque and build entirely saves at most
**4.48 ms** on the L4's measured 4K single-step redraw. A direction change
invalidates the factors. That trade does not justify a preview pin.

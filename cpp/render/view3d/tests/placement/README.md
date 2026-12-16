# One mesh lighting call at the mean of geometric coverage

**Follow-up:** [Adaptive storage and an independent area integral](adaptive.md)
show why matching the lane control below does not imply correct physical brightness.

**Keep the centroid as a quality candidate, not a blanket replacement.**
This fixes large extrapolation errors in the ordinary W3d frame even
after actual half and output rounding. It also creates a highlight where
neither covered sample sees one on the foil. Cache and retry can agree
exactly while making the same estimation error.

Private software Vulkan experiment on **b891c133a**. [Source and
checks](cases.h), [bindings](../../../../../shaders/view3d/placement/generate.py),
[transport](../../../../../shaders/view3d/placement/probe.slang),
[validation excerpts](validated.txt) at **4bb11d165**. No Tier 1,
shipping producer, preset, or default build changes. No Metal or
hardware execution. No performance inference from battery durations.

## Quantized comparisons

Whole 320×180 frame, 4 standard samples × 8 shutter steps, f17 W3d
meshes, no cards or screen overlays. Source uses the original camera
orbit and materials. Stress locks the camera at opening (four movers)
**and** changes all roughnesses to .10. Compare within rows, not
between them. RGB RMS and peak absolute channel error in delivered
8-bit sRGB integers against lighting each lane. Linear RMS is after
the view transform, before sRGB encoding.

| Case | Original RMS / peak | Raw RMS / peak | Linear RMS original → raw | Pixels >1 code original → raw |
| --- | ---: | ---: | ---: | ---: |
| Source | .189877 / 13 | .022179 / 1 | .00050035 → .00000637 | 240 → 0 |
| Stress | 1.11162 / 92 | .043368 / 6 | .005571 → .000303 | 368 → 12 |

By each pixel's worst RGB component, 2,085 improved and 13 regressed
on Source; 1,666 improved and 5 regressed on Stress. Largest regression
one code on both. This isolates lighting placement at fixed sampling,
not temporal or spatial convergence. Equal-depth colour arbitration
remains active. Opening IDs, logical link counts and tail counts agree.

**Foil counterexample.** An orthographic half-pixel strip covers x=.125
and .375. Interpolated normals point straight towards the light at .25;
the two samples miss that narrow lobe. An opaque edge hides one sample
every other step. Forty pixels get worse. Red at (160,122) is **0 original,
108 raw, 98 post-occlusion, 0 per-lane**. At illuminance 1 both centroids
rounded to 142 (original 1, per-lane 2); .03 exposes their difference.
This is a synthetic failure, not a W3d occurrence. If narrow highlights
matter, test integrating the lobe over lanes before relying on the mean;
a single retained colour still cannot follow arbitrary partial exposure.

## What was executed

- Mode 0 uses the pin's unmodified centre shader modules. Ordinary
  varyings need not be centred on all devices. The test executable
  generates a private copy of the producer and the pixel harness, moves
  counter initialization before opaque raster and adds 16 diagnostic
  words to the report. It does not instrument the original modules.
- Mode 2 transports normal/w, world/w and 1/w, which are affine in screen
  coordinates. Compute all derivatives before divergent returns. Solve
  the 2×2 system from the measured clip-space helper differences. Change
  only normal and world passed to lighting. Fall back to original inputs
  on bad determinant, extreme displacement or invalid reconstruction.
  The target is the arithmetic mean of positions in **coverage & 15**,
  not a driver's centroid qualifier. One colour and the original link
  footprint. Store survivors for fresh/moving transparency; store raw
  coverage for retained links, then retest them against each view.
  Card shaders stay unchanged. Mode 3 uses survivors for fresh
  translucent lighting only, as a negative control.
- Mode 1, mesh-only lane reference: replay each opaque triangle four
  times in order, writing colour and depth only for the selected bit via
  output coverage. For transparency use one logical link plus a second
  guarded 32-byte slot for four packed colours. The slot index lives
  above the low four mask bits. Both shallow and tail paths fetch the
  selected pair before ordering. No disjoint links. The original lighting,
  half packing, stack, composite, AgX and output rounding are used.
  Flat removes direct lights and checks exact original/raw/lane equality
  with the same geometry and nontrivial visibility.
- Mode 1 uses unit helper steps from pixel centre; mode 4 repeats the
  lane reference with the solved transform. Both share raster interpolation
  and derivatives, not an independent ray oracle. Source had 6 translucent
  groups with recovered evaluation position >.01 px from centre in either
  axis and 24 with a helper component >.01 from the unit grid. Could
  include floating-point conditioning. Solving instead changed 2,393
  display-linear words but **zero** output bytes. Stress: 1,821 words,
  two bytes by one code. No transport fallbacks in these comparisons.

## Work and schedules

Source: 347,721 opaque + 1,387,136 translucent mesh shade sites versus
962,883 + 1,432,649 lane calls. Just 45,513 extra lane calls on the
translucent side: most links already cover one sample. The opaque side
accounts for most of the difference. Actual source and raw: 7,947,552
submitted triangles, 1,387,136 nodes, 66,056 tail tickets. Lane reference:
8,214,144 triangles and twice the physical slots. Counters measure logical
work in instrumented draws, **not** helper invocations, SIMD utilization,
early-Z savings, register pressure or instruction latency. The added
atomics can themselves change scheduling. Centroid transport isn't free.

Retry uses Movers **with cards** and original materials. Stored fresh vs
recycled shared: 7,948,224 → 3,365,044 triangles, 1,386,681 → 703,678
translucent mesh shades, 1,393,721 → 600,383 + 104,183 retained links
(including cards). Tail tickets **rose** 67,754 → 69,997. Forcing capture
to one slot required 104,183 on replay; forcing fresh step 3 to one
slot required 174,221 and replayed five steps. All four results match
bitwise across display-linear words, encoded bytes and opening picks.
Using post-occlusion lighting instead changed 41 linear words and one
byte. The 4,097-hidden-layer refusal also falls back exactly, including
in Foil where substituting the wrong estimator would be conspicuous.

In the excerpts, two blocks of eight counters refer to opaque and
transparent mesh draws. Raw: groups shaded, total stored mask population
(opaque: geometric, before depth), partial input masks, masks differing
from storage, off-centre, off-unit, fallback, fully rejected translucent
groups. Lane: replay hits in word 0, transparent groups and calls in 8
and 9, same placement diagnostics. Centre counters are absent (zeros).
Retry totals include condemned submissions. The all-ones demand is a
walk-limit refusal, not an allocation request.

## Reproduction

Only on an assigned Linux CPU executor with installed lavapipe and the
shared battery free. From the checkout root, serially:

```sh
for stage in configure build Flat Source Stress Retry Foil; do
  bash cpp/render/view3d/tests/placement/run.sh "$stage" || exit 1
done
```

Private build under runtime-580aaa8a. One compiler, nice 18, one
lavapipe worker requested, 50 GiB launch headroom, launch load <48,
tools/env guards and the regular testkit battery lock. Five separate
filtered processes, each requiring a unique validated lavapipe pass.
The harness refuses other executors. A hardware evaluation would need
a separate booking, backend-specific binding and an uninstrumented
cost control; do not point this job at a native device.

# Continuous shutter grouping: keep the light with the exposed pixels

**The local partition is the alternative worth keeping for comparison.
It is not a drop-in replacement for I4.** It removes the large response
to a tiny edit, preserves exact pooling with stationary ink and protects
strong changes in visibility. It also changes gradual fades, and can
cost more storage **and** more views than either hard runs or a per-step
view. I would not make the change on this evidence.

[Standalone CPU study](main.cpp), [measurements](results.txt) at
fc2a4dc15. This models the [existing rule](../../../../../../shaders/frame/composite_common.slang)
and alternatives. Test Reinhard W4, sRGB composite, unrounded 8-bit code
units unless noted. No edits to the colour contract, native tests, claims
of actual occurrence or estimates of GPU time. The actual half-packing
witness and stock survey belong to the separate study 395378acd,
`docs/doperpowers/ledgers/2026-12-17-c12-overlay-boundary.md`.

## What must give

Take that witness **after packing**. Two equal-length exposures become
four copies each in U8. Overlay alpha and all four point alphas are
9/16; premultiplied encoded red is 0x2800 (1/32) then either identical
or 0x2801 (+2⁻¹⁵). Green and blue stay zero. Pre-exposed scene radiance
is 0 then 12, equal on all lanes. Stock green is 111.56250 codes when
joined and 80.05932 when split. Every arbitrarily small nonzero change
of red has the split answer in the continuous analogue of that rule.
A continuous operator matching the static answer therefore **cannot**
also match all nonconstant runs. No numerical tolerance fixes that
specification conflict.

[Inputs and reference](model.h). Each step first uses the actual
point-label conditioning q, including uniform fallback, to form
X = (O.rgb, W, S.rgb). No candidate revises these seven numbers by
looking at a different time's point labels. For an overlay h with
premultiplied encoded colour o and transmission v = 1−a, write
M(h,B) = decode(o + v encode(B)), with the zero/one identities.
Pooled backdrop B uses the normalized O and W and the view of sum S
divided by sum W (skipped at zero W). Colour is accumulated in
display-linear units before encoding. Stock weights every member of
one identical run equally. Per-step always closes immediately.

## Local, symmetric alternative

[Streaming stack and independent sweep](partition.h). For adjacent
overlay records take d as the largest absolute change over all eight
components. Define u = min(16d,1), p = u²(3−2u). The width 1/16 is a
**trial policy choice**, not a half-equality test, perceptual threshold
or proposed default. Every nonzero small change has a nonzero effect
on the partition weights in real arithmetic.

1. For a single common threshold r uniform on [0,1], cut at every
   boundary with p > r. For each resulting segment pool ΣvX / Σv;
   if all v vanish there is no backdrop contribution. For each pose
   in the segment, evaluate its **own** M(h,B) with that pooled view.
   Average with equal shutter weights. Hidden light has zero weight,
   including when partially pooling a segment.
2. Integrate over r **exactly**, without random decisions, frame history
   or Monte Carlo noise. A segment exists from its largest internal p
   up to the smaller of its two outside p values (end sentinels 1).
   Its contribution is weighted by this nonnegative interval length.
   Keep pending blocks in decreasing boundary-strength order. When
   the incoming boundary reaches or exceeds a stored one, close the
   affected interval and merge the adjacent blocks. At equal strengths
   the intervening lifetime is zero. A strength-one boundary flushes
   everything. This is an online form of the [earlier threshold idea](../exposure/README.md)
   with a different response, conditional mass, support and retention.
3. Static h gives exactly the pooled exposure in real arithmetic; absent
   overlay gives TM(mean L) for a bare scene. If every boundary is zero
   or saturated, recover the stock runs. In particular, binary point
   switches separate runs even at constant area. Changing only a
   covered pose's radiance cannot change the answer. Constant X gives
   exactly the mean of the individual encoded composites after decoding.
   For small changes, phase coupling is deliberately partial, not an
   exact preservation of all per-step phase differences.

**Continuity scope.** Couple two evaluations with the same r. The
measure on which partitions differ is at most Σ|Δp|. Elsewhere the
weights and composites are continuous where q is defined continuously;
if an entire segment tends to fully opaque, the bounded backdrop's
influence vanishes. In the red-only seam, every unchanged partition
has identical green. Thus the change in normalized linear green is
bounded by Σ|Δp| for bounded SDR, even with an extreme light change.
From a zero boundary to d = 2⁻¹⁵ the single-boundary bound is <7.16e−7.
The local result is **111.5624813**, not 80.05932. Across 8,192 near
streams the maximum green response to a one-position +2⁻¹⁵ red edit
was .02776 code. This is not a universal code bound.

No claim of continuity through a discrete point hit, the all-covered
q singularity, input quantization, the tiny rounded sRGB piecewise
junctions or final byte rounding. In particular when a < 1, all b = 1
and unequal lanes, arbitrarily small openings of **different** single
lanes select different limits. Matching that static rule already
precludes joint continuity there. The policy is for fixed U8: densifying
samples of a smooth ramp shrinks adjacent changes, and without a
new scaling rule it tends towards more pooling.

## Correlation, motion and losing controls

[Analytic paths](cases.h) and [comparisons](compare.h). One pixel, 96
frames of eight left times f+j/8. A moving foreground in the scene
partly hides a bright wall (12 vs low radiance over a display plate).
An independent sawtooth drives the Screen edge or fading veil. Exact
edge area and four standard x abscissae; the text proxy is a stationary
half-pixel opaque stroke. The target is the same finite exposure and
the same q in each arm, not dense spatial truth. Differences from stock
are policy differences, not errors against an agreed alternative.

- Under no overlay and static text, local matched stock throughout,
  one view each. Per-step used eight and differed by up to 21.69 and
  13.99 codes respectively. In a separate control a half-area mask
  exchanges which two points are exposed over fixed bright/dark halves;
  local, stock and per-step agree. A fully covered bright pulse leaves
  zero exposed light.
- For half-alpha ink changing black↔white in phase or out of phase
  with the light, stock and local give 187.516 vs 127.500, preserving
  .28596 display-linear phase contrast. With a 7/8 dark veil only over
  the bright half, both give 20.361. A single opaque interruption amid
  varying light gives 240.441, versus per-step 187.516.
- On continuous motion stock splits every sampled pose, so equals
  per-step. Local differs by RMS/peak/adjacent signed-error RMS
  **3.196/7.463/3.525** codes on the moving edge and
  **4.049/10.199/4.062** on the fade. The counts are 1,109 and 1,111
  views versus 768 stock, and 1,976 and 2,252 composites. This is the
  real trade against fixing the seam. A different blend width changes
  the trade. The trials do not select one for the product.

[Other candidates](resolve.h) explain why not just share a view:
a global blend of one visibility-weighted view and independent views
using max(d)² loses 59.16 codes on the 7/8 pulse and 52.92 on the
interruption. The local diffusion control solves a quadratic on the
temporal chain, data weights v and adjacent conductance
min(v₁,v₂)((1−d)/d)², identical visible poses locked and opaque links
cut. Stable forward elimination plus back substitution conserves
ΣvX (worst 1.06e−13 in [8,192 trials](audit.h)), but phase contrast
drops to .03958. Seven stored prefixes of eight floats cost 224 B
per pixel before overlay access.

A one-block directional approximation emits a fraction p of the live
mass and carries the rest through the boundary. It does **not** equal
the threshold integral. At light 64,512 followed by darkness and a
red change 2⁻¹⁵ below the end of the transition band, it gives green
82.53 vs 80.06 in reverse; across near streams reversal changed up
to 36.99 codes. Reject it. The exact stack matched independent
threshold enumeration within 3.34e−16 and reversal within 2.78e−16
linear on those trials.

## U8 retention, including a stream without prior overlay access

Two distinct interfaces matter:

- In the frozen [frame implementation](../../../../frame/src/frame.cpp#L521)
  the overlay buffer for all steps is bound. Dynamic Y5 at eight poses
  is 128 B/pixel already resident. Stock general uses 48 B/pixel of
  running state. The local stack can reread Y5 and stores 16 B for
  accumulated RGB and starts, plus 32 B per live block. This gives
  48 B on a held run, 80 B at the soft seam, 112 B peak on both
  moving tracks, 240 B worst. `stateRW` models writes and reads of
  live blocks at the seven boundaries **with lookahead**, excluding
  Y5 reads and addressing. The global and directional controls can
  use 48 B but must also access Y5 again.
- The separate C12 N4 stream at 395378acd,
  `shaders/regions/compose.slang`, uses 64 B general including previous
  Y5, or 32 B for a known single run. Do not assume past or future Y5
  there. A naive stack with seven prior full records takes 352 B.
  [Serialization test](retained.h): 16 B closed RGB + two bitmasks,
  8 B latest point alphas, 8 B per consecutive distinct overlay since
  the last full cut (PM RGB and a), 32 B per live block (seven float
  sums plus two half inputs supplying the boundary strength). Rebuild
  visible mass from the retained alphas. Past b values have already
  selected q and the links, so no need to keep the others. Align to
  16 B: **64 B with no partial cut, 112 B after one partial cut,
  304 B worst** (seven descending partial cuts already live by step
  seven). Known-static pooling can still use the ordinary single run.

Across seven writes and reads the second model is 896–2,624 B/pixel
of logical state traffic, 1,117.63 on the synthetic 4,096-stream mix.
Closed output and mask bits matched an uncompressed carrier after
every round trip. Float sums and closed accumulator with double
reference transforms differed from the independent all-double sweep
by at most .0000105 unrounded code on these inputs. Not a native
float parity claim. The trial stresses duplicate records, changes
in alpha, colour and point labels, partial links and hard cuts.

The 304 B peak means 2,521,497,600 B at 3840×2160 if reserved densely,
versus 530,841,600 B at 64 B. No claim that sparse storage, indexing,
allocation, limits or device occupancy have been solved. A binary tree
over eight leaves has at most 15 views (measured with 43 composites
on the descending case); a seam needs three views instead of two
stock; per-step needs at most eight with only a running RGB sum,
but changes bare-scene motion. No wall-clock ranking follows.

## Replay and output key

From an admitted Linux CPU checkout:
`bash cpp/render/view3d/tests/placement/exposure_flow/run.sh build`,
then the same with `check`, `suite`, `local`, `storage` separately.
The first four columns in the initial cases are stock, per-step,
diffusion and global mix, each green code / views / composites.
`track=0,1,6,5` denotes clear, text, fade and edge. The seam uses
the given half inputs, not a fresh run of the Hybrid64 builder.
No production files, shaders, keys, defaults or I4 text changed.

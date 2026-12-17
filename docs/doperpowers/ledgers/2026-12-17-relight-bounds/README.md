# Does a frozen relight have to walk every layer?

Private terminal-image experiment, **not** a cache of samples or permission
to change their keys. Fixed camera and pose sequence per capture, one
directional light with fixed direction, fixed material and environment,
all mesh layers scene-referred, no cards or overlays. Only the light's
nonnegative RGB energy changes. A rounded RGB8 result cannot substitute
for an intermediate a later pass will read. Direction, animation,
geometry, material, exposure or view changes have no reuse claim here.

## What is compared

The input to both arms is one captured list of visible pixel-rate fragments,
with four ordered sample streams per shutter pose, including all same-key
contenders. W3d meshes and motion from the [shot study](../2026-12-17-shot-ggx/README.md),
not the hardware's hit list. Identical GGX and visibility inputs in both
arms. A fragment records a float32 base per material, float32 RGB BRDF
and cosine, and the draw's opacity. Here the BRDF is recovered from
double-precision diagnostic shading before storing those factors. A
comparison to fresh *rasterization* or native shader arithmetic is not
implied. The strong warm baseline already avoids all intersections,
sorting and BRDF evaluations.

In [bounds.cpp](bounds.cpp), exact replay evaluates (BRDF × energy) ×
cosine, adds base, premultiplies, rounds to half using Tier 1's pinned
CPU encoder, and reselects the largest (BA,RG) packed contender per
depth/draw class on each lane. Composite in float32 front-to-back
with the rounded alphas. Round scene sum, scene weight and background
to half per lane, average four lanes in order and sum the poses in
float32. No overlay: reduce the whole exposure as one class before
the view. Use the shot study's double diagnostic AgX and round final
sRGB via floor(code+.5). No assumption of monotonicity of the entire
view, no approximation to the packed replay accepted on faith.

## Enclosure

On capture, compute the ordinary result too. Keep its aggregate background
and weight (light-independent). For each untied layer with pre-layer
transmittance T from the same float32 alpha recurrence, accumulate
T × alpha × base and T × alpha × BRDF × cosine, using the **unrounded**
draw alpha for premultiplication. Average over lanes and poses. Store
these two RGB vectors in float32; the replay predictor is their affine
combination X with the new light, evaluated in double. Throw out the
shortcut on ties, nonpositive extrapolated depth, more than 64 layers,
zero weight, or a per-hit upper estimate above 900 at energy 16.
The latter keeps even 64 summed terms away from half saturation.

For the nonnegative model use componentwise radius .001 X + .0000021.
Two half conversions on a path each have relative error ≤2⁻¹¹ plus
absolute ≤2⁻²⁵ for subnormals. Less than 100 sequential float32 roundings
per path (lighting, multiplication by the common T, up to 64 adds,
four lanes, eight poses and coefficient storage) add <.000006 relative
error. Positive sums bound these by the largest path multiplier:
(1+2⁻¹¹)²(1+2⁻²⁴)¹⁰⁰−1 < .001. The absolute allowance covers 64
first-round errors and one final half error per lane plus propagation.
The camera and lighting factor capture is common, not bounded by this.

[range.h](range.h) propagates the box by sign-aware matrix products,
log-range clamps, interpolated contrast endpoints **and all intervening
knots** (the toe is not monotone), inverse outset, exponent, inverse
primaries, background composition and encoding. There is small padding
for the double diagnostic; this is not a directed-rounding proof about
device math. The probe checks every scene and display enclosure against
full replay. Accept only if both ends round to the same RGB word;
otherwise use the complete ordered replay. A disabled-bound comparison
reports wrong pixels from just rounding the affine prediction.

## First pass

[Independent boxes](bounds.txt) at `0b8072107`: build then `bounds`
with this ledger's run.sh from checkout root on the assigned guest.
Full f51 320×180 single pose and U8, then the 192×144 portion of f17
at 1920×1080 starting (768,336), eight poses. Energy 0 = shot
(3,2.91,2.76), 1 = same colour at intensity 7.25, 2 = (.18,.21,.27),
3 = (12,.7,.125), 4 = off. Energy 0 is also the cold state, **not**
a saved replay in a real edit. Background-only pixels are outside
the pass counts. Synthetic tie changed winner and was refused; depth
65 refused. No coincident same-key ties in these real hit lists.

At f51 U8 the unchecked warm lamp-colour edit (3) changed 432 RGB8
pixels even with an unrounded peak deviation of only .033 code.
The interval certified 16,555 pixels, avoided 976,298 of 1,847,184
factor evaluations and 1,298,947 of 2,514,782 layer visits. 17,719
boundary cases and one rejected projection still need full replay.
That workload pays two endpoints of each transfer function on almost
every nonempty pixel, including the pixels that then evaluate the
ordinary transform again. Worse, rejecting scattered pixels might
save almost no work in a lockstep implementation.

## Preserve correlations

The same scene uncertainty enters all three colour channels after
the first matrix. Turning each result into an independent interval
prevents their cancellation on the way back. [correlated.h](correlated.h)
instead carries each scalar as a centre, three signed coefficients of
the original independent scene errors, and one nonnegative remainder.
A linear transform maps the coefficients exactly and propagates only
the remainder with absolute values. For a nonlinearity with derivative
in [l,h] across the input radius r, use slope (l+h)/2 and add
r(h−l)/2 to the propagated remainder. Bound log plus LUT this way
with the full range of segment slopes reached by integrating the
maximum log derivative. Include zero for clamps. Reject nonpositive
or very dim inputs if the domain test fails or the reach exceeds six
table units. For the 2.2 power use the derivative at the centre plus
1.52 r² on the checked domain, from a second derivative bound.
Clamp and encode only after mapping through the last inverse matrix.
The correlated arm is **standalone**, not the union with the box test.

One pixel's three log evaluations and three powers of 2.2 now match
ordinary film counts, but it still uses two sRGB endpoints and
additional slope lookups, signed vector arithmetic and live ranges.
The four colour matrix products each act on the centre and **three**
coefficient vectors plus absolute remainder. A compact implementation
can combine the first two positive matrices. Nothing makes this free.

The extra summary is 40 bytes per active pixel (two RGB float32
vectors plus background and weight), before indexing. For comparison
a possible resident fallback uses 20 bytes per fragment (RGB BRDF,
cosine and tag), two bytes per lane reference (index and end-of-tie
bit in a small local list), two bytes per lane length, and two offset
words per pixel, plus material tables, flags and scratch. Keep **all**
of this available for the next edit. At f51 U8 the factors alone
take 36,943,680 bytes versus 1,371,000 **additional** summary bytes
when compact, or 2,304,000 dense. These are layout estimates, not
the temporary C++ containers; depth, address and allocation limits
would need guards. Cold cost includes the regular capture, one full
replay, and another walk over the references to accumulate the
coefficients. The probe streams one pixel at a time, reusing its
capture for all edits. It runs replay even on passes for verification.

## Results and decision

[Same-run comparison](joint.txt) at `d91fcbbea`, mode `joint`. Added
held f83 at 320×180 with eight poses. All displayed enclosure assertions
and equality checks passed, including both controls, on the four sets of
five lighting states. `pass` counts box acceptances, `joint` correlated
acceptances. `gaveUp` counts early nonlinear exits, separate from
preflight refusal. `refs` and `factors` on energy rows are the layer
visits and distinct fragment evaluations avoided by the correlated arm.
Compare arms within this pin. Two independent-box counts moved by one
between builds (U8 f51 energy 1: 17,359→17,358; crop energy 3:
14,503→14,504). The cause is unresolved; no cross-build identity claim.
The decision to run fallback can vary without a wrong accepted pixel.

| RGB edit (12,.7,.125) | active | box pass | joint pass | full slots | mask only | compact |
|---|---:|---:|---:|---:|---:|---:|
| 320 f51 one pose | 34,210 | 16,487 | 24,506 | 408,384 | 358,240 | 136,320 |
| 320 f51 eight | 34,275 | 16,555 | 24,637 | 3,273,280 | 2,862,464 | 1,092,832 |
| 1920 f17 crop eight | 26,723 | 14,504 | 19,815 | 2,704,608 | 2,657,376 | 796,704 |
| 320 f83 eight | 33,493 | 15,969 | 23,945 | 3,217,504 | 2,824,352 | 1,120,480 |

Slots model a pixel owner walking a flattened lane-reference list,
32 consecutive pixels issuing until the longest list ends. Full =
ordinary scan, masked = same layout with zero for accepted pixels,
compact = stable repacking of all nonempty fallbacks into 32-wide
groups. This is an issue model, not instruction or cache traffic.
For the 1920 crop edit, masking still activates **844/851** groups
despite skipping 1,838,521/2,463,725 layer visits. Compact uses 216
groups and needs to classify 27,648 pixels, queue 6,908 pixel indices
(27,632 bytes as uint32), then read those indices and scatter results.
No prefix cost, occupancy, extra dispatch or loss of coherence is in
the slots. All arms still owe the full output.

**Only consider the correlated version with compact fallback, and
only for repeated edits on deep captures.** Even perfect admissions
cannot remove capture or storage for an unknown subsequent edit.
The one-pose path saves few layer operations per expensive colour
test. A real comparison would have to beat the retained-order replay
including its existing optimizations, not merely beat rerasterization.
No native test, timing, new production cache, tolerance or default.

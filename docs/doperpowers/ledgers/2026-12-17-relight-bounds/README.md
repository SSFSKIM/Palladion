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

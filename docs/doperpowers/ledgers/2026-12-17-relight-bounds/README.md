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

One detail matters if reusing the interval code: the sRGB branches
at .0031308 have a tiny downward jump. Both sides encode to about
10.31 on this scale and round to **10**. Thus the final encoded
**byte** is monotone, but endpoint values with the probe's 1e−7
padding are not a general enclosure of *unquantized* sRGB. Include
both one-sided limits on a crossing if bounding real-valued codes.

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

## A known lamp ramp: bound many edits together

[ramp.h](ramp.h) at `31d97957b` asks a narrower question. Given a
frozen ordered capture, can we deliver **all 33 RGB8 stops** of one
intensity or colour ramp? This is a batch, not instant free seeking
on an unknown future drag. Steps uniformly span [.99,1.01] × E,
[.75,1.25] × E, or (6,.7,.125) → (.125,2,8). U8, rows 3,11,19,...
relative to the same full f51, f17 crop and held full f83 above.
Rows, not random pixels: this preserves 32-wide horizontal groups.
Run `build ramp` then `ramp` with this ledger's runner. For this
binary only, float-vector round trips go through volatile float
storage so the diagnostic depends less on code generation.

For an untied list, each channel of each premultiplied fragment is
monotone in its own energy, including both float and half rounding.
Packed alpha and all transmittances stay fixed. Products by
nonnegative transmittance and ordered sums preserve that property
through the last scene average. Thus two exact scene evaluations
enclose **every** intermediate scene component even if one increases
and another decreases. This property need not hold for a packed
same-key winner, where one channel can decide a different channel.
Keep all earlier refusals, even those this argument doesn't require.

- `full` is already warm. `point` charges one correlated enclosure per
  stop plus exact replay and ordinary film on rejection. `endpoint`
  starts by paying for both endpoint replays and films. Different
  bytes? Evaluate the middle stop and recurse, sharing endpoints. If
  bytes agree, accept the span when scene endpoints match exactly
  (`flat`), else apply the correlated enclosure to the box between
  them. Recurse unless it too packs to one RGB word. This never
  assumes monotonicity through AgX. `unchecked` omits that last test
  and takes all same-code spans on faith. Compare every skipped stop
  to a full replay in the same binary.
- Count exact replays, layer references, distinct factors, **ordinary**
  film calls and **separate** enclosure calls. `pixelSlots` charges
  each group of 32 pixel owners the longest total list walk across
  the batch × 32. This optimistic model misses different recursion
  paths, stack spills, bound and film divergence and output writes.
  A depth-first 33-stop job needs at most five splits down one path,
  with endpoint values, codes and pending indices. No compact queues
  or GPU timings. The verifier materializes all 33 results per pixel;
  only the checking loop sees interior answers on accepted spans.
- `runs` counts the actual number of constant RGB8 spans, including
  the first for every active pixel. Price one four-byte (stop, RGB)
  per run plus a 32-bit head per active pixel vs a four-byte word per
  stop. Neither includes the common active index, output scatter,
  search, or capture. Compiling from scratch would pay the capture
  once. This test shares its eligibility and base state with point;
  the endpoint algorithm itself needs no affine coefficients.

[Results](ramp.txt). Both checked methods agreed with full replay
on all nine sets. **Matching endpoint bytes alone is unsafe** even
on the intensity ramp. It missed two pixel-stop pairs on the fine
ramp at f51 and six at f83, and one on each broad ramp. The f17
crop didn't expose this.

For the f17 fine ramp, 3,338 active pixels:

| Method | exact replay + ordinary film | enclosures | layer visits | 32-wide slots |
|---|---:|---:|---:|---:|
| full | 110,154 | 0 | 10,072,557 | 11,034,144 |
| point | 27,585 | 110,154 | 2,555,230 | 4,853,920 |
| endpoint | 30,780 | 16,457 | 2,891,895 | 4,706,048 |

Only 16 of the 15,694 accepted endpoint spans were exactly flat in
scene space. Endpoint trades 3,195 more ordinary replays than point
for 93,697 fewer enclosures. The run stream would take 49,596 bytes
vs 440,616 dense. At f83 fine, endpoint has 46,089 replays and
22,960 bounds vs 35,963 and 142,626 point, but more slots too
(5,310,208 vs 4,911,232). The approach fails on broad changes: f17
colour needs 109,658 of 110,154 replays, no fewer slots and **more**
run bytes than dense (450,188). Point takes 27,834 replays plus
110,154 bounds. Prefer the simple point method for arbitrary edits.
Only a dense, fine, known sequence merits considering the span test.
These work counts don't price when the extra layer walks start to cost
more than the saved colour tests.

### The two counts that moved between builds

The same executable also covers **every** pixel of the two earlier
U8 tests in question, not just the ramp rows. After forcing float
storage, both counts and their skipped factor/reference totals match
the original independent-box run: 17,359 (981,834 / 1,318,027) and
14,503 (775,502 / 1,344,633). Vary only the final coefficient storage:
bit i in a mask keeps the unrounded double instead of the float32
coefficient, in base RGB then slope RGB order. `passes` prints the
64 masks' results as one hex bitset, low bit = strict. Three pixels
are sensitive:

- f51 (191,107) is accepted exactly when blue slope is rounded.
- f17 (942,381) and (919,401) depend on different masks. Keeping just
  green and blue slope at double precision (mask 48) admits the latter
  and not the former.

That **one mask** reproduces both directions and both exact work
deltas of the joint run: −158 factors / −192 references and +91 /
+128. This isolates a sufficient mechanism at the coefficient boundary.
It doesn't prove what the original compiler did or identify a unique
mask. Don't infer different final RGB from different admission counts.
Use explicit storage for any future precision comparison; keep the
within-executable full replay check.

# What a radial environment lookup loses at grazing incidence

Private CPU counterexample for Tier 1 image-based lighting. A moving
synthetic HDR map, not an existing light in the shot. Only the specular
component of the existing .35 roughness dielectric changes. No new
material, visibility, ideal-glass transport or renderer change.

## Symmetry test

Fix the reflected direction R = (0,0,1). At incidence cosine c set
n = (√(1−c²),0,c), v = 2cn−R. Roll the entire environment by p about R.
Every radial prefilter centred on R has an invariant answer at every
bandwidth: each circle of constant R·L still contains exactly the same
radiances. So does a combination of those lookups and a view-dependent
scalar or RGB table indexed only by c and roughness. The **best possible**
constant answer must miss the red channel by at least half its observed
range somewhere. This lower bound (`radialFloor`) holds after nonlinear
display conversion and applies even with perfect integration. It does
not cover off-axis lookups, directional derivatives or filters with an
orientation. Normal incidence is the null case. At grazing incidence
even an isotropic material does not have that symmetry about R:
N·L, Smith masking, the half-vector and Fresnel vary around the ring,
and the geometric horizon can cut through it.

The image is analytic in latitude/longitude coordinates, not a file:
three Gaussian polar bands × wrapped longitude peaks plus a constant.
The second map has finer detail and was not used to set the first.
Angles are in radians. No visibility beyond the receiving hemisphere.
For a diagnostic pixel add the white GGX integral with opacity .5 to
fixed premultiplied (.08,.09,.11) at total weight 1. Hold even diffuse
lighting fixed to isolate the ambiguity. Use the same double AgX and
0–255 sRGB as the [shot study](../2026-12-17-shot-ggx/README.md).
Errors clip negative estimated light to zero first and report those
events separately. These aren't rendered pictures of the shot.

## Controls and alternatives

[roll.cpp](roll.cpp) builds circular correlations on polar rings. For
longitude count N, multiply the kernel DFT by the conjugate of the
radiance DFT, weight by 2π sin(θ) dθ / N² and sum over rings. θ = πu²
at uniform u midpoints, including its Jacobian. Double the positive
frequencies except Nyquist. This convention corresponds to L(θ,φ−p).
Evaluate between samples by the resulting trigonometric polynomial.
For a shutter symmetric in p of width w at constant roll rate, multiply
frequency m by sinc(mw/2), including DC by continuity. Shifting from a
point estimate to this exposure integral is not changing roughness.

- Compare 256×1024 against 512×2048 on 256 off-grid phases per roll
  and three shutter widths. `rate` compares both full spectra. `direct`
  checks five point phases against an independent scalar GGX integral
  with linear θ midpoints on a 1024×2048 grid and the rotated map
  evaluated directly, no FFT. `reverse` intentionally flips the roll
  sign. `time` compares sinc to 512 midpoint evaluations of the high
  spectrum on eight phases. Sensitivity checks, not error bars.
- `DC` is the mean in linear light, not an optimized display constant.
  `m4/16/64` retain that many positive orders plus DC. Absolute sums
  of discarded amplitudes bound truncation error in **linear light
  on this discrete spectrum**, not its angular quadrature error.
  `p16/64` store energy from zero up to each knot, its derivative
  and the period total. Interpolate the primitive by cubic Hermite,
  subtract its values at shutter endpoints and divide by width. At zero
  width use its derivative. This matches 2M+1 real scalars for M complex
  modes plus DC. Neither positivity nor monotonicity is imposed.
  `u8` averages even the high spectrum at eight left endpoints, to
  separate temporal aliasing from angular representation. `adjacent`
  is the RGB RMS of consecutive signed errors without wrap. `packed>1`
  counts pixels differing by >1 after rounding the final codes.

## Results

[Raw output](roll.txt) at `e28a2d88f`, run.sh modes `build` then `roll`
in the allocated checkout. Half-range of red in codes for the point
shutter: **zero** for room at c=1; 7.23 at .5, 48.20 at .12 and 62.62
at .04. The second map gives 35.46 and 56.62 at .12 and .04. Even a
.65 radian shutter at .04 leaves respective floors of 52.72 and
49.65. This is structural, not a shortage of samples for the original
lookup. The largest observed full-spectrum rate delta was .057, direct
delta .00069 or less and time delta .00011 or less. Reversing the roll
sign misses by 86.7 at .12 on room; it passes the normal-incidence null.

At .12, 16 modes on the first map peak at .708 (point) and .090
(wide shutter). At .04 they peak at 13.84 and 1.80; 18 point predictions
are negative. Four modes fail severely even with the original broad
material. 64 modes bring the point peak to .00016 at .04 on room
and .0079 on the strip map, with no negative predictions there.
Compare at equal storage: 64 knots peak at .252 and .281 respectively,
but do not require a 64-term sum each query. On the strip at .04 and
.65 radian shutter, eight left endpoints peak at 9.90, 64 knots at
.059 and 64 modes at .0016. Some differences are below quadrature
sensitivity; these are not guarantees for arbitrary environments.

**Keep the counterexample, not a per-pixel roll cache.** At the lower
rate one setup evaluates 262,144 lighting responses plus the radiance
field, does 2,621,440 complex FFT butterflies and 131,328 spectral
products. Each prefix build above additionally evaluates the complete
513-term series twice per knot. 64 modes or knots require 129 real
scalars (1,032 bytes as doubles logically; the code keeps the whole
spectrum for evaluation). Each Fourier query reuses a phase recurrence
but pays a sinc per nonzero order for a changing shutter width. Prefix
queries take two local cubic evaluations. Neither price includes
changing the axis. One orientation-specific table serves just this
geometry and environment under roll. Changing view generally changes
both incidence and reflection axis. Rebuilding for that does not scale.
A general solution must retain orientation information without
precomputing this response at every possible shading point.

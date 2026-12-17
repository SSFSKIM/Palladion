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

## Changing the reflection axis

[shared.h](shared.h) drops the roll restriction. Approximate the
**nonconstant** part of each same panorama with one fixed set of
directional lights, shared across views. The .025 pedestal is removed
in all arms, including the reference, not approximated for free.
Here even the reflection axis moves, nutating ±.165 rad while the local
basis turns twice per track. Incidence cosine varies .22–.70 or
.03–.14. Each of 96 poses is evaluated independently, without temporal
reuse, shutter integration, shadows or visibility changes.

Build a tree from all 256×1024 radiance texels with solid-angle weights,
without giving it the positions of the patches. Each node carries the
flux-weighted mean direction renormalized to unit length, total flux,
squared chord distortion and maximum chord radius. Split the largest
distortion cell at its representative along the Cartesian axis of
largest weighted spread. Stop at 4,096 leaves. All prefix cuts use the
same tree. Use full discrete integration over the input texels as the
target, also comparing to 512×2048 at twelve evenly spaced poses.
The latter is a quadrature check on a subset, not the max on the track.

- `equalFlux`: stratify the cumulative energy in final tree order at
  equal mass, take the middle texel of each stratum. `centres`: take
  a fixed prefix cut instead. Both can be baked to just N directions
  and weights, no per-site discovery. The comparison grants equalFlux
  the same ordering even at low N.
- `local` and `bound`: start at the eight-cell cut, evaluate two
  children for each refinement and subtract their parent. The heap
  holds priority, node index and cached contribution. Charge all visited
  nodes, including parents, against the same GGX call budget. Rank by
  estimated contribution times a footprint factor and a small geometric
  priority. Local uses the centroid's light; bound instead computes a
  ceiling to discover narrow peaks between tested directions.
- For a cell centred at L of chord radius d and fixed V, the transverse
  length of L+V projected onto the normal's tangent plane can shrink by
  at most d. Its squared full length is at most 2(1+min(1,L·V+d)).
  Their ratio bounds sin² of the half-vector angle from below and thus
  GGX D from above. Use N·L+d for the maximum of cosine times correlated
  Smith, and L·V−d for maximum Schlick Fresnel. Below-horizon support
  contributes zero. The product is a loose ceiling, **not** a guarantee
  on integration error or on the refinement heuristic. The implementation
  checks each visited bound against its representative. The extra bound
  math, heap traffic and divergent traversal matter even at equal calls.

[Shared results](shared.txt), private `1139d4052`, mode `shared`.
The twelve rate checks per track changed less than .00005 codes.
At 32 calls, following a physically valid upper bound can be disastrous:
on the grazing room track the peak errors are 7.80 equalFlux, 14.29
centres, 85.31 local and 86.97 bound. An upper bound on light is not
a bound on the **gain** from splitting that node. At 512 calls the
same peaks are 5.19, 5.03, 6.99 and 5.01. The bound reduces RMS
(.677 vs .880 centres), but pays 37,809 extra cap evaluations and
24,192 heap removals over the 96 sites. The strip map reverses the
choice: local at 512 peaks at .247 vs .976 centres, .626 bound and
2.015 equalFlux. On its less oblique track fixed centres peak at .076
vs 2.476 local. No stable universal adaptive winner.

Building the room tree visits 10,253,972 texel records plus 3,243,228
partition tests, before heap maintenance. Stored tree 524,224 bytes
with this ABI, scratch input 262,144 × 32 bytes not retained by a
packed implementation. A baked 512-centre set needs 16,384 bytes
as doubles. At 512 evaluations the bound queue peaks at 224 live
entries on strip; memory and scheduling are additional to call counts.
This is evidence against this particular online priority policy, not
against representation of directional detail. More lobes alone did not
make the shared angular tree reliably accurate at grazing incidence.

## Split the light instead of traversing it

[split.h](split.h), mode `split`, changes which integral is sampled.
Keep the previous tracks, analytic white HDR maps without pedestal,
constant .35 roughness and display. The tree still sees only texels.
Where a query needs the panorama, give it **exact** analytic lookup,
not a bilinear reconstruction or filtered mip. This is favourable to
the new methods; charge map queries separately. The comparison target
is still the discrete integral with the higher-rate subset check.

- `visible` samples the visible GGX normal distribution by spherical
  caps. In a normal frame with view in the xz-plane, stretch the view's
  xy by α = roughness² and renormalize to W. Add to W a sphere sample
  with uniform z in [−W.z,1] and uniform azimuth. Multiply xy of this
  sum by α and normalize to get H. Reflect the view around H. Above
  the horizon the reflected-direction density is
  D(H) / [2(c+√(α²+(1−α²)c²))]. Below it, count a zero, don't retry.
  Compare a unit environment integral with independent uniform polar
  quadrature of the scalar GGX on 1024×2048 points.
- `mis`: half the calls go to visible normals, half to fixed equal-flux
  directions, using power heuristic p²/(p²+q²) at each, with panorama
  density radiance / total flux. `clusterMIS` replaces the latter
  quadrature with the baked centres; the split of the **integrand**
  stays the same. This is deterministic integration, not a claim of
  unbiased random sampling. N map lookups at most; the N/2 map-side
  radiances can be baked with those directions. Visible normals still
  pay the distribution warp and density.
- `split` bakes a **different** centroid tree, on the positive excess
  above eight times the panorama's spherical mean. Half of the GGX
  calls integrate those centres. The other half sample the capped
  panorama with visible normals, so large isolated lights can no longer
  blow up single samples. Both sides sum to the original light before
  quadrature. No material blur, no heap. Requires an additional pass to
  get the mean, isolation of bright texels and tree construction for
  every changed map. Only N/2 map fetches per site at most; unlike pure
  centres the original map must stay accessible.
- Use the same Hammersley point set throughout each track; report its
  zero phase as well as peak range and worst adjacent error over four
  separate fixed quarter-turn shifts of the azimuth coordinate. These
  phases are robustness checks, **not** averaged or selected. At 512
  calls `exactCappedPeak` replaces the capped contribution by its exact
  discrete answer; only the 256 bright centres can then be wrong.

[Output](split.txt) at `553cf9e05`. The unit-light comparison differed
by at most .000095 in linear response. Grazing peak / adjacent RMS
error in display codes at 512 calls per site, phase zero:

| light | fixed centres | visible | MIS | cluster MIS | split |
|---|---:|---:|---:|---:|---:|
| room | 5.031 / .897 | 44.76 / 13.47 | 2.818 / .689 | 4.527 / 1.046 | **.583 / .124** |
| strip | .976 / .163 | 75.21 / 16.01 | 2.317 / .449 | 2.111 / .453 | 1.035 / .284 |

Room split stays below .60 peak over all four shifts. Even at 128
calls it peaks at 2.58 or less vs 6.76 or more for MIS. At 32 its
peak can exceed fixed equal-flux, though fewer pixels miss by >1
at phase zero. On strip the failure is concentrated in the **bright**
half: even perfect capped-light integration at 512 calls leaves a
1.089 peak. The earlier heap ranked by local light actually peaks
at .247 there. On the milder strip trajectory fixed centres beat the
split on both peak and stability at every budget.

Room isolates 27.7% of flux on 7,180 texels; strip isolates 87.5% on
8,186. The excess trees here take 284,345 / 325,420 visits plus
89,995 / 103,016 partition tests after scanning all 262,144 input
texels for mean and extraction. The full-map tree used for controls
is not required for the split. At 512 calls the bright list alone
needs 8,192 bytes in doubles, plus the map (2 MiB at one double per
texel, not a tested texture implementation). No hybrid handles the
case of too few bright texels in this probe; use a different allocation
or fall back there. These maps do not justify selecting a strategy by
a flux threshold. **Keep the additive separation as a quality control
for mixed lighting, not a universal policy.** Hundreds of evaluations
and exact map lookup per shading point are not a Tier 1 speed result.

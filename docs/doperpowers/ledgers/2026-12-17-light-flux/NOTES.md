# Project a moving shadow mesh onto the light, not a line

Private CPU experiment. Keep the **visible aperture** as a quality control for a
finite light, not a new render path. On the crossed screen it is expensive even
to discover. The same shape supports an edit to view direction, colour and
roughness without a single new shadow-ray query, but it cannot cover a newly
exposed receiver. A fixed-direction BRDF record alone cannot encode that shape.

## Experiment A — all triangles, 92d3fb84f

[Observed output](sweep.txt). A moving, deforming **opaque** washer from the
cinematic study (816 triangles), also with a screen of 62 opaque bars (940
triangles total). Square light half-width 1.7 at z=5.4. Twelve positions,
15 prescribed world-space receiver points per position. Intersect an eye ray
with the actual blockers to decide whether a point exists; do not evaluate the
hidden points. No camera rasterization, shutter, focus, transparency, indirect
light, textures or changing emitter geometry. The revision changes eye position,
base, α .024→.065 and light colour. Motion includes moving the screen and
changing the opening angle and translation of the washer. GGX from the original
132c28899 direct-light study (Schlick dielectric, Smith height-correlated).
This is **not** the production directional light, a #490 build, or the rendered
appearance of the scene that supplied the geometry.

Packed output here means applying the CPU AgX table and sRGB transfer of the
cinematic study to **one fully covered point**, then rounding each channel to
an 8-bit code. Not an encoded file, spatial integration or production OCIO.
Report RMS over channels, visible points and (for random arms) 32 scrambles,
held per point across time, not pooled to reduce noise. Adjacent = difference
of signed **errors** for the same point on consecutive visible frames. Missing
reveal sample sets are marked -1. The independent numerical integral uses the
pilot's triangle BVH line clipper, 2,048 x midpoints, merged intervals and
composite 8-point Gauss on y with step ≤1.25 αH. refDelta changes to 512 y
midpoints and ≤2.5 αH on x. These changes are **not** bounds and can obscure
small differences. Both methods share geometry, BRDF and final transform.

| Packed RMS / adjacent RMS | Washer | Revision | With screen | Revision |
|---|---:|---:|---:|---:|
| reference change | .20/.29 | .17/.23 | .25/.39 | .10/.12 |
| point64 | 4.57/5.86 | 6.54/8.21 | 6.30/8.09 | 8.67/10.18 |
| analytic | .29/.37 | .50/.49 | .30/.37 | .48/.46 |
| analytic + residual16 | .29/.36 | .47/.55 | .32/.42 | .52/.62 |

The screen's revision exposed 10 points in motion; analytic RMS there was .41
codes vs point64 9.89. The bare washer's three reveals were dark, a weak
control. Point64 takes 32 scrambled Hammersley uniform draws and 32 truncated
radial glossy draws (ffc193911), balance MIS, testing any-hit rays with the
original BVH. The screen is represented by triangles **also** for that control;
family-aware acceleration could improve its work, not change the contributions.
Same-site 16-point estimates with triangle rays and trapezoid membership agreed
bit for bit. No claim that 64 is a quality-matched sample count.

**Discovery.** Orient each projected triangle counterclockwise; signed edge
multiplicities cancel interior edges. Signed projected area depends on the
face-plane test at the receiver; classify extrema once over the receiver patch.
Project remaining edges at each site. Intersections and endpoints split the
emitter into x slabs. Accumulate winding upwards (including crossings below the
light), keeping only zero-count intervals. Merge neighbouring trapezoids with
the same two sides. This needs no manifold assumption, but numerical robustness
for degeneracies and GPU fp32 is unproven. On the controls, parity instead of
winding falsely opened area 5.78 instead of 2.88983. 92,160 classifications
matched triangle rays.

**Integration.** Write u = (light.xy − receiver.xy)/H. The mirror point is
u₀ = −v.xy/v.z, for unit view v. Linearizing the half-vector slope there
gives (I − v.xy v.xyᵀ)(u−u₀)/2. Use 1/Q² with Q = 1 + squared length
of this slope divided by α² and match true specular at the peak. Use the
same form centered on the receiver with identity slope and α=1 for the
geometric diffuse term and freeze its Fresnel at .04. For either affine map,
div((l−o)/Q) = 2/Q². Integrate a CCW edge a→b by cross(a−o,b−o)/2 times
the integral of 1/Q on its unit parameter, atan2(|gₐ × gᵦ|,gₐ·gᵦ)/|gₐ × gᵦ|
for g=(mapped offset,1). Same identity as the cinematic footprint study,
here integrating over the **light**, not a pixel. Analytic is biased. Adding a
point estimate of the true-minus-proxy integrand on the same aperture restores
the intended expectation in exact arithmetic but did not consistently improve
either error at 16 points. The clear control's linear error was .004215 without
the correction, .00000023 at 65,536 draws. No temporal accumulation.

**Cold + revision.** Each frame rebuilds the BVH; every arm still needs primary
visibility. BVH construction, allocator costs, memory traffic and final packing
are not priced. Per base frame, also charge 30,537 / 37,816 map key comparisons
(washer / screen) to build the mesh adjacency. Per visible base point:

- Washer: 197 candidate edges, 673 pairs, 1,441 line visits, 1,434 sort
  comparisons, 6.37 retained trapezoids. Point64: 1,397 boxes, 341 triangles
  (point costs pooled over both versions).
- Screen: 284 candidates, 5,501 pairs, 47,550 visits, 73,422 comparisons,
  41.60 trapezoids. Point64: 5,449 boxes, 1,450 triangles. Plus eight angular
  integrals per trapezoid and the peak evaluation for analytic. No wall claim.
  The screen's solver vector capacities at p99 sum to 27,008 bytes; not a
  memory peak. Discovery alone rejects an unrestricted arrangement.

Cache all base-visible apertures in immutable frame/site slots. Same receiver,
blockers, emitter shape and position, projection and algorithm required. The
experiment controls these by construction, **not** a production key generator.
The washer used 54,144 bytes plus 5,760 directory, the screen 271,536 plus
5,760, excluding allocation overhead. Washer: 177 hits, three misses in one
frame; screen: 91 hits, 36 misses in all 12. Misses pay frame setup again
and a new solve. The probe unconditionally rebuilds as a separate audit:
5,664 / 2,912 cached revision estimates matched fresh linear double bits
and packed codes. Never make approximation or fallback depend on cache
residency. These are private numerical arms, not interchangeable render keys.

From checkout root in the assigned lane only, with that revision, run
`bash docs/doperpowers/ledgers/2026-12-17-light-flux/run.sh <job>`. Jobs:
build, winding, flux, residual (these three mutations must each exit 1),
check and run. Run one at a time. No production linkage.

## Experiment B — factor the moving screen, 9b5e76f3c

**Only carry the part of the aperture that remains true across the edit.**
The original scene of the screen test is unchanged. The edit now *also*
shifts both families of bars by 9/22 of a period in their respective normals.
After the washer solve, cancel internal vertical seams. For each parallel
family clip the directed outline to open gaps. Sort crossings on each
individual cut line and add the paired chords, oriented with the open
region on the left. Feed these segments directly to the next family and
then the flux integral. This never enumerates crossings between two bars
that are hidden behind the mesh. [Source](outline.h), [measurements](revision.txt).

This requires the actual procedural band description: constant pitch, width
and height per family and end caps outside the projected support (checked).
It is **not** a screen detector or a general mesh acceleration result.
548,864 point classifications agreed among the outline, full triangle BVH
and procedural bars plus washer BVH. Omitting one family failed at position
0 site 9 sample 887. The accelerated point64 control also gave the same
linear values as using the full triangle BVH, for every replicate.

| Packed RMS / adjacent RMS | Base | Moved screen + relight | Revision reveals |
|---|---:|---:|---:|
| 4096 y vs 8192 x oracle | .07/.11 | .05/.08 | .00 |
| fast point64 | 6.30/8.09 | 9.91/11.14 | 9.55 |
| fast point1024 | .96/1.33 | 1.57/2.08 | 1.44 |
| analytic | .30/.37 | .50/.53 | .62 |
| weighted centroid | .31/.33 | .44/.38 | .37 |
| affine correction | .59/.50 | 1.17/.62 | 1.21 |

Both oracle directions now use ≤1.25 αH on the inner coordinate.
The approximations are biased, but even fast point1024 loses on both
linear and displayed RMS here. The two alternatives use the first moment
of the glossy kernel from the same edge terms (flux of 1/Q and the inverse
metric). One evaluates the numerator at the weighted centroid. The other
uses central differences one lobe width from the peak to make an affine
correction. **Keep the plain analytic result for comparison.** On the edit,
centroid improves code RMS but raises linear RMS .00097→.00171; affine
loses on both metrics. No claim about grazing views or other materials.

**Resources.** 136 base visible points, 132 after edit, 12 motion reveals
in each. Store only the washer answer: 45,504 bytes of double trapezoids
plus 5,760 directory, rather than A's 271,536 + 5,760 for the whole
screen aperture that is now invalid. 101 revised hits checked against
fresh, 31 misses across **all** frames. Neither camera movement nor the
screen can invalidate the cached answer at an identical world point; this
does not suggest that nearby rasterized points are interchangeable.

- 30,537 setup comparisons per frame on both passes, and 1,471 line visits,
  684 pair and 1,456 sort comparisons per base site or miss. Then for
  every visible site on both passes, ~40 edge visits, 66 period slots,
  316 seam and chord sort comparisons, 67 surviving edges (p99 221), 133
  angular integrals. Temporary contour storage estimate p99 18,416 bytes
  including 62 bucket headers per pass, not allocator or total peak. The
  code computes all three analytical variants together (up to six shading
  calls); plain flux needs only the peak and no first moment.
- Fast point64: 118 family tests, 1,011 boxes, 239 triangles, 6 BRDF calls
  on average. Fast point1024: 16,175 boxes, 3,820 triangles, 97 BRDF calls
  plus screen tests. Same exclusions as A. Work categories are unlike and
  not elapsed costs. In particular the screen shortcut benefits both sides.

Additional jobs at this pin: `omit` (exit 1), `revision` (exit 0).

## Experiment C — can the mesh solve be cheap on unrelated shapes?

**Not in general.** [Discovery control](discovery.txt), fadda14c7 jobs
`anchor` (missing initial winding, exit 1) and `discover`; 095707836
`cross` replaces an entirely dark control with one across a shadow edge.
This time ask every receiver, including camera-hidden ones. No new quality
comparison. [Topology and sweep](sparse.h): index equal positions in raw
pre-BVH order, sort incidences once, then verify every positional weld on
reuse. Splitting a former shared vertex triggered invalidation. With stable
mesh indices that inference could be avoided, but authored seams still matter.
Split edges at emitter boundaries. Accumulate the initial winding below the
light as signed 1-D endpoint events; dropping it leaked area 5.30 on the
first completely blocked site. Only the remaining segments participate in
pairs and slab visits. Refuse above 48 such segments **before** pairs.

- Washer, 180 sites: one setup of 22,874 weld + 33,046 edge comparisons;
  39,168 B logical links, 22,198 exact position checks across later frames.
  Per frame still scan 816 faces and 1,252 edge groups. 19.5 kB mean logical
  packet per patch. At each site mean pairs 670→405, visits 1,432→1,010,
  comparisons 1,431→1,289, but solver scratch vector capacity 5.4 kB mean.
  184,320 independent visibility rays agreed; no point fallback.
- Other cinematic cross-section geometry (1,168 triangles), offset changed
  from 1.74 to −.63: **four** index builds in twelve frames. Exact positions
  can separate again under deformation or floating-point translation.
  156/180 sites admitted, all nonempty, 159,744 point checks. Remaining 24
  paid the failed prefix *and* 43,760 boxes + 5,721 triangles per fallback.
- Input screen as raw triangles: **all 180 refused**. Even the refusal took
  257 candidates, 177 face signs and 107 projected edges per point. Following
  with 1,024 full-mesh point samples paid 91,228 boxes + 24,647 triangles.
  The family-aware route in B is a structural improvement here.

On admitted points both views' analytic codes agreed with the unpruned
sweep and the largest linear RMS discrepancy was below 1e−16 (not bit
identity). Refused rows only check finite fallback energy and count its
work. The cap is diagnostic, not a bound on overall memory or a reason
to switch methods in motion: abrupt bias/noise changes would be visible.

## Experiment D — a finite, moving mirror and a moved lamp

[Physical and unfolded arms](relay.h). Test one reflected contribution.
An ideal planar mirror at z=3.3 relays an upward-emitting rectangle at z=1.2
to the same glossy receivers. Its image lies at H=5.4. It cannot be treated
as an ordinary direct light: a path can miss the moving finite mirror or be
blocked on **either** segment. The geometry ensures the outbound ray cannot
intersect the lamp itself. The primary eye is below the ceiling; its own
segment is tested against the moving cards.

Reflect into the same virtual light plane. Every opaque card between the
receiver and ceiling is an outbound blocker. Every card **above the lamp**
also casts a reflected shadow: add its image at 2M−z. Each ray intersects
the mirror at fraction M/H of the unfolded path. Project the finite mirror
onto the light and intersect with the lamp; an empty window needs no solve.
Clip the blocker-free trapezoids to this window before integrating. The
mirror has unit reflectance, no diffuse component and no thickness. No
environment, multiple reflections, glossy mirror or off-plane emitter.

The experiment uses a fixed virtual-plane square [−1.7,1.7]². A change of
source position, colour, surface material or eye direction can reuse the
same aperture for a world point **if the entire requested window fits**.
An escape solves afresh around the current lamp centre. That choice is
determined by geometry and the fixed recipe, never cache contents.
Only shadows are cached: not light radiance, the visible window or display
values. The miss policy does not extrapolate old occlusion as black or open.

Both point controls know the same lamp/mirror intersection and use uniform
and glossy draws restricted to it. They test outgoing and returning physical
segments. The independent quadrature clips directly on those physical
segments along each row, merges blocked intervals, and uses composite
four-point Gauss in each gap. It computes direction from receiver to mirror
and distance as the sum of segment lengths. Both sides share ideal-mirror
geometry, point shading and the display transform.

**The aperture remains useful, but the lobe approximation is now the
limitation.** [Measurements](relay.txt), 50e03e72e jobs `oneleg` (mutation,
exit 1), `relay`. Of 308,224 point checks, 115,429 were open, 112,584 missed
the mirror, 50,963 hit a card going to it and 29,248 were blocked only
on return. The first mismatch when the latter shadows were removed was
at frame 0, site 0, sample 6.

| Packed RMS / adjacent RMS | Base | Moved lamp + eye + material | Revision reveals |
|---|---:|---:|---:|
| 4096 vs 8192 oracle | .00/.00 | .066/.102 | .00 |
| point64 | 1.64/1.99 | 2.15/2.91 | 2.11 |
| point1024 | .32/.44 | .39/.56 | .41 |
| analytic | .51/.47 | .61/.51 | .65 |

The 1024-draw control beats analytic on displayed RMS for both shots.
It loses on linear RMS at base (.000666 vs .000346) but wins on the
revision (.000453 vs .000821). The reference's corresponding linear
deltas were .0000036/.0000022. 11/12 base/revision motion reveals.

149 initial points (180,336 logical bytes plus 5,760 directory). 141
of 152 revised points reused the aperture exactly against their own
fresh analytic calculation, 11 needed a solve. Six windows escaped;
four had prior slots, **all four** changed packed values under invalid
reuse (up to 1.15 RGB RMS codes). No empty windows here. 12 initial
setups, seven additional setups across the revision, 362 map comparisons
each. Each cold solve averaged 205 segment pairs, 686 visits, 1,101
sort comparisons. Every visible point still scans 25 source trapezoids
on average and pays cropping, 102 angular integrals (p99 184) and peak
evaluation. Contrast 415 physical card tests and 38 BRDF evaluations
at 64 draws, 6,649 and 611 at 1,024 draws. Not a cost equivalence.

## Experiment E — correct the warp, not just its amplitude

**Derivation.** The affine numerator in B cannot represent the
first asymmetric change to the *denominator* of the glossy peak. A candidate
for the oblique-view error in D is to include that change without sampling.
In dimensionless coordinates u, write v=(q,c), d=u+q/c, t=q·d and
A=I−qqᵀ. The exact half-vector slope is

    s = (u + q sqrt(1+u·u)) / (1 + c sqrt(1+u·u)).

Expanding the square root about d=0 gives

    s = A(d+δ)/2 + O(|d|³)
    δ = c/2 [t d + q/c² (d·d − t²)],    div δ = 5c t/2.

Let Q=1+|Ad|²/(4α²), K=Q⁻², F=.04+.96(1−c)⁵ and
g²=α²+(1−α²)c². The first-order relative change of the smooth specular
prefactor (geometry, Smith and Schlick; GGX's (1+s·s)² has zero slope)
is B t, with

    B = 4c − c/2 [1 + (1−α²)c²/g²] − 2.4 c² (1−c)⁴/F.

Then the extra integral in u units, times the matched peak and H², is

    ∫ (K B t + ∇K·δ) = (B−5c/2) q·∫ d K + ∮ K δ·n ds.

The first moment already exists in B. The boundary term has quadratic
numerator over Q² along each segment. Reduce to k/Q + derivative of a
linear polynomial divided by Q, reusing the same angle calculation and
guarding short segments. This is a **local** expansion over a lobe width,
not a bound in its tails. The key tests are pointwise convergence as α
shrinks at fixed d/α, then absolute bias on *clipped* off-peak regions,
nonnegativity, joint RMS and adjacent error on B and D. Reject if the
correction merely trades one direction of bias for another.

**Edge evaluation.** Instead of solving a linear system for every edge,
[normalize both endpoint vectors](oblique.h). For endpoints a,b in d
coordinates, let g(d)=(Ad/(2α),1), x=1/|g(a)|, y=1/|g(b)|,
m=xg(a), n=yg(b), z=m·n and I=atan2(|m×n|,z)/|m×n|. Substitute
the projective edge parameter d(s)=((1−s)xa+syb)/((1−s)x+sy).
For any quadratic homogeneous P the denominator from d(s), its Jacobian,
and the fourth power from Q² cancel. The remaining integral is
xy ∫₀¹ P((1−s)xa+syb) / |(1−s)m+sn|⁴ ds. Its sum/difference form:

    xy/4 [(I+1)/(1+z) P(xa+yb) + (I−1)/(1−z) P(xa−yb)].

Here P(d)=cross(δ(d),b−a). Use squared lengths of m±n for 1±z,
and the series 1/3 + 2(1−z)/15 + 2(1−z)²/35 near coincidence
for the second quotient. I also serves the plain mass and first moment.
Two angle integrals per edge including diffuse, one peak evaluation per
nonempty aperture, plus the normalization and two δ evaluations per
glossy edge. Same number of transcendental angle evaluations as the plain
arm, **not** equal work. No new visibility work or retained state.

**Result: advance the shape correction, not the gradient in isolation.**
[CPU measurements](skew.txt) at 3038bd969. The `no-warp` mutation leaves
first-order pointwise error (exit 1); `skew-check` checks 864 edges including
near-diameters and short chords against composite Gauss in the original
parameter (max error 2.99e−15 or less), then shrinking α at fixed d/α.
At c=.55 relative point error was 4.25e−5 at α=.008, 6.66e−7 at α=.001.
This local test does not establish integrated accuracy on a clipped lobe.

The two previous tracks and oracle resolutions are unchanged. `skew-relay`
and `skew-screen` measure fresh shading over the same apertures; hit and
point-classification audits there are still of the original representation.

| Packed RMS / adjacent RMS | B | B revision | D | D revision |
|---|---:|---:|---:|---:|
| Plain | .301/.373 | .503/.525 | .507/.468 | .605/.510 |
| Amplitude gradient only | 1.065/.675 | 2.225/.896 | 2.483/.945 | 2.527/.897 |
| Full correction | .111/.162 | .293/.381 | .125/.171 | .181/.250 |
| 1024 guided points (B/D) | .956/1.330 | 1.569/2.080 | .321/.441 | .393/.556 |

The mirror result now beats 1024 points on **both** displayed and linear
RMS in both versions (.000062/.000078 linear vs .000666/.000453). The
worst corrected estimate across all four tracks was .8165 packed RGB RMS.
No negative channels observed. These are comparisons against numerical
oracles with finite error, not sub-code error guarantees.

`skew-stress`: no blockers or diffuse, mirror traversing the square's edge
and out into the tail at fixed c. At α=.024, c=.85/.55/.23, all corrected
maxima were one code. At α=.15 they were 3/2/**6**, even though plain
peaks reached 9/10/17. At c=.55, α=.15 the adjacent error got slightly
worse (.522→.544). The approximation is not universal.

## Experiment F — how much precision has to survive an edit?

**Keep an fp32 aperture control. Reject fixed 16-bit coordinates as a
general representation.** The B and D shots alone would have missed the
failure. [CPU results](precision.txt), da3a4aa94 jobs `precision-slit`,
`precision-relay`, `precision-screen`. An earlier preflight refused load
16.21 before compile. The coordinated serial-guest limit is now <18.

[Single precision](single.h) starts at two separate boundaries. The shader
model computes the angular integrals and accumulates their flux in floats.
At the peak, use 3Fc³/(πα²g) in u coordinates instead of normalizing the
half vector at a known mirror direction. The optional packet stores each
of six trapezoid coordinates as a little-endian float or unsigned fixed
point over [−R,R] before subsequent screen/relay clipping. Each arm writes
and decodes the same format on **fresh and retained** paths. This study
uses fp64 for discovery, clipping after decode and the final shared display
transform. It does not establish the robustness of fp32 arrangements or
the performance of unpacking 18-byte records.

| Initial logical payload (no directory) | Screen | Relay |
|---|---:|---:|
| fp32 | 22,752 B | 90,168 B |
| fixed 24 | 17,064 B | 67,626 B |
| fixed 16 | 11,376 B | 45,084 B |

726 packet comparisons (three arms × 242 hits) matched fresh bytes and
linear bits. Even fp32 collapsed 46 initial relay pieces after rounding;
the maximum unrounded display RMS difference to E for any fp32 packet
was .000105 codes. All four tracks' packed RMS figures matched E to the
reported precision for fp32 and fixed 24. Fixed 16 looked similarly good
there, its largest continuous difference only .0114.

The extra test exposes a glint through a translating vertical slit in
the emitter. α=.002, scalar exposure ×64, no diffuse, 120 positions
at each of two view cosines and two widths. Independent 2×4 Gauss
over the slit with 1,024→2,048 subdivisions on its long axis. At
20 µm width fixed 16 lost **75/120** apertures in each track. Worst
packed error 31 codes at c=.96 and 23 at c=.35. Even at 280 µm, with
no collapsed aperture, it cost five codes at peak. Both fp32 and fixed
24 stayed within one here. Fixed 24 is still an experiment: the failure
scale depends on exposure, minimum roughness, emitter extent and how
much light gets through. A packet cannot silently change a render key.

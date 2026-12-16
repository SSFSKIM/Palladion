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

# Which already-visible surfaces need more shading?

**Spend the first shade at a location that will be used.** In the
archived W-3d preview at least four out of five visible face/pixel/pose
records represent one lane. For a four-lane target these need no
second evaluation if the first is at that lane. For a continuous
pixel target even four *independently shaded* lanes cannot decide
which accepted surfaces need refinement. A signed lighting-support
test can run where interpolants are still available; the current
resolved records cannot reconstruct it.

This is a source and archive analysis. The two targets below are
different experiments from pixel-rate shading under the current key.
No new render or timing.

## Equal records, different lighting. No geometry miss.

Source pin `60a36a37b`. MeshData in `cpp/ir/schema/resources.fbs:25`
admits vertex normals. Use an orthographic front-facing opaque mesh,
one projected quad per pixel split into two triangles, both with
the same affine normal field. Repeat at every pose. In pixel
coordinates x ∈ [−.5,.5] let r=2x. Use these **unit vertex normals**
at the two ends r=±1 and interpolate before normalizing:

    A: (0,r,1)/√2                 B: (r,0,1)/√2.

In each case both triangles agree on the diagonal. For a continuous
strip of such quads reverse the slope in alternate columns. Each
pixel still has the same integral by symmetry. Or split vertices
between cells, keeping geometry fixed, to choose A/B independently
per cell. A 3D plane z=constant−.9x (x scaled consistently in world
units) has a positive geometric cosine for both the eye and the lamp
below; this is not light from behind the geometric plane. Both sets
of shading normals point into its front hemisphere. Choose depth
range to keep the patch in view. No texture, blockers, cards, overlay
or changing opacity.

Use the actual directional model `shaders/tier1/tier1_geometry.slang:39–95`:
V=+Z, L=(1,0,−d)/g with d=.8, g=√(1+d²), pre-exposed lamp E=3
neutral, environment zero. White diffuse dielectric, roughness 1,
constant emission B₀=1/64. At the centre both raw normals are
(0,0,1/√2); even the normal-gradient **magnitudes** match. At
every point A has negative N·L. B is lit only for r>d.
The four standard x locations in `shaders/common/palladion/msaa.slang`
give r ∈ {−.75,−.25,.25,.75}. Thus every centre **and all four
lanes** see exactly B₀, not a dim approximation to it. The bright
part lies inside a triangle with accepted samples.

Depth, geometry, coverage, facing, draw, entity and material are
identical. In `tier1_opaque.slang:31–37` the colour is half-exact.
In `tier1_list.slang` endStack and combineSamples therefore give
O=0, W=1, S=(B₀,B₀,B₀), edge=0; no per-lane store. There is no
translucent list. This matches the entire current film input, over
any number of poses and neighbouring replicated cells. Not identical
mesh bytes or per-lane raw normals if fetched separately. The
argument assumes centre evaluation or the stated lane positions,
not every possible backend interpolation location.

### Analytic oracle for the accepted hit

At roughness 1, D=1/π. Let

    v = V·H = √((1−d/g)/2),    F = .04+.96(1−v)⁵.

For r>d, the projected diffuse cosine is
(r−d)/(g√(1+r²)); the projected Smith factor is
(r−d)/(2(g+r−d)). Integrate in r with dx=dr/2. Before the film,
the exact mean for B is

    B₀ + E/(2π) [(1−F) I + F J/2],
    I = [√2−g−d(asinh 1−asinh d)]/g,
    J = 1−d−g log(1+(1−d)/g).

I=.011419777, J=.014160752, F=.096164722. The scene mean is
.0208782971 versus .015625 for A. For neutral grey, the [AgX
calculation](../2026-12-17-clipped-light/SWEEP.md) reduces to
the contrast table, exponent and sRGB. LUT indices 1710.489 and
1606.712 in `cpp/render/frame/colour/agx_contrast.spi1d`,
codes 37.559 and 28.809, hence **38 versus 29**. Rounding B's
mean once to half (.0208740234375) still yields 37.553 before
byte rounding. This is not a device precision comparison.

A post-process that sees only these identical records has to
mark both or neither. With independently chosen split vertices,
any unmarked pixel can be wrong. Even choosing a compromise
integer colour without refinement forces ≥5 codes worst case.
The distinction isn't a narrow specular highlight: removing the
entire Smith contribution leaves a positive diffuse integral.
This is also different from a missing backing primitive; a
visibility oracle alone cannot fix it.

## Least extra observation for this class

For a fixed directional light and facing, test the **sign before
normalization**, not a finite difference of dark colours. If p(x,y)
is the affine interpolant of the transformed unnormalized vertex
normal divided at each vertex by clip w, then sign(N·L) is
sign(p·L) for positive perspective denominator and a defined normal.
Apply the facing flip to p. In an orthographic view the division
is common. Write h=p·L at pixel centre, slopes hₓ,hᵧ per pixel.
A sufficient all-dark certificate on the whole pixel box is

    h + (|hₓ|+|hᵧ|)/2 ≤ 0.

It stays sufficient on an arbitrary visible subset. The maximum
over the actual clipped polygon's vertices gives a tighter test if
already available. A coarser all-nonpositive vertex test works
without screen derivatives. Use conservative bounds or decline
if clipping, normalization, precision or facing is uncertain.
With every directional term dark, scene radiance is exactly the
constant emission plus environment in this shader. Constant
material, normal and orthographic view also suffice on lit pieces.
These statements certify **shading conditional on the same visible
regions**, not the regions themselves or interpolation between poses.

For the pair above the box maximum is −d/(g√2) for A and
(1−d)/(g√2) for B. One producer bit per independent cell,
“potentially lit despite a dark centre”, distinguishes all A/B
choices. Zero bits cannot; there are 2ⁿ possible choices on n
cells with the same observed image. One bit **selects** work;
it does not generally give the integral. Within this fixed family,
reuse the analytic mean on B. As a separate inexpensive repair if
the slope and patch are known, take one fresh shade at the lit
strip midpoint r=.9 and weight by .1, retaining B₀ on the rest.
This gives .02096713 → 37.70, also 38 here, not an error bound
for other fields. The d value and slope determine that location;
the bit alone does not in general.

A shader can form a conservative OR over lights and contributing
records before discarding the interpolants. Include possible
same-key losers when a change could alter the winner. Do not put
the bit in the comparison key or the half colour words. For
perspective, differentiating a **normalized** normal or an ordinary
perspective varying without recovering the affine numerator does
not give the expression above. Charge unnormalized dot and slope
setup, two absolute values, additions and a comparison per tested
light, support reduction and storage if not consumed there. A
hardware derivative needs valid helper lanes before nonuniform
branches; `tier1_tile.slang:37–43` documents a specific derivative
placement trap. For a general lit GGX surface the test supplies
no small-error guarantee. For a primitive absent from every
accepted sample there is no invocation on which to depend.

## What a later pass would actually have to redo

[Archived counts](check.txt) committed at `113155d86`, from probe
`ac45d5caf`, [census.cpp](census.cpp) Query::pose and
[check.h](check.h) region. Sum over **all** collected
pixels and eight poses, not the eligible subset. Let C = uniqueCenters
(visible faces counted once per pixel-pose), P = allPartial (those
with 1–3 surviving lanes), L = perLane (sum of lane multiplicities).
Exactly C−P have four lanes. For partial counts n₁,n₂,n₃,

    n₂+2n₃ = L−4(C−P)−P = e,
    max(0,P−e) ≤ n₁ ≤ P−ceil(e/2).

This bounds singleton prevalence without inferring masks from
rounded output. H is the archived hits count after depth/draw
deduplication but before stopping at the opaque. Charging every
additional H−L hit to a different singleton gives a conservative
floor n₁−(H−L) in that same deduplicated stream.

| region | C | P | L | singleton lower…upper | earlier floor | L−C |
|---|---:|---:|---:|---:|---:|---:|
| 320 f31 | 1,846,948 | 1,696,937 | 2,491,259 | 1,502,659…1,599,798 | 1,450,948 | 644,311 |
| 320 f83 | 1,889,505 | 1,738,126 | 2,564,153 | 1,517,615…1,627,870 | 1,492,286 | 674,648 |
| 1920 crop f17 | 1,413,375 | 1,284,329 | 2,463,725 | 621,117…952,723 | 559,061 | 1,050,350 |
| 1920 crop f51 | 1,528,653 | 1,378,842 | 2,657,121 | 699,807…1,039,324 | 642,909 | 1,128,468 |

At f31, shading each accepted lane once instead of each centre
costs 644,311 extra evaluations. Replaying even just the singletons
after centre shading would cost at least 1,502,659 fresh shades
if none could be certified constant. An all-partial lane replay
would cost L−4(C−P)=1,891,215. This is a work comparison for
re-evaluating locations, **not** a claim that every singleton
is wrong. At 1920 the lower bound no longer establishes that
singleton replay alone loses. Identical sampling counts do not
make these crops representative of the full frame.

For the target of four **accepted-lane** shades, use a known
singleton's actual lane for the first shade. For larger masks
one can use the first surviving lane and owe only the others
when all are needed. This removes the centre evaluation, not
the cost of finding the mask and interpolating there. On the
list path, `tier1_build.slang:7–11` already obtains m after
opaque rejection and before mesh shading; `firstCoveredSample`
gates execution on raw coverage, not necessarily m. Neither
is a final tie-winner mask. The opaque and tile paths cannot
be assumed to have the same information. The census is CPU
visibility after deduplication, not a count of native invocations.

**How many must actually be translucent?** The table alone does
not identify them. Apply the same bound separately to the
archive's eligible subset (visible, partial, lanes instead of
uniqueCenters, allPartial, perLane). At f31 the lower bound is
4×1,363,811−2×1,225,277−1,941,184 = 1,063,506 singletons.
Each of 30,167 eligible pixels has at most 32 surviving opaque
lane-hits over eight poses, so at least 98,162 singletons are
translucent. Even charging the entire frame's 51,711 extra hits
leaves 46,451. At f83 the analogous floors are 35,126 and 9,797;
at the two high-resolution crops this argument gives zero.
Do not assign all the table's savings to the list shader.

A producer bit at every f31 visible record would be 230,869 B
packed, or 7,387,792 B if a whole extra word per record. OR down
to pixel-pose before spilling and it is 57,600 B packed at
320×180×8, or 7,200 B for a frame-wide OR, which no longer
identifies the pose. Re-evaluating only selected hits then needs
their identities and interpolants or a geometry replay. These
are modeled payloads, not observed allocation, admission rate
or timing. The [moving-lamp archive](../2026-12-17-light-flux/PATH.md)
independently counted 20,349 changed RGB results at unchanged
joint blocker counts; those are point edits, **not** a measured
hit rate for this horizon flag.

**Decision.** Reject using post-film or Y10 sameness as a general
shading certificate. Do not demand a second previsibility stream
solely for this accepted-hit class: test support or change the
first evaluation while the fragment is live. Keep discovery for
lost backing geometry separate. The two-screen contact oracle at
`1d80bd866` integrates known coverage; it cannot infer the
normal field from a dark accepted colour. Conversely this bit
cannot see a missing primitive, a changing lit lobe or a time
gap. A general continuous reconstruction needs both visibility
and shading information, not one universal edge flag.

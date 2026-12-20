# Most blocked rim sites have real extra layers; only the wave can precede the ball

**Keep depth order, not an opaque rejection mask or a uniform attenuation.**
Of 255 refused sampled cuts, 248 have a directly witnessed foreign first
hit. Only four of those first witnesses are opaque, and even those are
on rays that miss the sphere. On f31–32 the **leading** layer on a
sphere ray is either absent or one wave crossing. Which case applies can
be decided from the projected outer row of the wave mesh. The rest of
the scene still matters wherever the ball is absent. This does not turn
the declined area errors into RGB errors.

Coordinator :363, eng2 CPU: **PASS**. Joint source and recipe
`13ff03c36d7f39e48cf8c19213d97c19d7574b80:docs/doperpowers/ledgers/2026-12-20-rim-census/README.md`;
[gate.h](gate.h) identical to `d65789b30`.
Receipt `e57717232dea398d7afde44960236fed2e06eaf7:docs/doperpowers/ledgers/2026-12-20-rim-census.counts`,
candidate decisions and audits lines 3–18. Mesh-only W-3d at 320×180.

## What was refused

| Frame | Sampled cuts | Clear (needed leaves) | Stopped at bar / wave / torus | Witnessed first bar / wave / torus | Projected only / unresolved |
|---|---:|---:|---:|---:|---:|
| 30 | 199 | 95 (47) | 4 / 76 / 24 | 4 / 75 / 22 | 0 / 3 |
| 31 | 194 | 111 (43) | 0 / 64 / 19 | 0 / 64 / 17 | 1 / 1 |
| 32 | 183 | 115 (35) | 0 / 51 / 17 | 0 / 50 / 16 | 0 / 2 |
| Total | 576 | 321 (125) | 4 / 191 / 60 | 4 / 189 / 55 | 1 / 6 |

* Stop = **first inconclusive draw in draw order**, not closest depth.
  All 60 stops at 7 already excluded wave 6 over the entire square
  and shutter. No failures of the finite floor test. The audit reports
  the first found direct foreground witness per pixel-frame, not
  all hits, not necessarily at the earliest time and not necessarily
  with ball behind. Of 248, 239 had at least one such R15 lane; nine
  needed other probes through clipped polygons. Projection without a
  foreign first hit may just mean a surface behind opaque coverage.
  No-hit probes cannot clear a refusal.
* Draws 3, 6 and 7 are the green bar, wave and torus, opacity 1,
  float(.45) and .5. The bar accounts for all four stops at 3:
  a witnessed 3 cannot have passed draw 3. By the same argument at
  least 189 of 191 wave stops really have a wave-first ray. On f31–32
  that's **114 of 115**, not evidence for 114 fully covered squares.
  At f31 (190,122) opening lane 2 the wave at depth 5.071920698
  precedes sphere 5.38161014. All three old f32 positives passed.
* 20 of the 596 rim pixel-frames were not sampled cuts; 13 stayed
  fixed and seven lacked isolated truth. Separately, 685 extra guard
  queries (misses and adjacent-only sites) passed 394. Don't add those
  to candidate work or to recovered sites. Of 731 adjacent pairs 405
  scored, 306 lost both ends and 20 only the earlier end. At f31→32
  that split was 215 scored, 137 both lost and eight earlier lost.
  The 2.72766 remaining peak at (202,136) belongs to two clear,
  inactive endpoints; a looser visibility gate cannot fix it.

The gate uses the [swept box bounds](../2026-12-20-axis-predepth/sweep.h)
on every non-floor, non-ball draw even behind opaque sphere hits.
In a leaf, a separating nonnegative combination of two pixel-cone
walls need only hold strictly outside at all six triangle endpoints
with the common curvature pad. The same combination bounds every
intermediate vertex by linearity, then every point by convexity.
No matching contour identity is needed.

Candidate bill: 37,808 boxes, 118,420 support pairs, 36,824 plane
transforms. 2,399 overlapping leaves required 10,688 triangle tests
(256,512 endpoint vertex/wall values), 8,295 corner-axis attempts,
3,528 oblique exclusions. Declining at the first overlapping leaf
would have left only **196** clear. Extra queries, lane stacks,
projection clips, reference light and neighbouring sites are separate
controls. These are not timings.

## Why a prefix is possible on f31–32

These are bounds on the pinned [generator](../../../../perf/tools/w3d/src/w3d.cpp)
and float-narrowed meshes, **not** additional measured counts.
All angles here are in degrees except when differentiating.

On f30–32 the sphere and eye both have Y>2.27. All other draws except
bar and wave have Y≤max(2.201,1.601√2,1.851,2.101)<2.27 apart from
the floor. The bar ends at Z=.04 and the sphere stays above .5. Thus
no non-wave layer precedes a sphere hit. A torus-first or bar-first
ray needs a different **background**, not a dimmer sphere.

Write H(X,Y) for the actual piecewise-linear wave. On the region
−1.4≤X≤.45, 1.15≤Y≤3 its vertex formula and float rounding imply

    H ≥ 1.199999 − .525 max(X,0).

Indeed cos(1.5Y)<0 even one grid pitch farther down, sin(1.5X)
has the sign of X here, and X=0 is a grid line. The affine bound on
each side therefore survives triangle interpolation. On f31–32 the
sphere centre has X≤−.136, Y≥2.577, Z≤.869. For radius .300001
the entire sphere has Z<1.17 and Z+.525X<1.14, strictly below H.

### Extend the test to the uncovered part of any rim square

Take any square containing a projected sphere point at **some** time
in that exposure. For all rays of that square throughout the same
exposure use u=x−160, v=y−90, focal length F in (247,248), d=√60.25,
c,s the cosine and sine of camera azimuth θ in [81.5°,83.75°].
Let U=7.5F−2v, r=d·u/U. At world ordinate Y:

    k=(c+sr)/(s−rc),   m=(2F+7.5v)/(U(s−rc))
    X=7.5c−(7.5s−Y)k = Yc/s−(7.5s−Y)r/[s(s−rc)]
    Z=3.2−(7.5s−Y)m.

The sphere centre in camera coordinates has right component .45… .62,
down .939…1.04, depth 5.32…5.43 (relative azimuth 11.5°…13.75°).
Expand each by .300001, project and allow the full pixel:
5≤u≤47, 26≤v≤67. Thus r<.213, s−rc>.957, 0<k<.378,
.38<m<.61. On 1.15≤Y≤3, −1.4<X<.45; on 2.27≤Y≤3, X>−.94.

At Y=2.27 the ray through the original sphere point P has
Z≤Pz−.38(Py−2.27), X≤Px. Maximizing the two linear forms over
the ball gives Z<1.075 and Z+.525X<1.05 (radius factors
√(1+.38²) and √(1+.38²+.525²)). Across the square and shutter at
this Y, |ΔX|<.064, |ΔZ|<.04:

* Over one pixel per axis |Δr|<.0048; ∂k/∂r=1/(s−rc)².
  The v and u derivatives of m are (7.5+2sm)/[U(s−rc)] and
  m·c·d/[U(s−rc)]. Together their magnitudes sum to <.0058.
* At fixed raster coordinates ∂X/∂θ=−Y−7.5ck+(7.5s−Y)k²
  has magnitude <2.7; ∂Z/∂θ=−mX has magnitude <.61.
  The shutter spans π/240 radians.

So **every** ray is below H at Y=2.27. Towards smaller Y both X
and Z decrease, keeping it below until Y=1.15, where Z<.70,
below the global wave minimum. Towards larger Y up to 3, Z rises
faster than H: the mesh X slope is nonpositive and the Y slope
is <.35 (bound .525 sin(1.5(.45+6/512)) plus rounding, since
negative X gives a nonpositive Y slope). Each grid triangle takes
its two slopes from axis-aligned grid edges. Hence there is exactly
one wave crossing iff **Z(3)>H(X(3),3)**, with boundary ties left
undecided. This crossing is above Y=2.27 and before any other layer.
The projected outer grid row suffices for this binary test, not for
the wave's varying colour or the ordered background. Neither that
test nor the census provides a histogram of full versus partial
coverage. A [narrower full-prefix certificate](../2026-12-20-mixed-rim/gate.h)
uses direct interval bounds on the f31 patch.

### Why not assume the same order on f30?

At opening the actual sphere vertex (longitude 0°, latitude 67.5°)
has X≈.1148, Y=2.6, Z≈1.1772. The wave there is near 1.156;
even the surrounding grid vertices are below 1.162. Sphere vertices
near the equator are below the wave, so the surfaces intersect.
At close, centre X<−.068 and Z<.885, giving max Z+.525X<1.19
and max Z<1.186. The intersection is not persistent. This proves
a **scene-level** order hazard, not its frequency on the f30 rim.
Retain a depth test there; no transfer of the f31 certificate.

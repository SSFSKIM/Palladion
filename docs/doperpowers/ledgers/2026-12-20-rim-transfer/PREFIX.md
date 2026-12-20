# A row of the mesh decides wave presence, not colour

[gate.h](gate.h) is for the 13-draw 320×180 W-3d mesh at f31 and
f32. It applies on **both ends** of the 360-pixel union: each square
has some sphere point at some time in at least one of the exposures.
The candidate needs only its own sampled cuts. A reference-only square
must not be added to discovery. Neither the raster bounds alone nor
a previous triangle identity would establish this domain. In particular
the wave and sphere intersect at f30 opening.

## Why one leading layer, including on the exposed background

Use world ordinate Y along a ray, u=x−160, v=y−90 for absolute
raster x,y. Let c,s be cosine and sine of camera azimuth θ in
[81.5°,83.75°], F the focal length in (247,248), d=√60.25,
U=7.5F−2v, r=d·u/U. Direct substitution into the camera gives

    k=(c+sr)/(s−rc)                  m=(2F+7.5v)/(U(s−rc))
    X=7.5c−(7.5s−Y)k                 Z=3.2−(7.5s−Y)m.

The centre's right/down/depth coordinates are in [.45,.62],
[.939,1.04], [5.32,5.43] by the [generator](../../../../perf/tools/w3d/src/w3d.cpp)
(relative azimuth 11.5° to 13.75°). Inflate each by the narrowed
sphere radius bound .300001, project and include the whole pixel.
Thus 5≤u≤47 and 26≤v≤67. Here r<.213, s−rc>.957, 0<k<.378,
.38<m<.61. Since X=Yc/s−(7.5s−Y)r/[s(s−rc)], on 1.15≤Y≤3
we have −1.4<X<.45, and above Y=2.27 we have X>−.94.

At Y=2.27 consider first the ray through the anchoring sphere point
P. There Z≤Pz−.38(Py−2.27) and X≤Px. The ball centre satisfies
Z≤.869, Y≥2.577, X≤−.136. Maximizing the linear forms over the
ball gives Z<1.075 and Z+.525X<1.05 (radius factors √(1+.38²)
and √(1+.38²+.525²)). Now allow any ray in that square in **either**
exposure, angular distance ≤π/80 in radians:

* At fixed angle, |Δr|<.0048 and ∂k/∂r=1/(s−rc)². The sum of
  absolute partials of m in u,v is (m·c·d+7.5+2sm)/[U(s−rc)]<.0058.
* At fixed raster coordinates, |∂X/∂θ|=|−Y−7.5ck+(7.5s−Y)k²|<2.7
  and |∂Z/∂θ|=|mX|<.61 at Y=2.27. Combining the two variations
  gives |ΔX|<.134 and |ΔZ|<.055, so Z<1.13 and Z+.525X<1.176.

Write H for the actual triangle mesh of draw 6. On the above X,Y
box it obeys H≥1.199999−.525 max(X,0) from the sampled sinusoid:
cos(1.5Y)<0, sin(1.5X) has the sign of X, X=0 is a grid line.
The bounds allow one extra mesh pitch at outer vertices and float
narrowing. Thus rays are below the graph at Y=2.27. As Y decreases
both X and Z decrease and this remains true down to Y=1.15, where
Z<.71, below the global wave minimum.

For Y from 2.27 up to 3, H increases more slowly along the ray
than Z. Each grid triangle takes its slopes from axis-aligned
edges. The X slope is nonpositive and the Y slope <.35 (for
positive X bound by .525 sin(1.5(.45+6/512)) plus rounding, for
negative X it is nonpositive). Thus exactly one crossing occurs
when Z(3)>H(X(3),3), none when smaller. The wave precedes all
other hits: only the floor, green bar and sphere besides it reach
Y≥2.27 (even the rotating saddle has Y≤1.601√2). The first two
have Z≤.041. The sphere has Z<1.17 and Z+.525X<1.14 everywhere,
also strictly below the graph. It has Y>2.27, so if hit, it is
the first opaque endpoint with no other intervening surface.

## Work per pose

At Y=3 the height decreases with X. Both X and Z decrease across
the square rightwards and downwards. Thus upper left maximizes
Z−H and lower right minimizes it; one or two corner tests suffice
unless the sign changes. At fixed pose the square spans at most
4.463×.0048/.957² < 2×6/512 in X, so intersects at most three
outer-row segments. This bound is **not** for an entire exposure.

In each such strip multiply by the positive denominator −ray.y.
Both strip sides and the height test become affine in pixel-local
coordinates. Clipping produces convex positive-winding polygons
with disjoint interiors; boundary ties have zero area, not a rule
for discrete depth ties. Empty means dry, a single unit square
means full. Count corner segment reads and the additional reads,
half-plane distances, crossings and output vertices for partials.
Container costs and subsequent sphere intersections are extra.
Domain violations and lost nonempty regions stop the witness rather
than silently manufacturing a dry pixel.

The earlier full-wave witness (`06e979b20:docs/doperpowers/ledgers/2026-12-20-mixed-rim.counts`)
had nine full sites and no paid partial. Its separate opening
control (190,127) ends on the sphere at both lanes 0 and 3 but
only lane 0 sees the wave. It checks sign and orientation here
without entering the census. The full-wave result cannot tell us
the gains from resolving partials. Independent wet/ball/joint
moments must agree before judging colour. Background order changes
can still defeat a centroid even with exact prefix area.

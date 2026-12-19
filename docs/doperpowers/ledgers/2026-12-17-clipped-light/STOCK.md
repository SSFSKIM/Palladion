# Is the between-pose catastrophe the stock W-3d problem?

**Not for exact mirror alignment on a continuously visible grid
cell.** Under the source motion, if the same fixed ray at the
preceding left pose still hits that cell on the same side, it
retains **more than half** the direct specular term at alignment.
This covers both triangles of one parametric quad. It is not a
claim about a whole draw, accuracy of the shutter mean, or a
licence to reuse a sampled colour.

Source `60a36a37b:perf/tools/w3d/src/w3d.cpp` lines 91–161, 241–294,
357–429 and default Options in `perf/tools/w3d/include/palladion/perf/w3d.h`.
Ideal continuous version of those equations; fixed screen coordinate
at an actual intersection inside the primitive, not an extrapolated
attribute outside it. Mesh draws, original lamp, no visibility loss
or changing attenuation included in the *per-hit* comparison.
[Shader and film context](SWEEP.md). No claim of native arithmetic.

## Why the grazing example cannot transfer directly

At 60 fps over half a frame with eight left poses, a hit is at most
1/960 second after its preceding pose. At fixed screen position V
rotates about vertical by at most v=π/1920 radians. The view
elevation is bounded below by

    atan(2/7.5) − atan(tan(20°) √(1+(16/9)²)) > −.379.

The second angle encloses even a corner ray. Lamp elevation
atan(.85/.5) > 1.039. Hence V·H = |V+L|/2 ≥ sin((1.039−.379)/2)
> .324 throughout the sweep. Normalizing V+L amplifies angular
travel by at most 1/(2×.324), so H moves < .00253 radian.
This bound uses the *whole* path, not just the endpoint chord.
An edit to lamp direction can invalidate it.

## How far can N move?

Within a grid cell the diameter of the four unit vertex normals
bounds the angular change of any two normalized positive interpolants
of them. Their unnormalized convex combinations have dot at least
the smallest vertex-pair dot, positive here, and lengths at most
one. Add solid rotation, not translation. Conservative radians:

| draw | cell diameter upper | solid rotation upper per pose gap |
|---|---:|---:|
| floor, box face, pane | 0 | 0 |
| opaque sphere 96×48 | .09257 | 0 |
| wave | .01306 | 0 |
| torus 384×192 | .03659 | .00982 |
| saddle | .00884 | .00066 |
| translucent sphere 256×128 | .03472 | 0 |
| twisted band | .03898 | .00197 |
| bowl | .02267 | 0 |

Sphere and torus normals are longitude/latitude parametrizations;
path length along the parameter diagonal is at most the Euclidean
diagonal in radians. The torus traverses a full 2π in each coordinate,
the spheres π in latitude. For a height graph the normalized
(−gradient,1) has angular speed at most the gradient's speed.
The wave Hessian eigenvalues have magnitude ≤ .35×1.5² via the
sine addition formulas; the saddle bound is .5. Multiply by the
xy cell diagonal. Bowl gradient speed ≤ .4 times planar speed;
the polar diagonal length is bounded by hypot(2.2/128,2.2×2π/256).

On the twisted band, with s,w from the generator and A=1+w cos(s/2),
the raw normal in the cylindrical basis is
(A sin(s/2), w/2, −A cos(s/2)). Its length is at least A ≥ .65.
The s speed after normalization is ≤ 1+.5+.175/.65 (basis spin,
half-angle, change of A). The w speed is at most .5/.65² by
differentiating atan((w/2)/A). Multiply by the two step widths
2π/512 and .7/48 and add. This does not carry across a seam flip.

## From angular travel to actual projected GGX

Suppose N=H at the missed time, and write h=V·H there. Then
N·V=N·L=h. At the preceding left pose, angle(N,H) ≤ d and both
cosines are in [h−d,h+d], with d=.050 for all but the opaque
sphere, .096 there. These round up the table plus H or V travel.
Neither Smith guard applies. Put a=max(.002,roughness²), k=a²,
b=1−k. Relative to the alignment value:

* D ratio ≥ [1+(b/k) sin² d]⁻²: >.738 at a=.1225, d=.050;
  >.772 at a=.25, d=.096. Larger roughness only raises the bound.
* F ratio > .979. All draws are dielectric; F≥.04, Schlick slope
  magnitude ≤ 4.8(1−.324)⁴, and V·H changes by at most v/2.
* Write A(x)=√(k+b x²), n=N·V, l=N·L. Projected Smith is
  .5/[A(n)+n A(l)/l]. Relative to alignment its denominator
  grows by at most

      (1+u) [1+√(1+e((1−u)⁻²−1))] / 2,
      u=d/.324,  e=k/(k+b h²).

  Indeed A(n) ≤ (1+u) A(h); the second term uses n ≤ (1+u)h
  and A(l)/l decreasing for l≥(1−u)h. Use e≤1 for d=.050,
  e<.389 for the .25 sphere. Visibility ratios exceed .793 and
  .706 respectively.

The product exceeds .57 or .53 respectively, per colour channel.
The fixed source intensity cancels. A secondary peak **without**
perfect alignment, multiple changing layers, or a pixel moving
across cells is not covered. Nor is the converse true: an
observed common cell at eight poses does not prove continuous
membership. Establishing membership is itself visibility work.

## Decision from the archive

The only diff of the archived W-3d generator against this pin
is the typesetter entry point, not mesh motion or illumination.
The [CPU survey](../2026-12-17-shot-ggx/survey.txt) at f17 had
10,113 literal one-triangle-stack pixels, maximum .002029 code
disagreement from an endpoint GGX correction. Of 20,494 pixels
keeping only the draw/facing stack, 124 exceeded one code of
that disagreement. At (149,73) the dense reference retained the
stack but not the triangle, normal chord .208684, specular-only
effect 3.440 codes; spatial substitution changed it by 3.198
and temporal by .241. These are different comparisons, not
additive losses. See [selection limits](../2026-12-17-shot-ggx/README.md).
The sample classification is weaker than the hypothesis above.

**Do not add a standalone glint detector to stock W-3d.** A
sharp edited shot with motion bounds is a better candidate. For
the stock case first preserve actual interpolation locations across
changing cells and visibility. The analytic exclusion costs no
per-pose shading, but applying it dynamically would require proving
ray/cell continuity or bounding the union of possible normals;
storing only draw IDs does neither. The reusable test for a future
consumer is a three-way split: known same-cell hits, changing faces
on a stable sheet, and failed visibility. Keep the existing dense
controls and charge membership discovery, not just flagged shades.

# Which pixels must actually see a card proxy?

A follow-up to [the affine counterexamples](../2026-12-17-card-support/README.md).
The relevant input is the **linearized** inverse footprint at the
pixel centre: positive K6.h coverage does not imply positive exact
projected overlap of the square with that pixel. Test the filter's
support, not the true polygon as its proxy. This is a private CPU
geometry comparison, not a rendering change.

[Probe](projective.cpp) 6dc4fb056, [observations](observed.txt) run
at 55a974fbc (same probe). In a permitted Linux checkout:
`bash docs/doperpowers/ledgers/2026-12-17-card-projective/run.sh`.

**Guaranteeing a launch is not enough.** All three support predicates
(centre, any, owner) avoided a zero-lane mask on every positive pixel
but each still produced partial masks. A specific owner, followed by
four independent depth tests, can reduce duplicate work. For the
existing mask intersection use the **four** bound instead.

| case | positive | stock no launch / partial | centre partial | any partial | owner missing lane 0 | four partial |
|---|---:|---:|---:|---:|---:|---:|
| tiny | 121 | 33 / 88 | 96 | 112 | 0 | 0 |
| shear | 1,437 | 36 / 1,318 | 642 | 924 | 0 | 0 |
| moderate | 8,541 | 0 / 0 | 975 | 1,386 | 0 | 0 |
| tilting | 16,460 | 0 / 11 | 896 | 1,668 | 0 | 0 |

The any arm also missed the *centre* of 172 positive tilting pixels
despite always launching. The centre arm missed lane zero on 235.
The owner arm emitted 16,460 nonempty records, one per positive pixel,
with 17,367 filter evaluations in 20,335 triangle launches. Any spent
19,448 evaluations, four 22,753 and stock 28,530. On shear, four
needed **9,277** evaluations vs 2,461 stock, 2,363 owner (5,587
launches) and 2,025 one-owner rectangle. Do not assume that tighter
correct support reduces work over a clipped baseline.

The moderate and tilting radii were .503953 and .521646 pixels; the
linearized footprint differed from true projected square area by up to
.001569 and .005546 respectively. The grazing map had W≥.8 over the
shape but minimum inverse D=−48.6 over the viewport centres. The
other two refusals had minimum forward W=.00012207 and −.05; the
logged D=1e30 is the unvisited sentinel, not an estimate. No paid
fallback was run. A real selector must retain a defined fallback and
price the frequency of these refusals over real poses.

## From a tangent to a finite screen bound

Let the forward homography on the local unit box be
p = c + B u / (1 + k·u). Write z = B⁻¹(p−c), D = 1−k·z.
Then the inverse is L(p) = z/D and its derivative is J. On the
screen D has constant gradient g. A nonzero linearized footprint
requires some t in [−½,½]² for which u = L(p)+Jt lies in the box.
For any λ whose denominator is positive,

    L(p+λt) = L(p) + λ D(p) Jt / (D(p) + λ g·t).

Thus the ink point projects to p+λt, where λ = D(p)/(D(p)−g·t).
With h = (|g.x|+|g.y|)/2 and the minimum of D over viewport pixel
centres m > h, each component of that displacement is bounded by
r = ½ / (1−h/m). For affine views r = ½.

The candidate uses extrema of the projected control quad translated
by a square of radius r (and sample offsets where required), not the
lengths of its sides. Inverse-project the extreme points, then enclose
them in a local axis-aligned box. Under positive denominators both
projective maps preserve straight segments and convexity. The local
box therefore covers the entire required screen envelope. This is
conservative; the extra corner area and a bound taken over a whole
viewport can be expensive. 1/128 pixel extra in the test allows for
the modeled nearest 1/256 vertex snap; no general GPU precision claim.

**Refuse** on an unstable or singular map. The test uses well-conditioned
positive-determinant B, forward W normalized to 1 at the shape origin.
Check W≥2⁻¹⁰ on the local box (and proposed expansions), m>h+10⁻⁶,
D>10⁻⁶ at the expanded screen extremes, and positive orientation of
each snapped quad. The latter is a fixture guard on the full comparison.
The grazing case crosses the inverse horizon; two additional cases
approach and cross the camera plane itself. Never set an arbitrary
small pad in lieu of these refusals. Production would also have to
account for clip/depth planes, W normalization, rounding and mirrored
axes. No guarantee for a proxy cut by clipping or for changed MSAA sites.

**Relevance to the actual orbit (analytic, not a replay).** In
[W-3d](../../../../perf/tools/w3d/src/w3d.cpp) all nine vertical
billboards face the horizontal camera direction; even the sphere's
label translates without changing this relation. Let y be measured
downward from centre, H the image height, f = H/(2 tan 20°). The
horizontal inward component of a camera ray is proportional to
7.5 − 2y/f (eye radius 7.5, eye-to-target height 2). Each plane
normal is radial, and every anchor's horizontal radius is below 3.7.
So the inverse denominator is proportional to that same quantity
with positive scale. Over the viewport the ratio h/m is bounded by
2 tan(20°) / [H (7.5 − 2 tan(20°))]. The required radii are at most
.500299, .500050 and .500025 at heights 180, 1080 and 2160. Thus
the inverse horizon guard itself need not exclude these poses. This
does **not** certify finite projected glyph boxes, native matrix
roundings, clipping or forward W on the expanded quads.

## What the six paths guarantee

For a positive scalar filter value, measured independently by mapping
the pixel's four corners through L(p)+Jt and clipping to the unit box:

* **0 stock:** scalar 1.5/min side length, limited to half the local
  size. Each test uses one pose at a time, no shared shutter maxima.
* **1 centre:** radius r, hence the centre belongs to the proxy.
  The device does not sample there. Do not interpret centre membership
  as a full mask.
* **2 owner:** translate the required region by the offset of sample
  zero. Only its triangle evaluates the area, even at the internal
  diagonal. As in the affine trial, use the true card map and all
  four visibility tests, not the proxy's partial mask, for colour.
* **3 four:** include all four sample translations before inverse
  projection. Either triangle may emit a partial mask; their union must
  contain **all four** lanes. This is the only local-box arm that can
  rely on the current intersection with the geometric coverage mask.
* **4 rectangle:** quantize the centre envelope to complete pixel
  rectangles and gate to one owner. A screen proxy, not interpolated
  geometry. It needs the actual card's depth and map by other means.
* **5 any:** reduce r to r−⅛. Each quadrant of the standard four
  positions has a sample whose two offset magnitudes lie in [⅛,⅜].
  Choose the quadrant of the ink point relative to the pixel centre:
  each coordinate differs by at most max(⅜,r−⅛) = r−⅛. Some sample
  must launch, not a specific one. This is not a licence to intersect
  with that partial mask or broadcast a double contribution. Both
  triangles can launch and neither knows the other's coverage.

Counters: 64 translations on a 64×64 viewport; standard sample points,
outer edges closed, internal diagonal single owner. `launches` counts
triangles with any sampled coverage, `filters` those performing the area
test, `nonempty` those with positive area after the 2⁻¹⁴ low snap.
Remaining counts concern pixels of positive filtered area: missing
centre, no sample, one to three lanes, missing sample zero. They describe
**raw** proxy coverage before any ownership or opaque tests. No device
execution or whole-frame timing.

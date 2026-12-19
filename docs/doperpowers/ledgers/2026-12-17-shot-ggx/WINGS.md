# A changing lit material that does not need a per-hit selector

**Use the known floor response, not a test for equal sampled colours.**
For W-3d mesh-only lower side regions, 48 scalar lighting evaluations
per frame plus interpolation suffice for an analytic error below one
continuous display code at either resolution. This is a different
quality estimator, *not* byte equivalence. A stricter alternative
certifies identical final bytes only away from rounding boundaries
and otherwise runs the reference. The benefit requires actually
eliminating earlier shading work; adding this at the end does not.

## Scope and population

Use cinematic-rendering's geometric certificate
`f09ba1eac:cpp/render/view3d/tests/placement/outlines/floor_wings.md`,
row data `ba4aa27de` in the same directory, and the ideal camera and
mesh lighting of [the archived study](README.md). Fixed 13-mesh
shot at 320k × 180k for k=1 or 6. No aperture, cards, overlays,
new occluders or lamp changes. The mask proves unbroken opaque
floor ownership over full pixel squares and the continuous
half-frame shutter; it does not require a single triangle.
For example f17 (0,176) changes grid cells in all four lanes.
Row lengths define certified pixels, **not** licence to replace
all pixels in a bounding rectangle.

| meshes only | 320 | 1920 |
|---|---:|---:|
| every frame lower bound | 2,898 | 109,234 |
| f17 | 7,789 | 285,039 |
| f31 | 5,559 | 205,303 |
| f51 | 7,247 | 265,760 |
| f83 | 7,014 | 257,048 |

That proof also gives an important extension domain. Throughout
rows [114k,180k], even **behind** other objects, evaluate a virtual
floor at the ray intersection. Vertical eye cosine z is in
[.294,.573], all intersections inside the floor. An anchor behind
an object is a hypothetical **floor** shade, never a read of that
object's displayed colour. This permits a simple grid independent
of irregular row ends. Use it only at the certified output sites.

## Reduce the lighting to one scalar

Equations of `60a36a37b:shaders/tier1/tier1_geometry.slang:39–95`
and `perf/tools/w3d/src/w3d.cpp:241–247,388–415`, in real arithmetic
with pre-exposure 1. N=+Z, V unit eye ray, L=normalize(.4,−.3,.85),
l=L.z, H=normalize(V+L), w=V·H=|V+L|/2, h=H.z.
Roughness .90, dielectric, neutral .18, no emission. Write

    a=.81, b=1−a², A(z)=√(a²+b z²), c=.18 l/π
    P=.5/[A(z)+z A(l)/l], D=a²/[π (1−b h²)²], U=P D
    F=.04+.96(1−w)⁵,    τ=c+F(U−c)
    X=(.08,.09,.11) × .2128 + (3,2.91,2.76) τ.

P includes the projected cosine. X is RGB scene light; factor
only in this real model, not by reordering native arithmetic.
For z∈[.29,.58], w≥.61 by V·L ≥ zl−√(1−z²)√(1−l²).
The guards are inactive, P D < .214, .049<c<.0494,
F<.049, |U−c|<.165 and .046<τ<.058. The last lower bound
uses U≥0. Hence X is inside [.14,.22] and the component
spread is <.008 (substitute the two endpoints of τ).

## Curvature certificate

For any single normalized image coordinate (pixels divided by
focal length) or camera azimuth θ in radians, primes below mean
derivatives in that one coordinate. We use

    |X′′|∞ ≤ .68,          |∂X/∂θ|∞ ≤ .036.

Derivation, with slack for the analytic constants:

* V is a normalized affine ray with pre-normalization length ≥1,
  or moves by an axial rotation. Thus |V′|≤1, |V′′|≤1.16.
  The second directional derivative of normalization along a
  unit direction at radius r has norm
  √((1−t²)(1+3t²))/r² ≤ (2/√3)/r² for radial cosine t.
  Applying the chain rule to H, radius 2w≥1.22, gives
  |H′|≤.82 and |H′′|≤1.74. Differentiating w²=(1+V·L)/2
  gives |w′|≤.410, |w′′|≤.752. Thus |F′|≤.046,
  |F′′|≤.277 using |F_w|≤.112 and |F_ww|≤1.14.
* A′ with respect to z has magnitude ≤.247 and A″≤.425;
  A(l)/l<1.108 and the denominator of P before its .5
  numerator exceeds 1.148. Differentiating the reciprocal
  gives |P′|/P≤1.20 and |P′′|/P≤4.65.
* Put q=1−b h², b/q≤.525. Since H′ is tangent,
  |h h′|≤|H′|/2. Then |D′|/D≤.862 and

      |D′′|/D ≤ 24(b/q)²(h h′)² + 4(b/q)(h′²+|h h′′|) < 6.20.

  Thus |U′|≤.442, |U′′|≤2.77. Use
  3(.049×2.77 + 2×.046×.442 + .165×.277) < .68.
* For rotation only, z and P are constant. Since horizontal
  lamp magnitude is <.508, |w′|≤.508/(4×.61)<.209,
  and h=(z+l)/(2w). Therefore |D′|/D≤2.1×.209/.61.
  The product rule gives |∂X/∂θ|∞ ≤
  3(.049×.214×2.1×.209/.61 + .165×.112×.209) < .036.

## The film matters

Here is a reproducible Lipschitz bound for this material, including
the signed colour matrices. In [film.h](film.h) use the repository
tables (`cpp/render/frame/colour/agx.ocio`, `agx_contrast.spi1d`,
`make_agx_contrast.py`). For scene RGB in [.14,.22] with component
spread ≤.009, the change of unrounded 0–255 codes in max norm is
at most **600 times** the max scene change. The domain is convex;
this covers interpolants, averages, the half rounds below and their
connecting segments. It is not a bound for strongly coloured input.

Let R be the input primaries matrix, I the inset, O the inverse
of the listed outset-inverse matrix, Q=R⁻¹, Z=Q O. Matrix norms
are maximum absolute row sum, off means that sum without diagonal.
Directly from the config:

    I,R positive row sums ≈1;  ||O||<1.51, ||Q||<2.33,
    off(Q)<.67, off(Z)<.97, ||Z I R||<1.021.

Row sums differ from one only at coefficient precision (slack
below). Let B be the diagonal derivative of the contrast lookup
after log normalization, and A the diagonal derivative of the
subsequent 2.2 power after O. On this box:

1. LUT indices run from 2391.83 to 2553.67, contrast between
   .451 and .534. On every intervening linear segment the slope
   in the normalized log coordinate lies in [2,2.09]. To check,
   expand the generator polynomial at .6: coefficients in
   ascending powers of (x−.6) are .484669864, 2.04545248,
   .3293744, −7.90576, −1.8076, 19.1144, 2.998, −17.86.
   Bound its derivative for |x−.6|≤.024, including both knots
   of every segment, plus 4095×1e−9 for table rounding.
   Therefore ||B||<1.31 and spread(B)<.142: use
   (.09/.14 + 2.09×.009/.14²)/(16.499999 ln 2).
2. After O the values lie in [.429,.556], since its row sums
   are one and each negative row mass <.255. Their spread is
   ≤1.51×1.31×.009. Thus ||A||<1.09 and spread(A)<.043,
   by 2.64×.556^.2 times that spread. After the power and Q,
   each display-linear channel exceeds .14:
   .429^2.2 − .67×1.09×1.51×1.31×.009 > .14.
   The 255-scaled sRGB derivative is <355 there.
3. Avoid paying three unrelated matrix worst cases. For a diagonal
   A, ||Q A−A Q||≤off(Q) spread(A), and likewise for Z,B. Move
   A and B left in the derivative Q A O B I R to get the bound

       355 [1.09 (1.31×1.021 + .97×.142) + .67×.043×1.51×1.31] < 600.

   The same estimate holds piecewise across LUT knots; the map
   is continuous there. No assumption that AgX is componentwise
   monotone, or that a tiny error guarantees a matching byte.

## Two different consumers

**Quality alternative.** The largest named row widths are 106
and 660. Bound each wing by a 110k × 66k rectangle. Use 6×4
anchors at 22k spacing on its boundaries and interior, 48 for
both sides. At each anchor compute τ at the shutter midpoint
(k=4 of eight original left poses, using k here as pose index).
Bilinearly reconstruct τ at certified pixel centres, form X,
optionally round once to half before film.

Let f≥247.27k, shutter angle Θ=π/240. Bilinear interpolation
is two positive linear interpolations; their one-coordinate
errors add without a mixed derivative. The channel budgets are

    grid pitch p=22k:   .68 p²/(4 f²)      < .001346
    temporal midpoint:  .68 Θ²/24          < .00000486
    pixel centre:       .68/(12 f²)        < .00000093
    eight-left bias:    .036 Θ/16          < .00002946
    one half round:     2⁻¹⁴               < .00006104.

The midpoint and pixel bounds follow from integrating the second
order remainder; the left bias uses mean distance to the start
of an eighth. Half spacing is 2⁻¹³ in this entire range. Compared
to the real continuous spatiotemporal integral before film, the
grid, midpoint, pixel and one half allowance give **<.85 code**.
Against a reference that rounds each left-pose centre to half
and averages them, use grid, midpoint, left bias and two half
allowances instead: **<.91 code**. All lanes agree at a centre;
one run, W=1. These bounds allow a rounded difference of one.
They do not price float view, interpolation or native shader error.

**Terminal-byte certificate.** On a finer grid, pitch 7k, use at most
2×17×11=374 scalar anchors and keep τ unrounded. Bin [ .046,.058 ]
uniformly into 1,024 cells. At each bin centre compute the film
for its X once. For **any** reconstructed scalar in that bin the
reference eight-left half-averaged code lies within

    600 [.68 (7k)²/(4 f²) + .68 Θ²/24 + .036 Θ/16
         + 2⁻¹⁴ + 3×.012/2048] < .150 code

per channel of the bin-centre code. If every open rounding boundary
is farther than .150, return that RGB8 exactly for this model;
otherwise decline to full evaluation. Use strict separation even
at ties. A 4,096-byte table can pack RGB and admission. It needs
revalidation when coefficients or film change. If an approximate
scalar can choose a neighbouring bin, certify its actual interval
or decline. This certifies **only the terminal pixel**, not an
intermediate, overlay interaction or render key. Admission rates
for this grid have not been measured.

### A check against actual archived brightness

In [the stock backdrop records](../2026-12-17-stock-backdrop/backdrop.txt)
ignore overlays as in that study. The universal wings include f22
(64,174) since the row admits 68 pixels per side. Its unrounded
opening centre is (126.670959,125.911751,124.998690). Even the
looser **one opening shade** radius for the eight-left reference,

    600 [.036 Θ × 7/16 + 2⁻¹⁴] < .161,

clears the closest boundary (.170959): (127,126,125). This is
a check of scale for the common ideal lighting equations, not an
observation of the proposed table or native output. Conversely
f106 (278,174) starts with green 126.500586 and the archived
unrounded centre sequence crosses a byte boundary. Decline
there: even the unrounded pose colours cannot all be replayed
from the opening byte. This is not a claim about which side
the final half-averaged green falls on.

**Bill and decision.** At f31 the named wings have 44,472 or
1,642,424 pixel-poses before any elimination, not counts of
GPU shader calls. Charge the upstream cylinder and wave bounds
in the geometry proof, 264/1,584 bytes of per-frame row limits,
virtual ray and BRDF setup at the anchors, four scalar reads
and interpolation per output, film or table lookup, output
stores, and all unadmitted work. A fair strong fresh comparison
uses direct floor rays, no triangle traversal, hoisted lamp
constants and the same row bounds. No speedup follows from
the ratio of pixel-poses to anchors. Keep the coarse grid as a
quality comparison and the fine grid as a falsifiable byte
gate. Neither applies to uncertain ownership. This is a changing,
genuinely lit draw where a second per-hit stream is unnecessary
once the material and geometric domain are established.

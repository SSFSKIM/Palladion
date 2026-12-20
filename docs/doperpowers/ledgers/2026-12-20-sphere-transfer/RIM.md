# What changes on the image: a lower-rim witness

**At 320 f32 (181,148) the four-ray result should be visibly
darker along the lower edge of the luminous ball.** In the mesh
probe the prediction in nearest 8-bit RGB is (238,210,177) instead
of (242,217,185) for the 192-time square. It is a local difference,
not a just-noticeable threshold or a claim about the whole film.
The main effect is missing orange emitter area, not a change in
the highlight. This is the actual geometry and colour, including
AgX, not a black-and-white matte or a linear scaling of the mask.

Independent analytic prediction from the [isolation and camera](README.md),
`bd631bd94:cpp/render/view3d/tests/placement/silhouette/balanced.txt`
and the original lamp and film. The archived coverage record at
this point gives .5 R15 fixed, .6455469771 R15 area, .6449334526
M192 area. The earlier 91ac35e04 sparse result verifies geometry
on those R15 poses; it did not measure their colours. The bound
below does not replace the separate **lit** test at (174,138).

## Why more times do not restore the lost coverage

In a world basis rotating with the eye let C be the centre relative
to the eye and V the unit direction opposite the ray. Then
B=−(I−VVᵀ)C, d=|B|. For fixed raster location V is constant in
this basis. C has horizontal orbit radius 2.6, relative azimuth
13°+.75°u and vertical oscillation .3 sin(192°+3°u) plus constant.
Hence |C′|<.03749 and |C″|<.000936. At the four fixed locations:

| Lane | d at open | (d²)′ at open | d at close |
|---|---:|---:|---:|
| 0 | .288291 | .002599 | .294785 |
| 1 | .288783 | .001814 | .293935 |
| 2 | .300215 | .002768 | .306738 |
| 3 | .300668 | .001984 | .305904 |

Evaluate (d²)′=−2B·C′. Throughout, d<.339 by the speed bound,
so (d²)″≥−2d |C″|>−.000635. Every distance increases. The
first two stay inside the guaranteed .29966 inner ball and the
other two outside the .300001 outer ball. Even continuous time
therefore gives **.5** with those rays. The .64493345 target is
a measured box reference at M192, not an exact continuous integral.

## Why sphere light is constant over this cut

At pixel and shutter centre d=.296871, B·L=−.175392 and
V·L=.219156 with L=normalize(.4,−.3,.85). Across the pixel the
unit ray changes by ≤√.5/f<.00286, f the preview focal length.
The difference of two unit-direction projectors has operator
norm at most the direction difference. Thus B changes by at
most .01875 + 5.54×.00286 <.0346 in the rotating basis. The
lamp rotates by ≤.508π/480<.00333 there. Consequently d>.2622,
B·L<−.139 and V·L<.226. At any hit the absolute offset from
the closest line point is ≤sqrt(.300001²−.2622²)<.146.
The radial dot product with L is strictly negative, even after
normalization and float vertex errors. With the pinned shader
there is no positive direct or specular term. Sphere RGB is

    S = emission + (.08,.09,.11) × (.96 base + .04)
      = (6.07232, 2.43816, .41496) to within 2e−7,

using float emission (6,2.4,.4) and float base (.9,.4,.1).

## From a fraction to a code interval

Keep the floor's actual angular dependence, including for a virtual
complement centroid. Apply [the scalar GGX equations](../2026-12-17-shot-ggx/WINGS.md),
not that study's mask. View cosine z=.471508 at centre and
w=√((1+V·L)/2); the ray and rotation bounds above give
z∈[.468,.475], w∈[.778,.783]. For float .9 roughness and
float .18 base, take the product of P at high z with D at low z,
high w for the lower U; reverse for upper. This gives U between
.133554 and .136554. For the floor's scene RGB one obtains

    Lf ∈ [.17539,.17578] × [.17277,.17315] × [.16911,.16946].

The interval holds for the conditional mean under any partial
mask. For sphere mass m, bound mS+(1−m)Lf componentwise.
Both objects are opaque, so use weight one. Transform the intervals
using [film.h](../2026-12-17-shot-ggx/film.h), the exact
`cpp/render/frame/colour/agx.ocio` and `agx_contrast.spi1d`.
Initial matrices are positive. For the two inverse matrices use
the lower input for positive coefficients and upper for negative
coefficients to obtain each lower output, and conversely for upper.
LUT indices are 4095(log₂(x)+12.47393)/16.499999. The interpolation
uses the following pairs of consecutive knots in RGB order.

| m | Lower knot numbers | Red codes | Green codes | Blue codes |
|---|---|---|---|---|
| .5 | 3380,3229,2980 | 237.59–237.61 | 210.18–210.19 | 176.58–176.61 |
| .6455469771 | 3465,3311,3052 | 242.18–242.20 | 217.14–217.15 | 184.80–184.82 |
| .6449334526 | 3465,3311,3052 | 242.17–242.18 | 217.11–217.13 | 184.77–184.79 |

These intervals describe true floor means at the recorded masses.
The clipped spatial control instead integrates a full floor minus
a quadrature over the occluded part. To cover that subtraction
without assuming exact cancellation, expand each input endpoint
by m times the corresponding floor range. Even the maximum width
.00039 times m cannot affect the byte conclusion (interpolate
adjacent knots too if an endpoint leaves its segment). Byte
agreement here says nothing about the two lit pixels or native
rounding, interpolation rate or transparency.

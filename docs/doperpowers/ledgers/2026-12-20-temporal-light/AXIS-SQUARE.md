# Fixing time alone leaves green at 157 instead of at most 155

**At 320 f51 (109,174), even the 24,576-time four-ray result is
more than 1.47 green codes too bright for the full pixel.** The
[normal-edge correction](AXIS.md) can approach that four-ray
reference within .06 but must still be over 1.4 codes high on
green. This is a bound on the actual mesh, lit through the probe's
AgX film, not a conversion from coverage RMS to colour. No new
render. No claim about native raster samples, cards or overlays.

Cinematic-rendering's independent geometry argument at
`57614a20e:cpp/render/view3d/tests/placement/silhouette/axis-square.md`
bounds the **continuous square × shutter** measure of +Z top
by [.5159,.5359] and floor by [.000325,.000368]. The remainder
is −X or +Y: both normals point away from the light and have
identical ambient-only colour. That argument also rules out
other visible meshes. The four lanes have .58386701 top and
zero floor continuously. Integrating all visible draws correctly
in time is not the same as integrating over the square.

## Comparing like colours

From [the receipt](mixed.counts), measured M24576 green is
156.88013. The signed components there give R15 green 157.92525
and U8 green 159.48707. The continuous square bound below is
**150.50 < green < 155.40** in the same unrounded units.
Thus the R15 gap on green is >2.52, versus only 1.04512 when
measured against dense fixed rays. Even nearest-byte rounding
separates the four-ray reference (157) from the square (≤155).

The input to film is fully opaque, w=1. Write A for the green
bar's RGB ambient, D for its additional top light, B for lit
floor RGB. The correct scene mean is

    A + top_fraction × mean(D | top)
      + floor_fraction × (mean(B | floor) − A).

This uses conditional means, not a product of uncorrelated
coverage and mean lighting. It needs no assumption about which
times contribute the most top area or which points see floor.
The floor response is in [.14,.22] per channel by the angular
calculation in [WINGS](../2026-12-17-shot-ggx/WINGS.md); only
the lighting calculation is needed, not its clear-wing mask.

## Bounding the entire top, including unsampled regions

Use [the axis notation](AXIS.md). At the pixel and shutter
centre the unit view vector is (−.4800754,.6864645,.5461631)
and p=V·L=.06719952. These are ray directions even where a
hypothetical top would not be visible. At fixed time the maximum
change of V from pixel centre is ≤√.5/f <.00286 by normalization
of the affine ray (pre-normalization length ≥1). Camera rotation
preserves z, and the centre p changes at rate <.142 per radian:
its midpoint slope is −.13240, second derivative bounded by
the horizontal light magnitude .508, over ±π/480.

Therefore z∈[.54329,.54904] and the half-vector cosine
√((1+p)/2)∈[.7291,.7319]. Substituting the endpoints into
P, q, U, F from AXIS gives

    .43767 < P < .44188,        .12224 < q < .13603,
    .470 < U < .589,            .04132 < F < .04141.

For each channel c=base×Lz/π, D=E[c+F(U−c)] with U>c.
Use base=float(.1,.6,.1), E=(3,2.91,2.76) and
A=(.08,.09,.11)×(.96 base+.04). The mean is enclosed by
A+.5159 D_low and A+.5359 D_high+.000368×.22 per channel:

    R [.08164,.09247],  G [.32150,.33966],  B [.08006,.09003].

## Signed matrices matter

Use the exact matrices from `cpp/render/frame/colour/agx.ocio`
as in [film.h](../2026-12-17-shot-ggx/film.h). Both initial
matrices are positive. At the above scene endpoints the log LUT
indices, rounded **outwards** to whole knots, and the corresponding
contrast enclosures from `agx_contrast.spi1d` (first knot line 6)
are:

| component after inset | indices | contrast |
|---|---:|---:|
| 0 | 2463…2491 | .487667546… .501671037 |
| 1 | 2616…2639 | .564121736… .575531699 |
| 2 | 2346…2379 | .429623570… .445882714 |

The table increases on these intervals: the polynomial derivative
around .6 in WINGS is >1.9 for |x−.6|≤.045, including slack for
rounding. For the inverse outset use positive diagonal and negative
off-diagonal entries (each negative column is constant). Applying
the signed interval sums gives the three post-outset ranges

    [.47863,.49596],  [.57489,.59036],  [.40330,.42690].

Raise to 2.2 before the final primaries conversion. Its green
row is (−.12455047, 1.13289990, −.00834942) to eight decimals.
For the upper bound use low red and blue, high green; reverse
for the lower bound. Applying the increasing 255-scaled sRGB
transfer gives 150.51…155.39 to two decimals. The wider reported
interval allows for the shown coefficient precision.

**Consequence.** This site needs *spatial* coverage of lighting
regions, including the top/side boundary, even when the temporal
roots are known. The R15 square top fraction .52465432 from the
geometry study motivates that comparison. It is not itself a
measured RGB estimate or a licence to reuse one shade everywhere.

# Condition the backdrop, not the ink

[Analytical transfer and controls](transfer.h), private source
`4b61dc987`. Follows root I4 and `shaders/frame/composite_{3d,common}.slang`
in doubles for this opaque scene with constant display sky. Not a
packed-overlay test or a new sampling contract. NovaZeeke's Japanese
Classroom via Benedikt Bitterli (CC BY 3.0); retain the modification
notice at `01fd2283d:perf/c11/library/classroom/LICENSE.txt` and the
AgX notice with its tables.

## Same overlay, different backdrop estimates

Let I be the ink indicator, C its analytic area, p the ink opacity.
Every arm uses the same encoded premultiplied RGB, a = p C and four
ordered b values p I(sample). All colour poses have equal weight.
Opening 3D queries are a separate product and do not change the ink,
the colour quadrature or the run boundaries.

For any backdrop component X, including the scene-weighted edit
response, the continuous conditioned value for a < 1 is

    [∫outside X + (1−p) ∫inside X] / Z,   Z = 1−a.

Thus conditioned minus independent is −p Cov(I,X)/Z *before*
tone mapping. For a bright detail under the edge, increasing the
number of samples in the independent integral cannot recover this
covariance. A partial overlay still transmits some inside light.
The integrals use raw areas; divide by measured Z, including sky,
after checking it against analytic transmission. A nonzero cap with
no measured mass is an error, not a reason to substitute lanes.
For a = 1 the backdrop is irrelevant and the quotient unused.

The I4 point arm instead normalizes weights 1−b over the four lanes.
Only when their sum is zero does it use 1/4 each. Count this even
for opaque runs, but distinguish the subset where a < 1: *only*
then can this fallback enter the composite. Neither point nor area
uses the point-mask fraction as overlay coverage. Multiplying the
normalized radiance by Z again before the view would darken it twice.

## Maximal runs

Here each normalized step's Light has scene weight W = alpha and
weighted radiances S = base or edit. Its display term is
O = (1−W) sky. Sum across consecutive equal (o, a, b) records; do
not combine a returning state with an earlier one. No packing,
position tolerance or loss of b. For m steps, the run backdrop is

    B = mean(O) + (Σ W / m) AgX(Σ S / Σ W).

Skip the second term for zero weight. AgX gives display-linear
output limited to the display range. For 0 < a < 1, contribute
(m/8) dec(o + (1−a) enc(B)); clear uses B directly and opaque uses
dec(o) without reading the backdrop. Sum in display-linear space
and encode once to continuous 0–255 codes. For the edit, subtract
the two final results, rounding each separately for byte differences.
An aggregate uncovered exposure is not enough to reconstruct these
runs in general.

`Runs` retains one open state, sums, and closed display contributions.
`batch` independently finds boundaries backwards and sums explicit
sky weights before composition. Both share the view and transfer
curves; agreement tests the run logic, not the AgX implementation.
Work is per arm: seven adjacent comparisons per exposure; each
nonopaque run with positive W invokes one view for base and one for
edit. The printed stream size is the analytical joint base/edit
accumulator, not native storage. Geometry and shading are separate.

## Failure controls

- A white half-overlay gives codes 128 over uncovered black and
  255 over uncovered white. The independent 50:50 display backdrop
  gives 221 either way. This checks encoded blending, not AgX.
- Two bright target lanes and two dark lanes give target weight
  0 or 1 under complementary opaque masks, 1/3 with the bright
  pair half attenuated. A visible dark 1/4096 sliver hidden from
  every lane gives zero by area but 1/2 under uniform fallback.
- In A→B→A only b changes; the returning A sees different radiance.
  Reordering into A→A→B incorrectly pools dark and bright before
  the nonlinear view. Compare both the run count and displayed gap.
  Other controls cover clear, fully hidden, sky-only and mixed runs.

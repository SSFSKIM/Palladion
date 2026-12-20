# Integrate the bevel, not the decision rule

Private spatial fallback on the hard [glossy bevel](../2026-12-20-region-light/RESULT.md)
from `9640db7b8`. Same edited material, cameras, original eight
R15 positions, full sparse support and visibility guard. The target
is the same brute-force clipped spatial lighting integral at those
times. No new shutter samples, eligibility policy or fallback filter.

### What must be reproduced

* All 328 and 9,061 admitted pixel-frames including those with
  no top. Preserve the old per-pose-centre failures: 175 and
  1,613 sites over one code, peaks 71.98114 and 10.50294.
  Preserve the brute-force top evaluation counts and its spatial
  sensitivity. A missed partial is not a cheaper reconstruction.
* Check the projected quad independently against sparse discovery.
  Check the change-of-variables Jacobian by recovering each active
  top area **before** normalizing the lighting weights. Check that
  samples on each proposed section actually share one world-X
  coordinate. Add an off-centre synthetic section for which the
  perspective density is not constant.
* All fallback decisions are fixed before constructing the brute
  reference. Report the losses as well as wins, including cases
  where simpler isotropic integration is better. No quality gate
  selects among these controls using the answers.

## Reproduction

[Driver](bevel.cpp), [fallback and controls](sections.h). Same dependencies
as the [region trial](../2026-12-20-region-light/README.md), including
range.h and the AgX files, plus one extraction for its unchanged
reference. From the exact source root on a separately authorized CPU
lane, fresh private scratch:

```sh
d=docs/doperpowers/ledgers/2026-12-20-bevel-light
r=docs/doperpowers/ledgers/2026-12-20-region-light
a=docs/doperpowers/ledgers/2026-12-20-boundary-light
w=perf/tools/w3d/src/w3d.cpp
sed -n '22,76p;92,180p;374s/\[&\]/[]/;374,386p' "$w" > "$TMPDIR/geometry.inc"
sed -n '239,294p' "$w" > "$TMPDIR/draws.inc"
sed '/^int main()try/,$d' "$a/study.cpp" > "$TMPDIR/axis_control.inc"
sed '/^int main()try/,$d' "$r/trial.cpp" > "$TMPDIR/region_control.inc"
c++ -std=c++20 -O2 -fno-fast-math -ffp-contract=off -Wall -Wextra -Wpedantic \
  -I"$TMPDIR" -I"$a" -I"$r" "$d/bevel.cpp" -o "$TMPDIR/bevel"
"$TMPDIR/bevel"
```

No arguments, assertions enabled. The imported control contributes
the same guard, GGX, film and original reference code, not its
decision rules. No filter or decision variant selects a fallback
here. The whole guarded cohort takes each arm in turn. No native,
timing or continuous-time claim.

## Across the bevel, not along it

The shading normal is normalize(H + k T) with H and T fixed
orthogonal unit vectors and k = .16 X/e on the top, X in world
metres, e=float(.02). Thus **at fixed k the normal is constant**;
only view varies along a section. Use the original sparse region
areas. Reconstruct only top regions with area >1e−9. For a full
top the polygon is the square. Otherwise clip the top quad to
the pixel, without its same-normal internal triangle diagonal.
The brute reference instead clips the two front triangles.

Write R for the unnormalized ray, q=−Rz, h for eye height above
the top, C=.16/e. In local pixel coordinates

    k=C(eye.x + h Rx/q),     |∂x/∂k|= f q / (C h |right.x|).

q depends on y alone. k is a ratio of affine functions. Sort the
polygon vertices by k. Between consecutive distinct knots a level
line cuts two fixed polygon edges, so determine those edges once.
For an edge with endpoint values k₀,k₁ and q₀,q₁, interpolate the
screen location with

    t=(k−k₀)q₀ / [(k−k₀)q₀ + (k₁−k)q₁].

On the resulting chord from A to B the change-of-variables density
is proportional to q. Integrate that affine density analytically:
the section weight before constant Jacobian is
|yB−yA| (qA+qB)/2 and its weighted mean is at fraction
(qA+2qB)/(3(qA+qB)). Shade there, not at the centre of the pixel.
This is a quadrature approximation to view-dependent lighting,
not a claim of constant GGX across a chord.

In k use the positive three-node Gauss rule on each interval,
dividing it evenly if its width exceeds α=roughness²=.04, the
characteristic slope scale of the lobe. Neglect intervals <1e−13.
Normalize by the independently checked total and use the original
sparse mass in the resolve. This rule is for this rank-one normal
field, not a guarantee for a texture, two independent normal
gradients, shadows, grazing horizon cuts, or an ill-conditioned
projection. No precomputed lighting table.

## Cost and error controls

All candidates retain the previous per-pose virtual floor shade,
dark complement and area-weighted exposure before AgX. Only the
bevel integration changes:

* `centre`: old virtual pixel centre, even if it misses the top.
* `centroid`: true clipped area mean location.
* `pair`: two virtual samples at μ ± Σg/√(gᵀΣg), with μ and Σ
  the clipped polygon's exact screen centroid and covariance
  and g the centre-of-mass gradient of k. This matches projected
  variance and the corresponding cross moments, not curvature in
  the perpendicular direction. Collapse vanishing variance to μ.
* `fan3`: three quadratic-rule points per polygon fan triangle,
  a direct isotropic challenger. The pair and centroid controls
  share the moment arithmetic, not these lighting evaluations.
* `strip`: the section integral above. Charge vertex transforms
  and sorting, edge search, rational endpoint solves and density
  evaluation as well as the reported top lights. No light along
  the chord other than its representative.

The test also pays for the unchanged independent brute reference
and its control variants, which are not dependencies of any
reconstruction. `referenceTopHighLow` counts both bevel rates;
the higher rate alone is 4/5 of that total. Other reference
work includes the unedited floor and bar, old-top subtraction
and the unused companion fixture integrals in the shared
routine. The top quad is reprojected for clipping even though a
fused design could preserve those corners during discovery.

Report whole-cohort and lit-top-only errors. Signed adjacent
changes use the **intersection** of guarded discovered pixels
of successive frames, not unseen neighbours or a new support
test. Site RGB triples after the reference are signed errors.
Wins/losses compare peak channel errors to centre; a separate
worst loss compares strip to fan3. Quality is not determined
by a count of evaluations or by a controls PASS.

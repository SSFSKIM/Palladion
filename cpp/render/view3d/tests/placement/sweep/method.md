# Can a moving highlight be integrated once, not sampled at many times?

The earlier [ribbon](../surface/README.md) needed lighting invariant
in material coordinates. Here the direction changes within the exposure,
so that table is invalid. Try moving the *integration coordinates*, not
the stored radiance. Target one projected 2D patch under one directional
light; no claim of extracting such charts from arbitrary input.

The supplied chart is front-facing under orthographic projection.
Ideal unnormalized normals are n=(s,1), s affine over the chart.
The half vector h is the normalized (k,1), with k the slope at the
moving highlight centre. Define the actual light by reflecting the view
about h; its direction changes nonlinearly with time. The light model is
unchanged. A vertical opaque edge can reveal or cover the surface.

## Information available before lighting

Each vertex stores a **unit** normal, not the ideal affine vector.
At triangle barycentric weights λ the true slope is Eλ[z p]/Eλ[z],
where p is each vertex slope and z its normal's axial component.
Its departure from the chart is bounded by maximum vertex residual
plus |cov(p,z)|/min z. For any unit direction, Cauchy–Schwarz and the
range bound on variance give at most slope diameter times z range / 4
in the numerator. Bounding each cell by all four corners covers both
triangles. Pay this check over the source, not over all frames. A chart
that fails eligibility must not be used selectively on just the frames
where it appears safe.

For any pixel and exposure, bound the actual slope box including this
residual and the k box over time. Let R,K be their maximum lengths, d
their minimum separation and D an upper bound on that separation.

    d² / ((1+R²)(1+K²)) ≤ sin²(n,h) ≤ D²

The lower bound drops the nonnegative squared 2D cross product. The
upper follows from |p×k| ≤ min(|p|,|k|)|p−k|. Apply the upper to the
clamped cosine only when the dot product cannot be negative. The
distribution denominator before squaring is α²+(1−α²)sin². Also
n·l times correlated Smith visibility is at most 1/(4 n·v) for n·l>0.
Use these inequalities to classify variation without any sampled hit.
A range certificate for the cheap branch does **not** bound the error
of the more ambitious estimator on the other branch.

## Exposure geometry

Translate screen coordinates by the moving centre. The sharp kernel
stays near zero. For a short interval hold its metric at one representative
half vector. The remaining problem is to integrate a *stationary* sharp
kernel F(r) over a translating, partially occluded pixel. Split at times
when the wall crosses either pixel edge. On each piece parameterize time
τ from 0 to 1. Rectangle corners then move linearly. The divergence of
(0,0,τ F(r)) in (r,τ) is F(r): use the end rectangle, plus the four
signed projected side faces with their affine τ weight. The start face
has zero weight. This is not an average of projected silhouettes.

Each face needs zeroth and first spatial moments of the sharp kernel;
the [polygon edge identity](../footprint/README.md) supplies both.
A side parallel to time projects to zero area. A narrow projection needs
care because its τ gradient is large; a negative or nonfinite result
cannot be trusted just because the analytic mass is positive.

The comparison must separate missed support, change in the metric,
freezing smooth factors, geometric classification cost and subdivision
cost. The independent control uses direct barycentric lighting and
space-time quadrature, not a second version of the flux estimator.

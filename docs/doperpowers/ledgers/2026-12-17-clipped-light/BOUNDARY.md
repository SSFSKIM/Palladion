# Integrate the sharp denominator from the boundary

**CLIP2.** [Probe](boundary.h) at `f83117735`, modes
`build boundary`, `boundary`. [Measurements](boundary.txt). Same
[clipping, motion, lighting, partial-only target and controls](README.md)
as CLIP1. No extra lighting sample pattern. One fresh shade at the
centroid of each lit piece; correct its specular weight using the polygon
edges. The mathematical integral below is exact for a **model** of the
denominator, not for GGX lighting.

## Screen-space derivation

Let α = max(.002, roughness²) and H the normalized half-vector.
On the positive N·H branch of the [Tier-1 NDF](../../../../shaders/tier1/tier1_geometry.slang#L39),

    D = α²/(π q²),   q = α² + (1−α²)|N × H|².

Write x relative to the lit polygon centroid. Locally approximate
√(1−α²)(N × H) by c + Jx. The two columns of J differentiate both
the normalized perspective normal and the normalized half-vector,
including view variation. For a unit vector u = z/|z| use
du = (dz − u(u·dz))/|z|. No integration-variable change, hence
no missing projection Jacobian.

    Q(x) = α² + |c+Jx|² = κ + (x−m)ᵀ A (x−m),
    A = JᵀJ,   A m = −Jᵀc,   κ = Q(m) ≥ α².

With r = x−m, div(r/Q) = 2κ/Q² in two dimensions. This identity
also holds with a degenerate A. For known rank one, −Jᵀc is in
its range; divide that vector by trace(A) for one solution. For
constant fields just take the area. Never infer constancy from
a small determinant alone.

For a counterclockwise mathematical traversal (positive signed area
in the stored xy coordinates), edge p→p+e contributes

    det(p−m,e)/(2κ) ∫₀¹ dt / Q(p+t e)

to ∫ Q⁻² dx. If the edge polynomial is a t² + 2b t + d then the
one-dimensional integral is

    atan2(√(ad−b²), d+b) / √(ad−b²).

For a constant edge use 1/d. The implementation takes this limit
also when |a| + 2|b| ≤ 8 machine epsilons times d. A nonpositive
discriminant outside that case, ill-conditioned unclassified
2×2 solve, nonpositive minimum or out-of-range mass declines to
ordinary centroid weight. The bounded mass test uses Q ≥ α².
These checks are practical safeguards, not roundoff certificates.

Return the centroid's non-specular light times area plus its
specular light times Q(0)² ∫ Q⁻² dx. That holds projected cosine,
Smith and Fresnel factors fixed, as well as the diffuse term.
The polygon has already been cut at N·L = 0 and its dark complement
gets the constant environment exactly as in CLIP1. The domain here
has positive N·H at the evaluation points; a back-facing half-vector
branch is not licensed for this formula.

## Attribution controls

* Integrate the **same** Q model by the reference quadrature to check
  the boundary evaluation separately from the lighting approximation.
* Integrate the **actual** q, including nonlinear normals and view,
  but still freeze the rest at the centroid. Its difference from the
  boundary solution measures the local linearization effect. Its own
  error against full shading measures the frozen residual.
* Use float32 for local quadratic coefficients, solve, displacement,
  edge arithmetic and mass accumulation, retaining double inputs and derivatives
  and final shade. This isolates reduction precision, not an end-to-end
  GPU emulation.
* Use CLIP1's unchanged proximity and variation test to gate the
  boundary work. Leave rejected pieces at lit-centroid weighting.
* Add a rank-one orthographic control. Two vertex normals
  normalize(−.235,0,1), one normalize(.34,0,1); fixed lamp along
  the viewing axis, roughness .15. The normalized normal varies in
  only one screen direction. Compare to declining it to centroid.

## Results

**The sharp case improves without extra BRDF samples.** Peak absolute
error in continuous 0–255 codes over 335 pixel-frames per case against
fully varying lighting on the clipped portions. The same full-pixel
centre approximation is on both sides; as [CLIP1](README.md) shows,
this does not repair undersampled interiors.

| case | lit centroid | 3 per fan triangle | boundary | gated boundary | actual q, frozen rest |
|---|---:|---:|---:|---:|---:|
| flat orthographic | <1e−9 | <1e−9 | <1e−9 | <1e−9 | <1e−9 |
| flat perspective | 1.582 | .0304 | .00016 | 1.343 | .00014 |
| smooth .35 | 2.354 | .0392 | .0259 | 1.935 | .0211 |
| smooth .15 | 32.204 | 6.432 | .1260 | 1.091 | .0688 |
| terminator | .0139 | .000033 | .0163 | .0139 | .0166 |
| rank-one stripe | 45.409 | — | .2651 | 1.858 | .0380 |

On .15, RMS 4.303 → .01585 for the boundary method. No boundary
result missed by >1 rounded code across these six cases. The
terminator is a loss even against split-centroid: the sharp
denominator is not its main source of error. A singular chart can
still have a fast-varying lobe. Declining the known stripe to
centroid would leave 82 of 335 observations off by >1 rounded code.

**Attribution.** The boundary result agrees with integrating its
own approximation to <2.5e−13 codes. Varying the true denominator
instead changes it by up to .165 at .15, .304 on stripe. With
true denominator, frozen residual factors still cost .069 and
.039 respectively. Signed errors partly cancel; do not add the
peaks. The controlled float reduction changes the result by <.00012
code here. Neither precision declined a case. This is not evidence
of robustness on arbitrarily ill-conditioned or nearly empty cuts.
The 18² vs 36² true-light reference difference stayed below 1.15e−7
codes. Both use the same silhouette and horizon clip.

## Work and decision

On smooth .15 the full boundary path needs **2,082** lit centroid
shades, derivative setups and small solves, plus **8,270** square-root
and atan2 pairs on 8,273 edges. Compare 12,321 full shades for
the quadratic fan. Reusing the earlier gate instead needs the same
2,082 centroid shades, normal and half-vector tests at 8,273 vertices,
200 selected solves and 808 atan2 calls. The CLIP1 gated fan used
3,106 full shades and still peaked at 6.43. At .35 the same gate
leaves six >1 rounded errors while ungated boundary leaves none.
Stripe needs 7,513 atan2 calls with the rank-one shortcut (1,973
gated). Flat orthographic needs none. These are evaluation counts,
not equivalent instructions, timings or an adoption case. They
exclude shared silhouette work itemized in CLIP1; the test program
itself also runs every diagnostic arm.

**If pursuing high-quality local shading, compare an edge integral
before increasing spatial shade counts.** Retain access to the lit
polygon edges and the attribute gradients for this comparison, not
just area and centroid. A derivative setup, solve and around four
atan2 calls can lose to a few direct evaluations. That cost decision
needs a native consumer; no change to renderer or exact render keys.

### Where this approximation can lose

Let ε bound the difference between the true scaled cross product
and c+Jx on the polygon. With ρ = ε/α,

    |q−Q|/Q ≤ (2 |c+Jx| ε + ε²) / (α²+|c+Jx|²) ≤ ρ + ρ².

Thus for δ = ρ+ρ² < 1 the true denominator weight q⁻² is between
Q⁻²/(1+δ)² and Q⁻²/(1−δ)². This follows pointwise and after area
integration. It illustrates why a small angular mismatch is not
uniformly safe as roughness falls. It does **not** bound the other
BRDF factors, or say that a vertex-only test supplies ε; no such
certificate is used in the measurements.

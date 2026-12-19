# Does a finite source kill the missed glint?

**No. But a translating source and a fixed shadow can cancel the
temporal error exactly over most directions.** The cancellation is
not a roughness threshold. It is a partition of the swept angular
domain. Keep the *relative* motion of light and blockers through a
relight; even the exact visible aperture at every centre pose is
insufficient. This is a finite-solid-angle extension of [SWEEP](SWEEP.md),
not a directional-light renderer change or a repeat of the spatial
[aperture study](../2026-12-17-light-flux/NOTES.md).

## Eliminate time before integrating light

At a fixed receiver let u be azimuth relative to the mirror direction
and z the incoming elevation sine. Solid angle is du dz. Use the same
white metal, emission, E, view h=.5, roughness .04 and neutral AgX.
A uniform source at infinity covers z ∈ [.4995,.5005] and
|u−(t−.5)| ≤ W/2. Radiance E/(.001 W), t ∈ [0,1]. Changing width
holds integrated incoming radiance fixed. This is a test light;
no inverse-square approximation for a nearby planar emitter.
One shutter spans one radian. Fix the view, BRDF and any static
directional transmission T(u,z) ∈ [0,1].

The continuous shutter replaces the unit-area azimuth box by

    C_W(u) = length([−.5,.5] ∩ [u−W/2,u+W/2]) / W.

Eight *fully spatially integrated* centre poses instead give the
number of centres in that latter interval divided by 8W. At
W=Δ=1/8 those boxes tile [−.5,.5] exactly, up to measure-zero seams.
Thus both weights equal 1 for |u| ≤ .4375, both vanish outside
.5625. Only the two end strips can differ, even if T has arbitrary
fixed high-frequency shadows and the lobe is far narrower than Δ.
For W=mΔ ≤ 1, integer m, the same interior multiplicity argument
holds for |u| ≤ .5−W/2. With **left** poses the finite support is
shifted by −Δ/2, so recompute overlap, not the same end strips.
More generally the continuous weight is the centre-pose weight
convolved with the uniform box of width Δ (one bin per centre).
Thus an arbitrary translating profile can be pre-integrated along
the motion direction. This statement fails if T depends on t.

## A moving shadow with identical observed apertures

Take W=Δ. A black grating passes a width w=Δ/4 centred every Δ
in azimuth, constant in z over this band. Only the local sector
is needed; extend enough periods on either side, no seam in play.
Compare two laws for the centres of its openings:

    fixed:   (j+1/2)Δ
    moving:  t−.5 + jΔ,        j integer.

The two masks coincide **everywhere on the lamp at every centre
pose**. The grating always transmits exactly 1/4 of the source's
solid angle in both versions, even between poses. Yet the moving
case exposes a glint and the fixed case never opens the central
gap. The moving aperture is just a box of width w centred on the
lamp, at the original radiance. Its temporal weight is C_w/4.
Even an observer given all eight exact aperture masks and the
entire time history of their scalar areas cannot distinguish the
cases without motion information or extra observations.

## Bound both angular dimensions

For incoming elevation sine z, put s=√(1−h²), y=√(1−z²).
Here is the actual GGX integrand g_z, with E included; average
over z and integrate over u with the weights above. Write k=a²,
b=1−k as in SWEEP. The horizontal-to-vertical squared ratio of
V+L is f+p sin²(u/2), giving

    f = ((s−y)/(h+z))² = ((z−h)/(s+y))²,   p = 4 s y/(h+z)²
    σ = .5 / [√(k+b h²) + h √(b+k/z²)]
    g_z(u) = E σ k/π [1+b/(q+p sin²(u/2))]²,   q=k+f.

This uses the actual projected Smith term σ, not a normal-incidence
approximation. Its guards are inactive. Across the band σ increases
and p decreases with z. For the lower envelope take σ and p at
.4995, f=(.0005/(s+√(1−.5005²)))². For the upper take both at
.5005 and f=0. Numerically p ranges from 2.99600258 to 3.00400259,
f ≤ 8.337e−8. Denote the primitives from zero of these envelopes
by I₋, I₊. Use SWEEP's J₁,J₂ with **q in place of k inside the
primitives**, a=√q and c=√(q+p), keeping b and the exterior
multiplier E σ k/π unchanged. This bounds the z average without
radial sampling.

For unblocked W the direct continuous term is between
2 I₋(.5−W/2) and 2 I₊(.5+W/2). For moving grating substitute w
and divide both by four. For fixed grating and the common sampled
result an upper bound is 2[I₊(.5625)−I₊(3Δ/8)], since the central
gap has radius 3Δ/8 and the weights are ≤1. For W=Δ/2 without
grating, centre boxes leave a gap of radius Δ/4, weights ≤2;
use 4[I₊(.5625)−I₊(Δ/4)]. Bounds below widened for readability;
these are formula evaluations, not native or archived frame data.

| source / mask | continuous scene mean incl. B | continuous rounded code | eight spatially exact centres |
|---|---|---|---|
| Δ / absent | .28876… .29773 | 150–151 | 150–151 |
| Δ/2 / absent | .28876… .29773 | 150–151 | 29 (mean ≤ .015722) |
| Δ / fixed | .015625… .015640 | 29 | 29 |
| Δ / moving | .08390… .08616 | 92–94 | 29 |

For audit, the moving bounds land at grey LUT indices 2208.549
and 2217.980 (codes 92.37 and 93.56). Unblocked continuous
indices 2651.052…2661.992, 149.64…151.03. The largest dark
upper index is 1608.920 or less (code 28.99 or less). The grating
pair forces ≥32 rounded codes worst-case error for **any** one
integer output derived only from the identical observations.
Conversely the wide unblocked interval spanning two rounded codes
is mostly looseness of the radial bound, not evidence of a code
change. At W=Δ the absolute direct mean error is at most
2[I₊(.5625)−I₊(.4375)] < 1.35e−8 for *any* static T, by the end-strip argument.

## What work can actually go away?

Given the angular law, two azimuth endpoints per symmetric support
bound (one each with lower and upper coefficients) suffice for the
unblocked or co-moving cases. A fixed gapped upper bound uses two
upper primitives. Each is one trig pair, atan and rational terms
after setup, not eight spatial integrations. This **brackets**
output, not a bit-identical accelerated integral. Discovering an
arbitrary mask from meshes is not included. For a fixed mask one
can reuse its azimuth intervals over the whole swept support:
clip intervals at the four ramp knots, integrate constant pieces
by differences of I, affine pieces with the [moment bounds](CUT.md)
using q in the denominators and the original exterior multiplier.
Bound the z integrand first for a nonnegative weight. Across z
the interval topology must itself be known or bounded; these
vertical grating edges have no such variation. An edit exposing
new directions invalidates a partial profile.

**Promote** motion-integrated incident light for known relative
translation, and the moving grating as a falsifier for any selector
that sees only per-pose shadows. **Reject** width as a general skip
test. The existing finite shadow counts preserve a chosen point
estimator; they do not by themselves supply a motion law, a
continuous reference or reusable support through disocclusion.

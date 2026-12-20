# Fixed-direction relighting on arbitrary exposure weights

**The albedo cache is insufficient.** An illumination edit can affect
every receiving material, not just samples on the eraser. For this
particular direct model the original linear exposure and one RGB
coefficient suffice to change the colours and powers of both lights.
No new visibility or BRDF queries are needed on the revision.

[Audit](illumination.h) `89b1d62a0`, on the [authored model](../2026-12-20-classroom/light.h)
(derivation at `4b5362c9f:docs/doperpowers/ledgers/2026-12-20-classroom/RELIGHT.md`).
Japanese Classroom by NovaZeeke via Benedikt Bitterli (CC BY 3.0);
retain `01fd2283d:perf/c11/library/classroom/LICENSE.txt` with the
modified geometry. The cases below concern **illumination only**,
not the simultaneous coral edit.

## One field instead of two, if the original exposure is available

Use positive normalized weights w, whether fixed lanes or conditional
centroids. In scene-linear RGB before film, write

    H = Σ w [c_diff (1 − F₀) + F₀]
    G = Σ w max(n·l,0) BRDF(n,l,v)
    S = A H + D G.

Products and quotients of RGB values are componentwise. A and D are
the pre-exposed environment and directional energies. Accumulate over
all opaque hits only. Retain their integrated weight W; sky remains
a display-linear background. There is no emission here. Every
channel of the original D is nonzero. For the new rig:

    R = D′ / D
    S′ = R S + (A′ − R A) H.

The two RGB multipliers are constant across pixels. Metals are
included: their Fresnel response need not be affine in base colour
for the output to be linear in small-source radiance. No need for
time-independent coverage, identical materials across samples or
the four-ray R15 denominator. Do need the **same** weighted sample
set and a fixed incident direction. Treat each sampling strategy
independently.

Each mesh has one uniform material. With only one winning mesh in
the exposure, canonicalize H to W times its material coefficient.
A byte selects that mesh or empty sky; mixed mesh IDs pay one tag
plus all three binary64 coefficients. Using the existing material
table is conservative about sharing between distinct meshes. The
stream check requires exact bits for this canonical H; forming
W times a constant need not be bit-identical to summing products.
Compare decoded reconstruction in linear light and rounded and
continuous film against a fresh per-sample shade.

* `retainedBytes` counts original S and W (32 bytes/exposure).
  `fieldBytes` is additional uncompressed H (24), `codedFieldBytes`
  is the actual sequential tagged payload instead. Positions are
  implicit in the common ordered domain. No dictionary, allocator
  or random-access offset costs are included; decoding still needs
  the mesh material table.
* `basisBytes` prices the independent explicit H and G (48 per
  exposure, **plus W**). Without a reason to retain S, uncompressed
  S,W,H and explicit H,G,W cost the same. The tag stream can lose
  on scenes dominated by mixed surfaces.
* Base shading already computes the fill coefficient. A fused pass
  must retain weights and accumulate H or provenance. The audit
  evaluates a unit sun, the edited rig and a turned sun independently
  on the same known positive-weight samples. Those three extra
  evaluations per hit are controls, not candidate costs. Count the
  new display transform on update. No throughput inference.

## Negative and limits

Exchange the two source spectra, halve the sun power and double
the fill. Then yaw that revised sun by 90 degrees about world Z
without changing its spectrum or power. The previous field cannot
predict the new half-vector, gloss and backlighting. `yawMismatch8`
counts pixel-frames where applying it anyway disagrees with fresh
shading. `nlSwitches` counts sample sign changes only. These
errors are not comparisons with a separately integrated dense image.

On a clipped perspective triangle, the centroid of even a
disconnected visible subset is inside its convex projection. A
competitor might hide the centroid. Shade the specified face with
its flat normal and the ray through that point, not the competitor;
this tests conditional quadrature, not a new visibility rule.
The relighting control cannot validate that quadrature. Each cache
is compared **only** with full shading at its own samples.

A dark initial directional channel would require retaining its
explicit response. Changing light direction, shadow visibility,
material state, geometry, per-sample lights, an environment map,
or path-dependent transport needs a new argument. In particular,
there is no locality claim outside the eraser footprint: the
fixture only measures the requested pixel cohorts.

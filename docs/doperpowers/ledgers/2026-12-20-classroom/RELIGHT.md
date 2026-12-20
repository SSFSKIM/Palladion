# What the coral eraser can invalidate

**Reuse the original exposure, not the rounded picture.** On the same
camera and shutter rule, this edit needs no new visibility query or
GGX evaluation if two target sums are retained on the first render.
A camera change is not that edit. A hidden sample stores no evidence
of a later reveal.

Fixture: [Japanese Classroom](http://www.blendswap.com/blends/view/75940)
by NovaZeeke, [CC BY 3.0](https://creativecommons.org/licenses/by/3.0/),
[Mitsuba version by Benedikt Bitterli](https://benedikt-bitterli.me/resources/).
Use the existing modified geometry with dropped UVs/normals and flat
material substitutions, preserving the full notice at
`01fd2283d:perf/c11/library/classroom/LICENSE.txt`. The shot and
coral revision are the repository's, not the original artist's.
The [CPU probe](light.h) reads no texture, environment map or cards.

## Exact dependency cut in the analytical model

At `01fd2283d`, see `perf/c11/library/classroom/scene.py`,
`cpp/render/tier1/src/mesh_cache.cpp` (flat cross-product normals),
`cpp/eval/src/frame_snapshot.cpp` (direction towards local +Z, fill
sum and material), `cpp/render/tier1/src/tier1.cpp` (EV100=0 gives
exposure 1/1.2), and `shaders/tier1/tier1_geometry.slang` (BRDF).
Use the authored perspective camera, double-sided triangles, roughness
.68 and zero metal except the three specified metal materials (.32,
.8). Only FoamEraser changes base colour. It is a dielectric: F₀=.04
everywhere on it. Neither direct GGX specular nor the constant part
of the environment response changes with its base colour.

For each visible eraser hit with normalized integration weight w,
oriented normal n, unit view v, towards-light l and h=normalize(l+v),
accumulate

    m = Σ w
    g = Σ w max(0,n·l) [1 − (1 − clamp(v·h,0,1))⁵] / π.

Let A be pre-exposed environment RGB and D pre-exposed directional
RGB. For linear colour edit Δb the change to the pixel's pre-film
premultiplied radiance is exactly

    ΔL = .96 Δb ⊙ (A m + D g).

This remains valid through spatial and shutter averaging even when
different surfaces win inside one exposure. In particular the area
alone does not determine g. A is positive, so positive m changes
scene light in every changed colour channel even when g=0.
An empty m permits bypassing the edit entirely. Positive m does
not imply a different rounded output.

Keep the original L and opaque fraction W. Apply AgX to (L+ΔL)/W,
multiply by W and add the display-linear sky fraction before sRGB
encoding. A zero W resolves to sky. No subtraction in display
space. The probe uses the repository's AgX matrices and table,
flat normals and light/material inputs narrowed like the uploads,
then double arithmetic. It does **not** reproduce native half stores,
float depth ties, fragment-rate shading or encoded video bytes.
The full replacement-colour shade tests the affine cut rather than
native fidelity.

## Work and storage

In a fused original pass the light and half-vector dot products
already exist. Add two sums per affected exposure. The probe computes
the factor separately for checking and shades each visible eraser
hit again at the new colour as a control. Other hits are unchanged.
The revision itself needs the componentwise multiply-add above and
a new view transform on affected pixels. Charge sparse lookup and
any first-pass recording. Two doubles cost 16 bytes per nonempty
response **besides** indexing and the retained pre-film values
(another 32 bytes if carried as four doubles). A dense 1920×1080
response alone is 33,177,600 bytes, independent of edit size.

As a scale check, the existing one-centre visibility record
`01fd2283d:perf/c11/library/classroom/visibility.json` gives 0, 13,
744 and 101,100 visible eraser hits at f0, f60, f90 and f270 at
1080p. For **that grid only** the response payload is 0, 208,
11,904 and 1,617,600 bytes. The last is still under 5% of pixels.
Neither these counts nor the eraser-alone projection predict the
four-lane or integrated support at a reveal. Pixel counts, target
mass, actual hit counts and changed byte counts are separate.
Sum only disjoint slice bills for the same estimator. A shared
opening observation is part of the eight-pose estimate, not a
ninth pose.

## Where it stops working

* This light rig has no cast-shadow queries. Introducing fixed
  binary shadow visibility would **not** extend this albedo-only
  edit to other receivers: geometry and opacity do not change.
  But g would need the visibility factor for direct light. Lighting
  changes, a moved blocker, opacity edits or coloured transmission
  invalidate the corresponding coefficients or visibility.
* Bounce, colour bleed, reflections of the eraser or preprocessing
  an irradiance field from scene colours can change non-eraser
  pixels even with no primary eraser hit. None is in this model.
* A new eye or shutter changes winners and view response. A metal
  edit also changes Fresnel and the specular term. A different
  material, light or frame requires its own dependency argument.
  Matching a revision at the same samples does not rescue exposure
  that those samples never saw.

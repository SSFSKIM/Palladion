# One subpixel square in five path coordinate systems

**The normal support loses visible ink on Vulkan.** The path and
inverse draw transform cancel, giving the same square at five pixel
centres. The ordinary result varies from invisible to the correct
grey. Launching the original coverage shader from an expanded
card-plane rectangle makes all five agree on this affine witness.

Validated NVIDIA L4, driver 615.71.10. C12 operator's pass receipt
`20261220-043312-c12-s3-card-4d56408-1439`, head `4d56408ce`
(`af304ddb8` merged with `69178c77a`, tree `0ed5931af`).
At that pin, `cpp/render/view3d/tests/pixels.cpp:1542–1548`
passes a null trace to the native movers test. Lines 976–1007
assert every output byte and pick for both arms. The passing test
establishes the table by equality assertions, not a pixel dump.
The sample masks are separate predictions from the CPU fixture
in `tests/prepare_test.cpp:217–259`, not captured device invocations.

| Path basis | Predicted ordinary sample mask | Ordinary grey / ID | Plane grey / ID |
|---|---:|---:|---:|
| Identity | 0 | 0 / 0 | 96 / 42 |
| Double X | 9 | 69 / 43 | 96 / 43 |
| Double Y | 6 | 69 / 0 | 96 / 44 |
| Diagonal basis | 15 | 96 / 45 | 96 / 45 |
| X shear by 32 | 6 | 69 / 0 | 96 / 46 |

320×180, x = 152, 156, 160, 164, 168 at y = 90. Every alpha is
255; all other pixels black with ID zero. Square area (22/64)² =
121/1024. With white over black, sRGB encoding half and all that
area predicts 68.75 and 96.47 levels. A grey output does not itself
prove sample-zero eligibility.

The remedy here is **test-only**: post-transform hulls expanded by
one screen pixel via the inverse affine plane map, same curve
shading, separate implementation identity. It declines perspective,
animation, out-of-domain clipping and non-display material. No
inference of speed, Metal parity or general picking semantics.

## CPU transfer: motion and perspective

**Tighten the inverse derivative estimate before using the padded box.**
The [standalone geometry control](2026-12-20-card-support/projective.cpp)
takes the unmodified ordinary margin and cap from
`cpp/render/view3d/src/prepare.cpp:283–307`. Three rectangles (tiny,
thin and large), six equivalent bases including mirror and shear,
eight poses per case at 64×64. Independently clip each pixel centre's
first-order parallelogram to the ink in card space. Require all four
samples to lie strictly inside the launch proxy if the covered
fraction reaches 2⁻¹⁴. This is geometric inclusion before raster
rounding, **not** shader output. Count even launches over empty ink.

| Projection | Required lanes | Missing, ordinary → tight | Ordinary launches | Global bound | Tight bound |
|---|---:|---:|---:|---:|---:|
| Static affine | 7,872 | 160 → 0 | 42,144 | 15,360 | 15,360 |
| Moving affine | 10,824 | 387 → 0 | 43,377 | 19,368 | 19,368 |
| Moving perspective | 11,112 | 390 → 0 | 43,289 | 50,892 | 22,632 |

The old cap scales with the path box and can shrink below a pixel.
Conversely, a sheared path box may be far bigger than the actual
transformed ink. Take the hull **after** transformation. For an
inverse projection row N/w on a screen rectangle with positive w,
each derivative has an affine numerator over w². The maximum L1
norm of the numerator rows occurs at a corner; divide each by the
minimum corner w squared. A sample is at most 3/8 pixel from the
centre per axis. The first-order footprint can reach another 1/2
by the derivative at the centre. The row bound therefore covers
both displacements with 1/8 left over. This is not a floating-point
error bound for the real shader.

First apply that bound on the viewport. Project the expanded hull's
corners, requiring positive forward denominator and an interior
projection. This encloses every required sample; expand its screen
box by 3/8 to include each centre and the segment to its sample.
Recompute the derivative bound on that rectangle. Take the maximum
padding across poses and recheck projection for the shared box.
Reject a horizon crossing. Clipping, depth and general curve
reconstruction still need separate validation.

At `bfa6a7c3f` ordinary support missed 937 required lanes. At
`7eb67cdc1` the global bound missed zero but increased perspective
launches. `812f9b0aa` failed the added overdraw control.
`fe25ceb87` passed both and the horizon refusal. Reproduce in a
private temporary directory with `sed -n '283,307p'` on the pinned
source into `stock.inc`, then compile the probe with that include
directory, C++20, -O2, -fno-fast-math and -ffp-contract=off.
No native comparison of this second proposal.

## Separate Vulkan control: generated ink over a view

The local Tier 0 composition candidate also passed on L4, independently
of the test-only card expansion. Operator receipt
`20261220-044628-c12-s3-ink-b8ecd74-20528`, `b8ecd74f2` (tree
`ce7ef9108`, `4b3e49ad7` merged with `69178c77a`): both
`n4-view3d-pixels` and `n4-motion` green. At that pin
`cpp/render/view3d/tests/pixels.cpp:1512–1531,1589–1593` checks
whole vs inferred local composition with captured overlays on the
orbit, held scene and four movers (linear values, packed output and
IDs). `RegionsGpu.LocalInkOverStaticAndMovingViews` separately
exercises generated ink, including a brief interior shutter change.
This is opt-in support inference for the eligible Tier 0 shapes,
not arbitrary overlay provenance, projective cards or a speed test.
Metal is still outstanding for both pins.

### Metal provenance

For the booked comparison the operator merged the sync-only fd
limit fix. The card pin is now 7c01acf55 (Vulkan 4d56408ce), ink
e160b0fc9 (Vulkan b8ecd74f2). Checked both full Git diffs: only
tools/lib, tools/tests and two plan documents changed. These are
equivalent render inputs, not a Metal pass. The independent adapter
read found the same pixel map and nested 4/8-row bins at 0e7cb017e.
At integration keep overlay frame size equal to the view's or
compute the bound with the overlay's own size. The adapter itself
was not part of the earlier Vulkan trial.

### Integration rehearsal on 723914993

Git-only, no branch or native run. Compose the **original** trial
heads, not the Metal checkouts carrying the sync fix. Relative to
the thirty-seventh candidate at 723914993, card alone (af304ddb8)
and ink alone (4b3e49ad7) merge cleanly to e167535a7 and 4fece688c.
Prefer card first, then ink: the sole conflict between these
trials is adjacent edits in view3d/tests/pixels.cpp. Retain the
private register_plane_trial function followed by exactly one
Fold enum with Whole, Swept and Tier0. Retain the integrated
PoolLimits::for_view call. The resulting 11-path tree should be
a9c3987fd99f0025e4be80f8290a7177f0519195 **only at this base**.
Zero-context stable patch IDs vs the respective opposite arm were
67b9b51da and b93ddcf23, unchanged from 60a36a37b; diff --check
clean. This checks composition of source, not binary equivalence
or the behaviour of the two trials together.

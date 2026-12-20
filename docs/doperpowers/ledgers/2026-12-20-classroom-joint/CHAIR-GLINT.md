# Stress view: look along a lit chair-leg facet

**Design frozen before a render** in `7a3f3b53b`. The previous [window](QUALITY.md)
never shaded metal. Keep *all* Screen inputs and the contiguous aperture
fixed. Aim the existing light's mirror direction at a real narrow metal
facet, with a near silhouette and deeper backdrop in the same pixel.
This tests whether spatially varying transmission matters to the moving
overlay. It deliberately does **not** test moving-camera reuse.

Use the credited NovaZeeke Japanese Classroom via Benedikt Bitterli,
CC BY 3.0, with the full adaptation and licence notice from
`01fd2283d:perf/c11/library/classroom` and the unchanged AgX notice.
No altered normals, roughness, added geometry, exaggerated key or
overlay retiming.

## Anchor and optical geometry

In original source order, zero-based mesh 27 `ChairFrame` begins at
triangle 45548. The [index](../2026-12-20-classroom/index.h) preserves
the ordinal even when the BVH permutes its leaf list. Triangle **45550**
(local face 2) indexes mesh vertices **1, 4, 5** in this order:

    A = (−2.133441, 3.014534, .779879)
    B = (−2.145978, 3.009369, .779337)
    C = (−2.145978, 3.074902, .045719)
    P = .50 A + .05 B + .45 C = (−2.1397095, 3.04144135, .4494799)

Take N exactly as in [radiance](../2026-12-20-classroom/light.h):
normalize the cross product of B−A and C−A, narrow components to
binary32, then normalize again. L is the unchanged rig's direction
toward the light. Both are in world coordinates. Set

    V = normalize(2 (N·L) N − L)
    eye = P + .53 V
    D = −V

The exact formulas, not the rounded numbers, define the view.
Source arithmetic gives N ≈ (.38267,−.92022,−.08220), N·L ≈ .01173,
incidence ≈ 89.33°, eye ≈ (−1.70421,3.23639,.21876). N faces
the eye. The half-vector at P is nearly N, while N·V is close
to grazing, well above the 1e−4 shader clamp. At roughness .32
the GGX peak distribution alone is about 30.36; this is not
a prediction of a displayed brightness. The surrounding octagonal
leg supplies differently oriented neighbours and a receding side.
The intended conflict is a **partial foreground edge against
a farther surface**, not a coincident depth tie.

## A fixed portrait of a vertical highlight

Keep the 1920×1080 [projection](../2026-12-20-classroom/room.h),
same focal length F, near/far and pixel coordinates. No new
principal point. Target (926.5,421.5). Let

    x = (926.5−960)/F,  y = (540−421.5)/F
    h = hypot(1,x),     q = y/h,    g = hypot(1,q)
    Q = normalize(cross(D, B−C))
    U = cross(Q,D)
    G = (D−q U)/g
    up = (U+q D)/g
    right = (Q+x G)/h
    forward = (G−x Q)/h

Indeed forward + x right + y up = h g D; the ray hits P by
construction unless blocked. Also right − x forward = h Q, which
is perpendicular to both D and B−C. Thus the line through P parallel
to the long side stays on column 926.5. Using the transverse span
of the original ≈13.57 mm face and its grazing foreshortening gives
about **0.56 pixels** of projected width near P. A width of that
order places facet and surrounding geometry together inside a pixel
instead of just putting a large shiny object somewhere in the crop.
The midpoint is interior to face 45550, not a vertex or shared-edge
point. No claim that the entire projected rail belongs to one triangle.

Use that **same** eye and basis for both integer openings and every
shutter slot, in every edition and every fresh/repair/lighting path.
The existing camera-time metadata may stay intact. Do not translate
only the colour rays; all clipping, visibility, picks and light must
use the same camera. Do not edit the 2D address list, which remains
x=[896,1076), y=[344,434). The target is a pre-existing active point
in C-200; the B-201 mixed witness (926,398) also lies on the predicted
column. These anchors come from the prior Screen sample, not a search
over the proposed view's rendered errors.

## How to distinguish a useful test from a missed shot

Check centre-ray ownership and depth at P against the four ordered
lanes and pixel-area ownership. Report the area of faces 45550/45551,
their transmitted masses, their N·V, N·L and half-vector alignment,
and whether a second **distinct depth** survives in that same pixel.
A different ID on the same sheet is not a depth contrast. Count
nonopaque boundary steps with that rail and another owner, and
report the actual lit-metal coverage even if zero. The existing
camera-to-pixel parameters determine depth along forward; distance
.53 m is Euclidean, not the expected axial depth (.53/(h g)).

The input geometry alone does not prove that the centre ray is
unoccluded, that a particular ink covers the bright side or that
AgX preserves the contrast. A negative result on any of those
checks is useful, not permission to silently retarget. Compare
Whole−All on identical beam inputs as before; independently compare
All−fine lighting **at matched support**. They separate the effects
of a missing boundary from a centroid approximation. Keep the
actual RGB crops and compare ordered revisions, neighbour gradients,
temporal jumps and their rounded counterparts.

## Reading the opt-in test

Only `quality` and `centroid` in `7545a66ca` use
`-DPLD_CHAIR_GLINT`. Use the original commands and a separate empty
crop directory. Their shared [admission](chair-glint.h) compares
both opening poses with all shutter poses. At each opening it tests
the ray to P against the BVH and projected sheets, the four ordered
picks against direct rays and the sheet envelope, and per-owner
areas and first moments against ranked visibility. A farther owner
must be actual geometry, not sky. Its nearest possible axial depth
over the entire square must exceed both facet planes' farthest
possible depth by more than 1 cm. This sufficient test can miss
real gaps; it cannot mistake a shared diagonal for one.

`glintScreen` checks the preselected nonopaque Boundary masks;
`glintStep` prints such steps for the 3×3 around P and the second
pixel. In `glintBoundary`, area and share pairs are 45550 then
45551, summed across those steps **over the whole crop**. Area is
geometric; share divides each transmitted owner mass by that
step's own Z. The raw field has no common scale across steps.
`positiveRail` counts any positive transmitted rail mass; other
coincidence counts use 1e−9 on area or normalized share for
diagnostics only. That threshold does not gate either estimator
or the full-crop scores. The two depth cohorts distinguish physical
overlap before ink from simultaneous transmission behind ink.

## Decision: keep boundary-conditioned backdrop integration

Receipt `bcf29f06d:docs/doperpowers/ledgers/2026-12-20-classroom-joint/glint.counts`.
Both openings hit 45550 at axial .528552 m. The two rail triangles
held 56.52% of (926,421); 22.09% belonged to 46888 at about 1.078 m.
The ordered lanes selected 45550, 45548, 46888 and 45551. Of 8,466
nonopaque Boundary steps, 284 had the rail and a deeper surface,
247 still transmitted both. C-200 at the anchor itself changed **no**
display code despite eight cuts; one row above, the red difference
was .482 codes. At B-201 (926,398), the first cut shifted the deeper
share from .223 to .652. The rounded B jump changed there.

Whole−All changed 32 endpoint pixels and **31 of 48,600 frame
differences** (A/B/C: 12/6/13), up to two rounded levels, versus
none in the original view. B's largest connected jump discrepancy
ran five pixels down column 926. These are localized differences,
not a perceptual threshold. Keep All for the timing comparison.

Separately, All−Fine changed 26 rounded endpoint pixels but no
rounded jumps. **Strict support failed at B** (primary 4 steps,
raw 5); the six-step union had zero post-add code bound. Only the
bounded-output comparison passed, not exact owner equivalence.
Neither result measures a moving glint: this view held the camera
fixed, and the two-layer clock pairing was not a synchronized sweep.

# When a red cutting plane passes through a coin

**Solve order changes as well as silhouette crossings; query the opening pick
independently.** The plane can stay visible while passing behind one or both
faces of the translucent coin. With perfect silhouette times, omitting the
depth crossings still cost up to **13.95 diagnostic red codes**. Reversing
time leaves this exposure unchanged but changes the opening pick in 58
windows. No lighting, material or renderer change is implied.

[Standalone CPU probe](crossing.py), local `da32c7099`, Python 3.10+ stdlib
and the adjacent `shot.py` for the encoding curve. Run on an authorized CPU
host from this directory: `nice -n 18 python3 -B crossing.py`. All inputs are
in the probe. No scene files, SDK evaluation or render required.

## What is taken from the shot

The example-video lead's lit translation of the owner's disc-method
`S02_SliceIt`, cue 7, reported rendered from `b60c79f4b` (package prefix
`90dbed9f`). The source here was the lead's local `s02_lit.py`, not the
delivered `s02.py`: **no grid tubes** on this plane. Data origin (−2.25,0,0)
confirmed separately by the lead from the geometry dump. The solid has faded
*to* .22, not away. Keeping it matters for both attenuation and IDs.

The probe uses the perspective camera (φ=68°, θ=−56°, distance 20, height 8
on the focal plane), a 1920×1080 viewport, and a working origin at the coin
centre (−.25,0,0). Model the solid x=u²−2 with 18×26 faceted strips, and
the .75-opacity coin with radius √2, thickness .42 and 20 sides, including
both ends. Coplanar side subdivisions are redundant. The .28-opacity patch
(.5u,v,1.15u), u,v in [−2,2], rotates about Z by .55 radians.

**Controlled deviations.** 81 sparse pixel locations at 35-pixel spacing
around the projected pivot, not a frame-wide estimate. Four standard points.
96 contiguous equal-angle windows, matching the nominal count for a 3.2 s
play at 30 fps, **not** the release easing, shutter settings or frame indices.
No axes, labels, curve, rod, tube grid, other scene objects or lights. Isolate
the plane's coefficient by assigning it scene-linear unit red, everything
else black, opaque black backing. Its contribution at one point is .28
times the product of (1−opacity) of all layers ahead of it, zero when
absent. Average linearly before the test view curve and sRGB encoding. These
are neither the owner's Cairo colours nor errors measured on a delivered
file. The other [transfer study](transfer.md) probes actual lighting terms.

## Authored timing: a reconstruction, not a captured frame manifest

The retained lit run report identifies package
`90dbed9f9464019ece505378c1bc5bebc4c17604858f491c9b00fdf018817c25`,
2,280 frames at 30 fps, `master-1080p`. The source camera remains at
the three-quarter pose throughout cue 7. From the translation's Beat clock
and the example-video lead's reconstruction: cue 7 opens at zero-based frame
1350, the 1.5-second fade takes 45 frames, then Rotate occupies 1395–1490.
For frame 1395+k the authored angle in radians is

    .55 × (σ(10(k/96 − .5)) − σ(−5)) / (1 − 2σ(−5)),  σ(x) = 1/(1+exp(−x)).

See `b60c79f4b`, `python/palladion/animation/rotation.py` (Rotate, not
Rotating), `animation/_base.py:98` and `python/palladion/rate/__init__.py:102`.
Thus a probe bin j covers angles .55×[j,j+1]/96, **not** frame 1395+j.
In particular, the worst U8 bin 57 maps near k=52 (frame 1447), not the
edge-on instant. The edge-on angle falls just before k=60: reconstructed
**frame 1455** opens at .42958414 rad, about .31 mrad past it. The scene
lead's independent 384×216 red-mass check on the owner's Cairo video
(Σ[R−max(G,B)]: 4041, 2228, 3977 at frames 1454–1456) supports this timing;
it does not measure the lit output's contrast.

**There was no delivered blur integration.** Both `cpp/rhi/src/preset.cpp:84`
and `cpp/graph/src/preset.cpp:63` at this pin set one shutter step;
`cpp/eval/src/scene.cpp:2139` places it at frame opening. No per-frame
manifest or lit package was retained locally to establish the actual
sample state or compare real-material contrast against a blur reference.
These order and pick controls are for a future integration choice, not
evidence that either the lit adaptation or the delivered video missed a
shutter sample.

## Method and checks

One rotating plane against a fixed mesh. Keep each lane's fixed positive
depth hits, not just the nearest one. Split the angle range where:

- The eye lies on the plane, or the ray becomes parallel to it.
- A projected patch edge crosses the ray.
- The moving plane passes any fixed hit on that ray.

All are roots of a cos θ + b sin θ + c. For the edge, expand
d·((A−eye)×(B−eye)); A×B co-rotates and the other moving terms are linear.
An extra candidate crossing outside the visible patch is harmless. Within
each open span, membership and depth order are fixed. Integrate the constant
coefficient with its angular duration. The plane goes edge-on to the eye
at 0.4292707885 rad. This analytic result is specific to these rigid
motions and constant opacities, not a general replacement for sampled shading.

Independent moving-plane checks use two-sided ray/triangle intersections,
not the projected-edge equations. Both paths share the static hit list and
coefficient rule. Direct midpoint integration at 1 and 8 samples in every
lane-window, and 512 on each analytically changing one, respected the
per-lane bound total variation / (2n) plus 1e−9 roundoff (each jump can
move by at most half a cell). The largest dense coefficient difference was
.00030546. Reversed traversal agreed within 1e−12 per lane. A true depth tie
puts the later draw in front; near-ties on each side and a grazing double
root are separate checks. Local distinct IDs only; no claim about packed
native depth or same-key colour ties.

| Diagnostic, over 7,776 pixel windows | windows >1 code | max error | worst x,y,bin | approximate → analytic |
|---|---:|---:|---|---:|
| single midpoint | 160 | 80.88 | 967,393,58 | 0 → 80.88 |
| eight midpoints | 46 | 17.68 | 932,463,57 | 0 → 17.68 |
| all cuts except fixed-hit order changes | 75 | 13.95 | 897,568,45 | 64.43 → 78.38 |

599 of 31,104 lane-windows changed coefficient. For the current opening
pick, use the frontmost positive-alpha hit at sample 0, larger draw ID at
equal depth, independently at each end of each window. All 15,552 queries
agreed with the pointwise comparator. The midpoint would give 35 wrong
forward picks; the reversed opening differs from the forward opening in
58 windows. Do not infer an ID from the integrated colour.

**Work, not speed.** 329,184 static triangle tests shared over this *entire
turn*. The interval path sets up 2,984 trigonometric boundary functions and
finds 1,794 internal roots, then evaluates 32,898 lane intervals vs 248,832
moving-plane queries at eight midpoints. The probe also filters and sorts
cuts per window. Each boundary solve is more expensive than a point query;
a single isolated frame cannot claim this sequence amortization. No renderer
timing, hardware correctness, constant-speed camera generalization or
cross-preset reuse result follows.

**Run evidence:** untimed `palladion-cpu`, 2026-12-16 13:45:03 UTC start,
load 27.39, PID 4156681, exit 0. Clean worktree sync at `da32c7099`, verified
the source blobs `a3693cb28fb3df76d3f4b50f81ad360b7150e65c` (crossing)
and `b85c69481eead159775832a3bad7174a6d548d1a` (shot) before executing.
The first run at `f18fa49df` (13:44:06, load 26.45, PID 4105927) stopped
on the grazing assertion: coefficient roundoff put the double root just
outside the unit circle. The revised solve admits a conservative cut within
16 ulps, still refuses the separated miss, and never assigns visibility
from the existence of a root alone.

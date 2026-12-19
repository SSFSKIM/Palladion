# Floor ownership through a moving W-3d shutter

**Prove the plane, not the triangle.** At 320×180, f17, all four
standard rays of pixel (0,176) switch grid cells between the first and
last shutter samples. Nevertheless every point in the closed pixel
sees just the same flat floor for the entire continuous exposure.
The same proof admits 7,789 full pixels in that frame. A row table
can deliver these regions to a shading comparison without a per-hit
stream. This does not justify reusing the opening colour.

Source arithmetic on the existing 13 mesh draws at
`60a36a37b:perf/tools/w3d/src/w3d.cpp:91–99,241–294,357–411`,
the default half-frame at 60 Hz and [the archived camera](../../shutter/gloss/world.h).
Ideal projection of the float mesh positions, no aperture, cards,
overlay or device rounding. The screen mask is a **lower bound** on
clear floor, not a count of all floor hits. No new rendering or timing.

## Consumer data

[Row limits](floor_wings.csv) at ba4aa27de. For scale k=1 or 6 and
width 320k the rows are y=114k,…,180k−1. Columns are zero-based:
a pair L,R certifies [0,L) and [320k−R,320k). Every pixel square is
included with its boundary. Unlisted rows and the middle of each row
have no claim. `all_each_side` is valid at every camera azimuth,
including between frames. The frame-specific columns enclose the
whole shutter of the named frame, **not** an edit to that frame's
motions. All lengths are nondecreasing down the screen.

| Frame | 320 left + right | 320 total | 1920 left + right | 1920 total |
|---|---:|---:|---:|---:|
| Any | 1,449 + 1,449 | 2,898 | 54,617 + 54,617 | 109,234 |
| 17 | 3,908 + 3,881 | 7,789 | 142,935 + 142,104 | 285,039 |
| 31 | 2,572 + 2,987 | 5,559 | 95,273 + 110,030 | 205,303 |
| 51 | 3,610 + 3,637 | 7,247 | 132,561 + 133,199 | 265,760 |
| 83 | 3,477 + 3,537 | 7,014 | 127,192 + 129,856 | 257,048 |

A scan of the committed limits only needs two uint16 lengths per
row, 264 or 1,584 bytes for a frame. The universal version needs
one length. Any rectangular shading block wholly inside one of these
regions can reuse the same geometric certificate; because the widths
grow downward, check just the top row. Do not extrapolate a block
across its uncertified edge.

## Camera and floor

Use 320-scale coordinates by dividing image coordinates by k, including
the pixel **boundaries**. Let D=√(7.5²+2²), c=7.5/D, s=2/D, focal
length f∈[247.272,247.274], u=(x−160)/f and v=(y−90)/f. At camera
azimuth θ take horizontal coordinates along (cos θ,sin θ) and
(−sin θ,cos θ). At positive axial depth λ the ray has coordinates

    d = c−sv,   g = s+cv,
    radial r = 7.5−dλ,   transverse p = uλ,   height = 3.2−gλ.

The floor is at λ=3.2/g ∈ [5.25,9.11], inside the clip planes.
All these points lie within the floor's inscribed radius 6. For fixed
u, both horizontal coordinates on the floor are affine in 1/g
(substitute v=(g−s)/c). Their norm is convex in 1/g; use |u|≤160/247.272
and the two endpoint v values 24/247.274 and 90/247.272. The resulting
radii are ≤5.989 and ≤4.480. The floor has one winding, one material
and vertical normals even where triangle ownership changes. The eye
direction's vertical cosine g/√(1+u²+v²) is in [.294,.573] throughout
the region: it increases with v here and decreases with |u|.

## Excluding every other mesh at once

Bound each group by a vertical cylinder of horizontal radius a,
restricted to world heights ≥h. Ignore points below the floor.
The groups cover all nonfloor mesh draws and can be padded this
way for the whole motion, independently of frame:

| a (m) | h (m) | source envelope |
|---:|---:|---|
| 3.10 | 0 | three axes; orbiting sphere (2.6+.3); yellow sphere (hypot(1.8,1.2)+.9); torus (local radius ≤1.85, rotates about an origin on the vertical axis); saddle (√2 × 1.6); bowl (2.2) |
| 3.41 | .799 | the two panes: hypot(2.6,2.2) < 3.41 |
| 3.66 | 1.249 | twisted band: hypot(1.9,1.3)+1.35 < 3.66; vertical displacement ≤.35 |
| 4.244 | .849 | wave: √2 × 3 < 4.244 and 1.2−.35 = .85 |

For an object inside a cylinder, a possible hit has
0<λ≤(3.2−h)/g and |u|≤√(a²−(7.5−dλ)²)/λ. Differentiating the
squared bound gives the maximum at

    λ* = min((3.2−h)/g, (7.5²−a²)/(7.5d)),
    U(a,h) = f sqrt(max(0, a²−(7.5−dλ*)²)) / λ*.

If the ray cannot yet reach the cylinder, zero is a safe half-width.
Equivalently a possible horizontal point (r,p) obeys
r≥7.5−d(3.2−h)/g and has projected offset fd p/(7.5−r).
As the screen row moves down, the permitted set shrinks and fd
decreases. Thus the row's **top** suffices, using f=247.274 which
maximizes fd and enlarges the permitted set. The largest U among the
four groups is the symmetric, frame-independent exclusion width.

### Recover the wave's real footprint

A disk enclosing the square wave overstates the obstruction. With
θ₀=35°+π(frame+.25)/120 in radians after converting the first term,
|θ−θ₀|≤π/480. In the midpoint basis bound all orientations by the
world square [−3.021,3.021]² rotated into that basis:
3(cos(π/480)+sin(π/480)) < 3.020. Clip this four-corner polygon
to r≥7.5−d(3.2−.849)/g. For each sign separately take the maximum
of zero and ±fd p/(7.5−r) at the surviving vertices, including the
new intersections. The positive denominator makes endpoint extrema
sufficient. An empty clip gives zero. Take the smaller of this bound
and the wave cylinder's U, then the maximum with the other three U
values. Call the results U_left (negative sign), U_right (positive).

For either version a safe number of columns measured from one end is

    max(0, 160k − ceil(k (U_side + .01))).

The .01 in 320-scale pixels keeps exact geometric ties out; it is
not a device-precision certificate. The calculation requires four
cylinder bounds per row reusable across all frames with this camera,
then one square rotation per frame and four edge clips per row.
At 1920: 396 rows, 1,584 reusable cylinder bounds and 1,584 edge
visits per frame, at most two cut vertices per row. The input bounds
come from known constructors, not a free automatic inference for
arbitrary animation. Additional occluders, alpha changes, different
camera pitch or an aperture require fresh bounds.

## Checks and limitations

In addition to summing the mask, checked the top inner endpoint of
each nonempty frame-specific span by an alternate intersection test.
Minimize horizontal distance directly at
λ=min(7.5d/(d²+u²),(3.2−h)/g) for each cylinder; for the wave also
intersect the horizontal ray with both slabs of the expanded square
in the midpoint basis. All 523 endpoints at 320 and 3,168 at 1920
clear the respective bounds (either exclusion suffices for the wave).
This checks the row arithmetic. The projection argument, not a
finite ray sample, supplies the continuous claim.

At f17 (0,176), evaluating the four lane positions from
[the control](sample.h) on the floor at frame 17 and 17+7/16 gives
world y ranges [.70747,.74236] and [.75776,.79258] rounded outward.
All cross y=.75, a grid line of the 32×32 mesh on [−6,6]². Even
requiring only a **single quad** would fail. Conversely identical
draw and normal do not say that the BRDF is constant: the view
direction changes. Keep the film and lighting error test separate.
These are admitted pixel areas, not actual eliminated GPU work.

## Where a producer could use this, and where it is too late

At source pin 60a36a37b, `shaders/view3d/shallow.slang:35–72` uses
**8×1 pixels**, not 8×8, per 32-thread resolve group. Use the logical
group including firstRow and the limited dispatch loops. Round **each**
CSV width down to a multiple of eight, never up. Both image widths
are divisible by eight. Summing these two rounded widths over rows:

| Frame | 320 whole-group pixels per pose | 1920 whole-group pixels per pose |
|---|---:|---:|
| 17 | 7,392 | 282,416 |
| 31 | 5,184 | 202,640 |
| 51 | 6,808 | 263,064 |
| 83 | 6,624 | 254,384 |

Take f17 at 1920 and eight poses: 35,302 groups per pose,
2,259,328 pixel-steps. A row guard after the build, **if additionally
certified for native raster and all contributors**, could bypass
list classification and readout in those groups. The distinct head
and count words total 8 bytes/pixel-step = 18,074,624 logical bytes.
A stronger cheap comparison checks just count first and loads a head
only when needed (save at most another 4 bytes/pixel-step against
that on these groups). One four-byte row lookup per group for the
whole bottom 396 rows would itself be 3,041,280 logical bytes over
eight poses, before any sharing or hoisting. This is a comparison
of data items, not load instructions, memory transactions or time.

- The opaque and list-building draws have **already happened**.
  There were no translucent list nodes to remove on those floor-only
  rays. Do not claim savings in their allocation or the full-plane
  head clear. Count is different from a null head in a failed attempt:
  requested links can count even when no node was granted. Preserve
  the refusal reports, workgroup barriers and original output
  ownership. See `shaders/view3d/bind.py:84–94`,
  `shaders/view3d/request_count.slang` and
  `shaders/tier1/tier1_build.slang:9–11` and
  `cpp/render/view3d/src/view.cpp:123–146,390–453,468–475`.
- A list-only shortcut still needs the opaque end at all four
  samples, including opaque colour and draw, and emits OW, S, edge
  and sample-zero depth (8+8+4+4 bytes, **54,223,872 bytes** here)
  before IDs and possible spill. Same plane does not certify equal
  rounded colours, identical interpolants or byte-identical depth.
  See `shaders/view3d/resolve_store.slang:4–41`.
- To avoid original lighting, select the cheaper evaluation before
  `sceneRadiance` in the opaque producer, not by overwriting the
  resolved result. The comparison must still charge the mask,
  interpolation, actual depth/ID writes, raster and any anchor
  evaluations; a pixel-step is not a count of shading invocations.
  Evaluate virtual floor anchors on the plane, not from a pixel
  buffer which can show another surface at an anchor outside the
  guard. All admitted lengths are ≤110k pixels and the row interval
  has height 66k, so a 22k-pitch grid fits in 6×4 knots per side.
  That is only a geometric fit. A film error or terminal-byte
  certificate must come from the lighting comparison separately.

Prefer using a known floor region upstream over building a dedicated
post-shading path for it. No such shortcut is established for a full
scene containing the label cards, and none was applied.

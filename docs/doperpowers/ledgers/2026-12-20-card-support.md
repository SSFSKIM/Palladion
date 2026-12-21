# One subpixel square in five path coordinate systems

**The normal support loses visible ink on both Vulkan and Metal.**
The path and inverse draw transform cancel, giving the same square
at five pixel centres. The ordinary result varies from invisible to the correct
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
inference of speed, cross-device bit identity beyond the asserted
fixture or general picking semantics.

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

## CPU transfer: cards crossing the viewport

**Expand in screen space before clipping.** The earlier shared
plane bound declined all 12 viewport-crossing shape/trajectory
combinations. The [new control](2026-12-20-card-support/viewport.h)
includes those and three rotating interior cases, each with eight
poses. Test a small square, a long thin mark and a larger rectangle;
one trajectory reverses orientation. This census uses the identity
path basis, not six copies of each projected rectangle.

Let F map screen to card, with affine numerator and denominator
w and denominator gradient g. For pixel centre p, the filter tests
the linearized footprint F(p) + DF(p)d for offsets d in a unit
square centred at zero. That point is **exactly** F(p + s d) with
s = w(p)/(w(p) − g·d), by substitution. If m is the minimum w over
the viewport and a = (|g.x| + |g.y|)/2, require m > a. Then the
corresponding projected ink point is at most m/(2(m − a)) from
the centre along either axis. Require positive forward denominators
on the ink corners too.

For each outward edge normal, expand the projected support by
that reach times the normal's L1 norm, plus the largest projection
of the four sample offsets and a further 1/8 pixel of axis slack.
Intersect adjacent expanded lines. Map those four intersections
back to the physical plane, narrow to float pairs and reproject.
Reject horizon crossings and invalid quads. Test strict interior
membership after snapping the projected vertices to a **modeled**
1/256-pixel grid. This is a per-pose construction, not the single
box shared by the earlier eight-pose control.

| Launch model | In-viewport sample positions | Missing required positions |
|---|---:|---:|
| Ordinary path-space pad | 11,714 | 180 |
| Expanded screen-axis bounds | 16,923 | 0 |
| Screen bounds intersected with expanded edges | 9,996 | 0 |
| Four reconstructed plane vertices, snapped | 10,441 | 0 |

[CPU receipts](2026-12-20-card-support/viewport.counts): 6,892 required
positions by the existing independent footprint clip at 2⁻¹⁴.
Unexpanded edges lost 3,227 including 787 sample-zero positions.
The reconstructed quad costs 445 extra launches over the ideal
intersection, but needs only four vertices. Counts include empty
launches, exclude setup, and do not measure GPU performance. This
tests lateral viewport crossing, not near/far clipping, curve
reconstruction, actual raster precision or interpolation. The
exact-arithmetic argument covers the expanded half-planes; the
rounded vertex result is empirical.

Reproduce as above at `35c2f4f22`, with viewport.h beside
projective.cpp. The same run also checks the original cases, both
horizons and the positive-denominator footprint pole.

### Keep the existing four-float launch box

Prefer **one shared plane rectangle**, not independent quads, for
the next display-card comparison. At `9136ec64b`,
`cpp/render/view3d/src/prepare.cpp:262–273,362–372` shares a glyph
box across steps. `shaders/tier1/tier1_card.slang:330–347,355–367`
maps its four corners with an affine transform. An arbitrary
four-vertex reconstruction cannot in general use that representation.
For a display card, use the plane box and identity launch transform,
retaining the original curve and pixel maps. Do not assume the same
substitution is neutral for lit cards, whose facing and interpolated
world position enter shading.

The [follow-up](2026-12-20-card-support/viewport.counts) at
`b4e29e364` uses the same five paths, three plane rectangles, four
sample offsets, eight poses and snapped control. First form the full
enclosure: for each projected corner, add every sample offset and
every corner of the square of radius reach + 1/8, map all 64 sums
back to the plane, and union their coordinate ranges over time.
This works because a linear-fractional map with positive denominator
maps a convex hull into the hull of the mapped vertices. Round
outward to float and check forward projection again at every pose.

The cheaper bound takes one extra division per glyph per pose
**given** the plane transforms and viewport reach. For a displacement
v in that expanded offset set, let H(n) be the largest n·v. The set
is symmetric for this sample pattern. In the fixture's centred plane
coordinates, q projects from u, W = 1/w(q) and A is the numerator
matrix of F. Then

    F(q + v) = (u + W A v) / (1 + W g·v).

Take a signed row a of A and the corresponding positive box extent R.
Subtract R from that signed coordinate of F first. Since the signed
coordinate of u is at most R, the resulting numerator is at most
W H(a − Rg). With M the maximum W over the plane box, the required
outward padding is bounded by M H(a − Rg) / (1 − M H(g)).
Reject a nonpositive denominator; a safe viewport alone is not
sufficient. The control checks that the cheap result contains the
full enclosure in all 15 cases.

* Shared unexpanded box: **3,225 misses**.
* Shared 64-sum enclosure: **11,097 launches**, zero misses.
* Shared cheaper bound: **11,179 launches**, zero misses. That is
  82 more than the full enclosure and 738 more than independent
  quads, still below the 11,714 ordinary launches with 180 misses.

The extra launched positions and setup must both be timed before
choosing a device implementation. Neither this CPU control nor the
earlier projective experiment is in the native PR.

### Depth clipping: launch coverage is not clipped ink coverage

**Admit the shared rectangle only when it clears both depth planes
at every pose.** In the [CPU discriminator](2026-12-20-card-support/slab.h)
the guard projects the final four corners per pose and requires
positive W and strict interior Z and W−Z (relative margin 10⁻⁹ in
this fixture). Both distances are affine before the divide. A
single crossing, equality or pole invalidates the admission. This
guard is not a shader error bound. A rejected case is not evidence
that the ordinary launch is correct.

For crossing cases the [study](2026-12-20-card-support/slab.counts)
still tests both launch boxes. Clip their two physical triangles
in homogeneous coordinates before projection and snapping, with
top-left ownership. At every pixel with nonzero stored full ink
area, compare the lane mask with unsaturated screen-space plane
depth at the four samples. Across 15 constructed cases × eight
poses, **both boxes matched all 1,692 eligible lane positions**,
with no extras on ink. That does not settle the picture.

The counterexample is a white 22/64 square on black in one pixel.
In centre-relative coordinates keep x ≤ −1/16 via either near or
far clipping. Place the square at x = −1/4, then +1/4. The square
moves from wholly inside to wholly outside, yet the plane has the
same two surviving samples (mask 5) and both full areas are 121/1024.

| Model | Inside grey / selected | Outside grey / selected |
|---|---:|---:|
| Filter the whole square, attenuate by surviving lanes | 69 / yes | 69 / yes |
| Integrate depth-clipped ink once | 96 / yes | 0 / no |

The first models the structure of `tier1_card.slang` and
`tier1_card_build.slang` at `9136ec64b`: a centre footprint supplies
one colour, separately gated by raster coverage. The second clips
the first-order footprint against ink and both depth planes,
normalizes by the **original** footprint and does not multiply by a
lane fraction again. Both picks require eligible lane zero and a
positive stored alpha. Mirroring the example keeps the grey codes
but excludes lane zero. A separate sliver has positive clipped
area without a surviving lane; the second policy cannot in general
be implemented by merely changing colour inside the first pass.

Across 592 nonzero full-footprint pixel-poses, 176 grey codes
and 16 pose picks differed. These include repeated fixtures, not a
frequency estimate. Neither policy is a new production decision.
Reproduce with the same projective.cpp command at `529d622d5`,
including slab.h; no GPU, lit cards, occluders or shutter resolve.

### Even away from depth clipping, overlap matters

**Giving every covered pixel all its samples does not restore the
relative positions of two marks.** These CPU comparisons deliberately
assume ample launch. They compare a model of independent analytic
footprints plus lane ordering with a different quality policy:
integrate the ordered stack of layers at each point in a pixel.
There is no change to native rendering or picking.

Inside one pixel let opaque red occupy the left half and opaque green
the right half. Alternatively put both on the left. Green wins a
depth tie. In either case each mark covers half a pixel. The
[sample model](2026-12-20-card-support/stack-samples.h) presents
both half-coverages everywhere and returns red = 0.25, green = 0.5,
opening ID 2. The joint area instead gives red = 0.5 or 0, green =
0.5. On black the red codes are **188 or 0 instead of 137**.
A black opaque foreground covering the left half gives a second
witness with just one red mark: red 0.25 in the sample model
whether it is fully hidden or fully visible. Neither witness relies
on a near/far intersection. Four point tests distinguish the two
half-pixel arrangements but are a poor substitute for narrow ink.

[Constructed sweeps](2026-12-20-card-support/stack-study.h) use
96 successive groups of eight equally spaced midpoints per path.
Average linear red and green within each group before display.
The comparator is [an independent vertical sweep](2026-12-20-card-support/stack-reference.h)
at the same poses, not continuous shutter time. It integrates affine
gaps between boundary intersections. A [bounded alternative](2026-12-20-card-support/stack-clip.h)
partitions by the block, then attenuates each surviving piece where
the other mark is in front. It adds positive contributions, rather
than subtracting nearly equal areas. The block is black over black;
only its occlusion matters. Equal depths select the later draw.

| Path | Independent footprint RMS | Four-point RMS | Joint clip max pose error |
|---|---:|---:|---:|
| Sliding halves | .106080 | .088312 | 0 |
| Thin rotating marks | .004009 | .122739 | 0 |
| Moving foreground | .072324 | .058952 | 4.34e-19 |
| Mirroring and depth crossings | .090675 | .103682 | 2.78e-17 |

RMS is over both linear channels of the 96 averaged pixels.
[Receipt](2026-12-20-card-support/stack.counts): all 3,072 joint
poses agreed with the independent solution within 2e-11, and all
384 rounded pairs agreed. This does not make the solver cheap:
the extended-precision clipper reserves 11,600 B of named scratch
plus 768 B for two nested distance arrays. The largest polygon
observed had eight vertices. These are two affine rectangles,
one half-plane blocker and a unit pixel, not arbitrary Slug paths.
Area alone defines no sample-zero pick; the recorded ID differences
compare the full-footprint and four-point models only. Reproduce
as above with projective.cpp at `25e52fed4`.

### Stream the intersections, keep the numerical choices explicit

[Two working rings](2026-12-20-card-support/stack-rings.h) suffice
for this **alternative area policy**. Clip a convex polygon by popping
only its initial vertices and appending survivors and crossings to
the same queue. Stream the part outside a blocker into a second
ring. On that ring, stream rejected pieces directly to a fan area
sum. Charge a new intersection to both sides where needed. Reuse
the closing signed distance; there is no distance array.

The [follow-up](2026-12-20-card-support/stack.counts) at `d4066bf8a`
matched the earlier rows and compared both precisions against
the independent sweep. In the four moving tests the streaming
route did 162,835 signed distances and 50,864 intersections vs
155,168 and 49,690 for the earlier bounded partition. It gives up
the disjoint-box shortcut. Named working storage fell from 12,368 B
to **832 B in binary64 or 424 B in binary32**. This excludes counters,
scalar temporaries, caller data and compiler spills; it does not
predict register use. The ring occupancy reached eight, but each
ring reserves 24 rather than treating that observation as a limit.

* Both routes matched all 384 rounded pairs. Maximum per-pose
  linear error was 1.67e-16 in double and 8.20e-8 in float (rounded
  up). The float variant forms line coefficients in double before
  narrowing, not an all-float setup.
* A separate 1,024-case stress set and a width 2⁻⁴⁶ sliver added
  no rounded differences; float lost the positive sliver.
* Deliberately straddling all 255 sRGB thresholds by ±2⁻³⁶ in
  linear area changed 255 of 510 float results and no double
  results. That is a sensitivity test, not a failure rate. A
  smaller working set is not a proof of identical output codes.

### What the overlap error looks like in a moving picture

Two solid marks, the same rotation and shutter, a black foreground
edge passing over both. At **left**, the independent footprint
model assuming ample launch. At **right**, the alternative joint
area result. These are actual CPU outputs from frame 8 at 48×32,
magnified 8× without filtering; the vertical bar is a separator.
Neither is a native screenshot.

When the opaque green rectangle lies exactly over the red one,
the underlying red must contribute nothing to the joint area.
The left image shows a yellow fringe where red leaks through.

![Coincident marks: the green rectangle has a yellow edge at left, a clean edge at right](2026-12-20-card-support/coincident.png)

When the rectangles touch instead, both colours belong at the
seam. The independent model darkens it.

![Touching marks: the diagonal seam is dark at left and filled at right](2026-12-20-card-support/touching.png)

[The selection control](2026-12-20-card-support/stack-sheet.h)
is specific to these opaque, fixed-depth drawings. Reject black
or uniform pixels by affine bounds. Away from the block a single
partial mark needs only its own area when the other is constant.
Use the double rings when both vary or a block edge could intersect.
This is a shortcut **within** the alternative policy, not a way to
obtain it for free from existing resolved colour.

| 16 frames × 8 steps | Coincident | Touching |
|---|---:|---:|
| Joint solves / pixel-poses | 10,394 / 196,608 | 7,673 / 196,608 |
| Pixel-poses actually occluded | 12,586 | 16,038 |
| Rounded pixels different between policies / 24,576 | 1,437 | 1,057 |
| Largest channel gap, codes | 137 | 70 |
| Selected policy vs independent area, different rounded pixels | 0 | 0 |

[Receipt](2026-12-20-card-support/scene.counts), `f6c32bd5f`.
A separate unblocked sweep verifies foreground interaction;
the first placement at `752b0b023` failed this check even though
its conservative routing selected some blocker work. The selected
path matched the independent sweep within 2.89e-15 linear at each
pose. Count the classification and single-ink work too; these
ratios are not speedups. In the same projective.cpp run, sceneRow
prints frame 8 in row order, four hex bytes per pixel: left R/G
then right R/G. Blue is zero. The two runs use same=1 and same=0
respectively.

### Exact scanline optimization of the unmodified sample model

This control reproduces the **left** images above, **including**
their overlap error. It does not implement the joint area policy.
For these same fixed-opacity, fixed-order marks on black, generate
inner and outer x intervals from affine row inequalities. Between
cuts, prove a constant front colour and ID or fall back to the
full scalar sample model. Line endpoints are deliberately padded
at this fixture's scale, not a general precision guarantee.

[Fold each span](2026-12-20-card-support/stack-rows.h) by adding
its colour at the left and subtracting it at the exclusive right.
Prefix-sum the row once after all eight midpoints. The two display
components after each pose are nonnegative half values at most one:
multiples of 2⁻²⁴. The signed endpoints and prefixes in this small
window are therefore exact in binary64. This argument does not
permit reordering a general radiance evaluation. Opening uses the
actual start of each frame, not its first midpoint.

[Measured](2026-12-20-card-support/scene.counts) at `9297dacf3`:
of 442,368 pixel-poses including openings, 401,448 were uniform
and 40,920 needed the detailed model. All matched scalar colour
and ID, with all 49,152 exposures and opening tags exact. Using
the first midpoint instead would have changed 20 opening picks.
The selection still paid 165,888 row inequalities, sorting up to
14 endpoints per row. The fold made 68,822 colour endpoint updates
and 50,176 prefix additions including sentinels. Each row used
784 B of signed colour deltas plus 192 B of tags, with 60 B of
cuts and 48 B of intervals. Dense checks are separate. No device
or elapsed-time comparison.

### Moving depth order, clipping and a pick-only edit

**Keep opening IDs independent of shutter colour.** Shifting the green
mark in the [crossing study](2026-12-20-card-support/cross-world.h)
changed 351 exposures and 13 picks, but only ten changes coincided.
Skipping writes when colour was unchanged left a stale hit. Frame 12
has identical source poses at all eight midpoints and a different
opening ID at one pixel.

Private CPU variant of projective.cpp, same stock.inc, add
`-DCROSSING_STUDY`. Two moving marks on a 48×32 canvas over 16 frames with a
sloped black blocker. Case 0: opaque crossing. Case 1: translucent
red and mirrored green, both clipped by depth. Case 2: same depth
fields, green shifted 3/8 pixel during frames 4–11 and half a pixel
at the opening of 12 only. No native launch or elapsed result.

[Work and checks](2026-12-20-card-support/cross.counts), `e9c7833e0`:

| Per case | Opaque | Translucent | Edited |
|---|---:|---:|---:|
| Detailed sample sites / 221,184 incl. openings | 38,924 | 51,192 | 51,143 |
| Sample footprint integrations | 13,518 | 8,445 | 8,608 |
| First midpoint instead of opening: wrong picks | 101 | 58 | 62 |
| Joint ring solves / 196,608 shutter sites | 1,234 | 1,600 | 1,609 |
| Exposures differing between policies / 24,576 | 934 | 1,315 | 1,323 |
| Largest code difference between policies | 89 | 45 | 45 |

[Row cuts](2026-12-20-card-support/cross-cuts.h) certify constant
support, slab membership and relative depth across closed pixel
squares. The [sample route](2026-12-20-card-support/cross-fold.h)
retests mixed spans for irrelevant boundaries before solving lanes.
It matches the scalar sample colour and ID at every site, not just
on average. The [area alternative](2026-12-20-card-support/cross-area.h)
reduces simple visible regions before resorting to two rings.
Against the independent sweep, max error below 2.56e-15 linear at
every pose; every rounded exposure agreed. The area result does
not replace sample picking. Count the other work: in case 2 the
sample route alone did 114,952 row divisions and 45,726 fixed
attempts; area used 561,893 extrema tests on mixed pixels.

[Repair](2026-12-20-card-support/cross-edit.h) keeps two 28-bit sums
in half-subnormal units and an opening tag in 8 B per endpoint,
196,608 B total. A second moment during the cold fold certifies
temporal constancy exactly; the 4,096 B bitset describes the donor
only. For translations of one ink, exclude shared full interiors
and shared exteriors. Replace just affected steps, subtracting the
known constant for a uniform donor; for varying donors rebuild all
eight if cheaper. Opening tags follow their own mask.

The revision used **7,857 scalar solves** (239 old, 6,702 new,
916 openings), visiting 1,219 endpoints and writing 354. A full
scalar redo would take 221,184 solves; the optimized full fold
above is a separate, cheaper work baseline. Both versions checked
against 442,368 independent scalar evaluations after repair, plus
a whole revised fold. Omitting pick-only writes at `5dae47578`
failed the opening control.

**Precision boundary.** Using the earlier fixed-depth translation
at `e0dcb5768` failed the global lane check. Rebase all three depth
intercepts as well as the shapes. The fixtures use small dyadic
coefficients. With a common slope 1/64 and intercepts 1/4 and
1/4 + 2⁻⁵⁴, translation to x=16.5 rounds both to the same double.
The true front is red; even a separate oracle given that local
input picks the green ordering. The negative control compares
before and after losing that separation. Do not generalize local
agreement to arbitrary global depth precision.

### Visibility before repair, then a second edit

**Prefer the single-film route for consecutive edits here.** A bit
certifying that the eight old colours were constant need not survive
a change. Reusing that bit without updating it passed 1→2 but failed
the very next 2→3 edit at `2d276cc20`. Dropping all these bits
cost only 52 additional scalar solves on 1→2 once visibility was
tested. It also removes the second moment from the initial fold.
This is a work/storage choice on this fixture, not an elapsed win.

[Receipt](2026-12-20-card-support/cross-chain.counts) at `036dceb18`,
same command as above. Compare the three 1→2 routes:

| Route | Scalar solves | Packed writes | Retained image + holds, B |
|---|---:|---:|---:|
| Swept rim only, certified donor | 7,857 | 354 | 200,704 |
| Rim and depth, certified donor | 2,628 | 354 | 200,704 |
| Rim and depth, no certificates | 2,680 | 354 | 196,608 |

On this translation the four depth tests do not change between
versions. [Intersect the rim](2026-12-20-card-support/cross-edit.h)
with the possible slab and remove sites where the blocker certainly
covers and precedes the moving ink. Use the extrema over the two
antipodal lane pairs for colour, only lane zero for the opening.
Charge 5,678 half-plane tests and 4,053 divisions to reject 3,980
clipped and 1,201 blocked candidates. The one-step control now reads
388 old endpoints instead of 1,219. For each omitted midpoint check
both colour and pick; for each omitted opening check the pick.
Off-lane opening colours are not outputs.

Replay 1→2→3→2→2→1→0→2 in one buffer. Variant 3 changes part of
the displacement and the red opacity in frame 10. Both directions
between 2 and 3 leave 11 frames alone, patch four with 757 scalar
solves and 93 writes, and redo one with a full fold (1,905 spans
forward, 1,903 back, 1,536 writes either way). The no-op writes
nothing. Moving to or from case 0 rebuilds all 16 frames. Across
eight states, 196,608 packed colour/ID results matched fresh folds.
All four variants separately matched the scalar and area references
within their respective criteria. The revision retains no earlier
film; it still requires the source descriptions to regenerate the
prior and current schedules. No persistence or crash-recovery claim.

### Rebuild a changed paint without rerendering the whole frame

For edits not proved to be simple translations, take the union of
the old and new visible supports of every changed mark across the
eight midpoints and the opening. Recompute all nine samples in a
single enclosing interval per affected row. A disjoint move must
erase its old footprint too. A changed blocker can change picks on
black background, so it still selects the entire frame.

[Same eight states](2026-12-20-card-support/cross-interval.counts)
at `0cb8ef59f`. The whole-row arm failed the localized paint
control at `445b82d90`. The clipped fold kept all packed outputs
exact, including the no-op. Compare only the rebuild portion:

| Transition | Packed writes, full → interval | Of which interval gaps | Fold spans, full → interval |
|---|---:|---:|---:|
| 2→3 | 1,536 → 343 | 33 | 1,905 → 1,426 |
| 3→2 | 1,536 → 343 | 33 | 1,903 → 1,424 |
| 1→0 | 24,576 → 7,899 | 740 | 28,672 → 23,632 |
| 0→2 | 24,576 → 7,899 | 740 | 31,843 → 27,766 |

The four-frame patch on 2↔3 still costs another 757 scalar
solves and 93 writes. Across the chain including cold setup,
fold input sites fell from 691,200 to 369,540, but **footprint
integrations stayed at 31,416**. The interval selector pays for
both versions at every step: 1→0 alone added 36,864 shape axes
and 59,986 visibility inequalities. Do not read a write reduction
as an elapsed speedup.

### Preserve stored edge coverage without dynamic polygons

The [single-plane projection](2026-12-20-card-support/cross-edge.h)
is algebraically correct for a rotated square. It is **not** an
exact replacement for the scalar clipping order. At `8362fc19f`
the stored result differed on 53 of 3,084 deliberately sensitive
placements around snap and rounding boundaries. This is a combined
count, not an incidence estimate or a failure of the continuous
quality policy.

At `0067d2237`, reuse the mark tests to remove walls proved
inactive with margin. Keep remaining walls in scalar order.
Stream the last clip directly into the original ordered triangle
sum. Two bounded vertex rings and the fan occupy 320 B in total
(not total stack use), with no dynamic polygons in this path.
The unrounded results matched the scalar control for all 3,084
placements and 153 additional multiple-wall cases.

[Across the same chain](2026-12-20-card-support/cross-edge.counts),
29,938 of the 31,416 fold integrations needed only one wall.
The other 1,478 used two each. That changes 125,664 scheduled
wall passes to 32,894, not the number of integrations. All packed
results and full-case sample checks still passed. This changes
the fold, **not** the isolated scalar evaluations in a rim patch,
the independent reference, or the alternative joint solver.

### Carry the same edge calculation through sparse repairs

[Isolated solve](2026-12-20-card-support/cross-repair.counts),
`58e315789`. Use the detailed pixel branch without row setup.
Opening-only repair still needs whole-pixel coverage for the layer
alpha, but only the first depth lane and no colour averaging.
The four-lane baseline at `22781df1d` failed the opening work check.
On all four variants, 786,432 isolated midpoint colours and
98,304 isolated opening IDs matched the scalar sample model exactly.
The separate full-fold audit still checks colour and ID at every
site. No change to the joint arm.

The four sparse transitions across the eight states need 6,874
individual solves. These made 33,920 ink depth evaluations, 6,252
footprint integrations and 6,438 wall passes (6,066 single-wall
cases). The cumulative 31,416 integrations in the full and interval
folds above are **additional** work. On the separate one-step
certified donor control the same 2,628 solves went from 21,024 to
13,356 ink depth evaluations and 3,992 to 2,496 integrations. The
new route also did 10,469 shape-axis tests. None of these counters
price a production shader or establish elapsed gains.

## Separate native control: generated ink over a view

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

### Metal results and provenance

Both independent Metal jobs passed. Verified the two local gate
summaries against Git, passing build and device statuses and all
nine executed Metal XML cases, with no skip, failure, lost job,
dirty checkout or change during the runs. The earlier L4 results
above are operator receipts, not locally retained pixel dumps.

* Card: `20261221-060110-c12-s3-card-1c8d596-8445`,
  `n4-view3d-pixels`. The five grey and ID pairs at top are also
  asserted on Metal by `FourMoversWithFixedCameraAndCards`.
* Ink: `20261221-060603-c12-s3-ink-21a74ce-14646`,
  `n4-view3d-pixels` and `n4-motion`. The captured comparisons
  run inside `LegacyOverlayAfterOverlayFree`; the separate
  `LocalInkOverStaticAndMovingViews` also executed.

These are separate experiments. The new card arm uses the whole
fold; the overlay comparison uses ordinary cards. Neither measured
the viewport transfer above. The later comparison pins are
`1c8d596a6` (card) and `21a74ce4f` (ink), after merging the sync limit fix and the thirty-seventh
landing, `347e50be3`. They are **not** the Vulkan trees. In
particular, the intervening view3d change touched pool sizing,
tail pages and retry handling. The shared pixels.cpp change uses
`PoolLimits::for_view` instead of constructing the size limits by
hand. The two witness patches themselves have the same stable
zero-context patch IDs on their respective native bases.

The independent adapter read found the same pixel map and nested
4/8-row bins at `0e7cb017e`. At integration keep overlay frame size
equal to the view's or compute the bound with the overlay's own size.
The adapter itself was not part of the earlier Vulkan trial.

### Integration rehearsal on fd5d303c9

Git-only, temporary index. Use original card `af304ddb8` and ink
`4b3e49ad7` changes from `60a36a37b`, not witness merges that
carry unrelated sync changes. The newer base differs from
`347e50be3` only in documents. Expected trees at this base alone:

* Card only: `2b7016ffdf1744325eddb0494bcced7bcc34139e`.
* Ink only: `9bfb1447580c3f91ad5b63be8a564dace0227848`.
* Card then ink: `8b4907fe7b2f9f6485d5207832a67e22ab2c23c6`.

At the adjacent edits in view3d/tests/pixels.cpp, keep the private
`register_plane_trial` followed by exactly one Fold enum with
Whole, Swept and Tier0. Retain `PoolLimits::for_view`. Applying
ink with one line of context after card gave the 11-path tree above.
Zero-context stable patch IDs against the respective opposite arm
were `67b9b51da` and `b93ddcf23`, unchanged from the originals;
`git diff --check` passed. This is not a combined device run.

Draft #612 at `9136ec64bbe06e5c214f5cb05ce9ce8745e2dd53` has
exactly that combined tree. Verified all ten original changes in
order by individual zero-context patch ID; its second commit
`3291b663d` has the isolated card tree. Independent static review
of the combined tree found no material problem. The rebuilt pins
matter: the new view3d assertions run within existing named cases.

### Combined native receipt for #612

The combined pin above passed on the mini at
`20261221-095515-c12-card-ink-9136ec6-66284`. Verified the
local tested SHA, Git tree, summary and individual statuses for
build, n4-view3d-pixels and n4-motion. No dirty state, changes,
gate errors or lost jobs. All six Metal XML cases ran to completion
without failures, errors or skips. These include the mover/card
and legacy-overlay assertions in the existing view tests and
LocalInkOverStaticAndMovingViews in the regions tests.

C12 operator reports hosted run 50741873510 at the same head
green on all ten jobs after one unit shard rerun for the unrelated
end_job timing failure. The landing coordinator accepted the pin
for composition. This does not establish a merge or a combined
Vulkan result: the latter needs explicit on-demand pixel and motion
jobs on the landing tree. The card arm is still a test witness;
the ink path is opt-in with dense fallback. No timing or default
change follows from this receipt.

### Vulkan on the thirty-ninth composition (#623)

Verified run `20261221-185704-t39-7931330-6286` at clean commit
`793133054fa7c813c02e68600ff50b3fae2ba026`, Git tree
`3bb8f0044f1b876485c187c946427a047d05333f`. This is the landing
candidate, **not** the earlier Metal tree. It contains #612 via
`9317fb291`; all eleven paths match `9136ec64b` exactly. The
composition also retains the updated admission retry helper from
main in view3d/tests/scratch.h.

Checked the tested pin, final summary and each L4 status against
the commit. Build, graph-check, n4-view3d-pixels and n4-motion
passed on palladion-l4-spot2. No dirty state, mid-run change,
lost jobs or gate errors. All 26 distinct Vulkan XML cases ran
to completion without errors, failures or skips: 20 GraphCheck
cases plus the same six cases as the earlier combined Metal run:

* ViewControl: LegacyOverlayAfterOverlayFree,
  FourMoversWithFixedCameraAndCards, DeepColourAndOpeningPick.
* RegionsGpu: ClusteredSubmissionPreservesColourAndOriginalIds,
  LocalInkOverStaticAndMovingViews,
  OrderedLocalCompositeMatchesEveryDisplayWordAndId.

The coordinator reports that the L4 alias moved to a replacement
machine during wake. This receipt establishes these jobs on that
run, not continuity with the prior landing's machine or validation
by the next premerge. It establishes neither a merge nor a Metal
run on this composed tree. The card witness and opt-in ink scope
are unchanged.

### Landed

#612 is on main through #623, merge `3cea7ff97`, tested head
`793133054`. Checked in git: `9136ec64b` is an ancestor of main and
its eleven paths are identical there. The coordinator reports the
premerge 55/55 and graph-check passing on L4 and Mac; those receipts
were not inspected here. The production card bug is still open: what
landed is its witness test, and the ink path stays opt-in.

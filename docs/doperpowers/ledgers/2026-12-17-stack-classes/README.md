# One fold per distinct ordered stack, not one per covered sample

Private [CPU experiment](cube.cpp), [representation and shading](classes.h),
6c3d74d7b, [CPU result](observed.txt). Run in an assigned Linux checkout:
`bash docs/doperpowers/ledgers/2026-12-17-stack-classes/run.sh`.
This is a favorable mechanism test, not a C11 measurement or production
render. The experiment reads the pinned [Cube Shell source](../../../../perf/c11/library/cube_shell/scene.py)
as a specification and checks its blob. It does not execute the SDK,
build a package or change the fixture.

## Result: favour fixed-view relighting, not a cold replacement

The slab and face-event routes agreed on every checked ordered sample
sequence, sample word, opening draw and resolved RGB8. Width 320, all
six beats (zero-based, excluding the two separate controls):

| beat | renders / holds | builds | fresh hits | local folds | class folds | tuple evaluations |
|---|---:|---:|---:|---:|---:|---:|
| 0 | 1 / 29 | 1 | 267,107 | 163,295 | 29,620 | 6,311 |
| 1 | 29 / 1 | 0 | 7,746,103 | 4,735,555 | 858,980 | 183,019 |
| 2 | 30 / 0 | 0 | 8,013,210 | 4,898,850 | 888,600 | 189,330 |
| 3 | 30 / 0 | 29 | 8,013,165 | 4,903,104 | 901,124 | 187,437 |
| 4 | 30 / 0 | 30 | 7,925,468 | 4,734,692 | 743,727 | 173,800 |
| 5 | 1 / 29 | 1 | 251,640 | 144,354 | 11,948 | 6,050 |
| total | 121 / 59 | 61 | 32,216,693 | 19,579,850 | 3,433,999 | 745,947 |

The 61 builds enumerate 14,809,221 active entries, with 47,771,618
sort comparisons on 4,314,764 events and 3,353,639 dictionary probes.
The peak book is 166,860 B before working storage. Replay reads
1,328,570 spans; expansion still writes all 6,969,600 pixels.
The orbit reaches **16** layers, the last representable slot. This
fixture cannot justify a universal cap. At the independent position
75 light revision, the opening book serves all 13,398 changed pixels
with no visibility work. Replacing the pick with one representative
draw per tuple gets 6,123 positions wrong there.

The **1920 opening** has 9,614,500 hits, 3,009,893 pixel-local folds
versus 36,162 class folds, 23,542 tuple evaluations, 137,961 spans
and a 1,327,860 B book. But a single build already enumerates 3,664,114
entries and compares 4,867,700 event pairs. For a one-off view, even
the same scan could fold spans directly without interning. These are
different operations, not additive time units. The strongest case is
many light versions on the **same** placement. Discarding draw identity
loses 352,880 opening picks at 1920. In the pinhole control, 6,102 of
7,540 hits change half4 under the actual view vector; reject that reuse.

At the matched 320 → 1920 opening, 36× as many pixels give 36.0×
as many hits but only 18.43× the local folds, 1.22× the class folds,
3.73× the tuple evaluations, 12.50× the spans and 6.20× the sort
comparisons. Don't scale discovery or replay by pixel count alone.

## Eligibility

The fixture has 216 copies of one flat unit box with side .9, three
uniform material/opacity classes, an orthographic camera and direct
illumination. At #490, [view preparation](../../../../cpp/render/view3d/src/prepare.cpp)
sets camera w to zero for orthographic and writes normalized
inverse-view Z to camBack. [The shader](../../../../shaders/tier1/tier1_geometry.slang)
takes camBack in that case, **not** a per-fragment world-to-eye vector.
With identical effective normals and material inputs, lighting is thus
independent of the box's position, including during a change of light
direction. For the three front normals +X, −Y, +Z, this gives at most
nine shading classes. No orientation or mirror changes inside a class.
No cards, masks, mixed domains, shadows, point lights, textures or
surface deformation.

This checker uses an analytical axis normal, not device interpolation.
A device version needs identical effective inputs under its actual
shading arithmetic. In particular, verify the normalized normal
including backface and mirroring signs. Flat *authoring* alone cannot
certify the interpolator. A change to flat varyings or one shade site
needs its own parity comparison. There is no license to group by equal
observed colours for one light. Perspective, varying normals, a
nonconstant view vector, or an unproved material must fall back.
The near-miss control changes only the camera model and checks
perspective half4s at sparse pixel centres. Curved surfaces like the
foundation bowl also fail the premise; no curved scene was run here.

## Two independent routes to visibility

The routes share the camera, conservative row candidates and the
four sample pairs imported directly from [the shader](../../../../shaders/common/palladion/msaa.slang).
The area and delivery probes use the same pinned table. A mutual
comparison would not detect a wrong shared grid or missing row.

* **Fresh:** project conservative row and column bounds. Test each
  candidate cube against the four standard sample rays by three slab
  intervals. The upper endpoint along camera back determines the
  visible side. Sort all hits by that endpoint, nearest first. Use
  a freshly shaded table per cube side, only 648 entries, not a GGX
  invocation per fragment. Report all sample hits and, separately,
  the cost of folding once per distinct lane stack **within a pixel**.
* **Compiled:** for each relevant scan row, visible side and sample,
  intersect the face plane with the family of parallel rays. Its two
  remaining coordinates are affine in screen x; impose the box
  inequalities and obtain two integer events. Consume sorted changes
  to a 216-bit active set per lane. Because the boxes are separated
  and camera back is (+,−,+), different x cells encountered by a ray
  are ordered by descending x; ties by ascending y then descending z.
  The moving corner is always extremal in the same directions. This
  is a geometric proof for this arrangement, not a draw-order rule.
  Reject overlapping boxes, unhandled view octants or coincident
  choice. Adjacent intervals of one rank must not claim the same
  sample; exact boundary ambiguity would require a consistent edge
  rule. The model does not reproduce native snapping or clipping.
  Test native capture as another way of obtaining these sequences.

Write each near-to-far sequence of class labels 1…9 in four-bit
fields (zero key for empty). Never sort by material, suppress repeated
labels or equate sums with different addition orders. Require at most
16 entries. Intern exact 64-bit sequences, then intern ordered tuples
of four 16-bit results. Compare full keys even on hash collisions.
A row span stores its exclusive end, pixel code, **separate** current
opening draw and padding in eight bytes. Equal colour with a different
draw starts a new span. Every input alpha is positive. New entity
numbers come from the current draw, not from a reused output ID. Check
a +1 renumbering and count errors from assigning a colour the first
entity it encountered. Never reuse a pixel code as proof of an ID.

Repaint nine classes for each light state, fold each distinct lane
key once and evaluate each unique ordered pixel once. Compare all
four sample stacks including emptiness, every stored half, opening
draw and packed RGB at every pixel. Expand spans even over the
background. CPU GGX model, normalized slerped light, pre-exposure
1/1.2, float front-to-back sums and transmittance, Tier 1 CPU half
rounding, display-linear backdrop, scene-weighted repository AgX
tables and sRGB8. This is not the native colour path or an encoder.

## Reading the counters

One 320×180 render per distinct scheduled position. Six 30-position
beats, 180 total: charge the opening, positions 31…150, and no work
or savings to the other 59 holds. Use the authored normalized sigmoid
for the light, corner and camera animations. Compile at opening; reuse
only through the end of the light motion (position 90). Rebuild even
for one moved box from 91 to 120, then for every orbit change through
150. The revised illumination control uses the same book at 75. The
1080p control is opening only. These are modeled sample times, not
a package hash or proof of native identity.

`sideTests` charges each row candidate × three sides × four samples;
`orderedEntries` counts enumerated active ranks before interning.
`peakB` is logical retained payload: two key arrays, spans, and 32-bit
row offsets, **not** the hash tables (two arrays of 131,072 32-bit
slots = 1 MiB), temporary events, sort or expansion scratch. Hash
probe bound 128, unique count bound 65,535 per table. A one-slot
control forces refusal. An actual implementation must cap event
and publication demand too and redo an unadmitted view freshly,
not return a partial picture. The checker prices no such GPU retry.
`tone` counts unique four-lane evaluations including background;
`cells` still count every output (at least four bytes each for
RGBA8; actual intermediates may be larger). This can help a private
terminal consumer, not an externally required dense Y10 product.
No time, throughput or physical storage claim.

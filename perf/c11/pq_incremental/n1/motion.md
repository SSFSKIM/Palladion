# Separate motion by source ordinal, not by cached pictures

The question is whether a small moving layer can change geometry, activity
and coverage in the middle of an eight-step shutter **without** either
regenerating the surrounding artwork or holding a packed opening image.
The [stationary and moving tracks](motion.cpp) must jointly reproduce
one **unsplit** stock Hybrid64 build at each instant. They are not two
independent images: there may be foreground scenery above the mover,
and an invisible edge below it can change its coverage.

This private control uses generated 256×144 DisplayLists, standard positions,
64×4 strips and black background. It exercises the actual CPU strip and
resolve arithmetic, not a package, device, timing or codec workload.
Use the private integrated `dbc8d4cfa` tree or its descendant containing
both the producer and [consumer](../../../pq_shot/motion_fold.h).
The regions CMake file on that tree includes the independent targets
after generating the pixel fragments. Build target `pq-motion-test`
and run `bin/pq-motion-test`; no package path is needed.

## What crosses a track boundary

1. The proposed moving slots need not be contiguous. Check every static
   slot in every list against an owned path value, affine, rule and
   premultiplied colour. A change of label alone does not miss. Source
   ordinal + 1 (before filtering) is the paint's point-owner tag. The
   receiver rebinds owners using **all** current opening labels, including
   zero. It holds output colour and tags, not reconstructed Y5.
2. At pass one, before deciding whether to emit a command, let `a,b`
   be the static and moving counts of distinct touching draws, saturated
   at two. The mobile sweep uses `min(2,a+b)` directly. The resolver
   uses complex arithmetic iff `a+b>=2`. A static coverage lookup needs
   the mask alternative iff `a==1 && b>0`: a locally complex edge was
   already masked, a self-mask is unchanged, and a gap has no edge to
   promote. Two moving draws over a static interior can make the cell
   complex without changing the static stream.
3. On first use, regenerate the promoted static **row** in Mask64 using
   saved flattened segments and row buckets; the winding depends on
   edges to the left. Keep that row for future seeks. Select only the
   promoted **cells** from it. This pays for masks outside the contact
   and can grow to nearly a second static encoding on broad travel.
4. Mark mobile span interiors **and** touches that emitted nothing.
   Keep one bit per pose for a new complex classification rather than
   retaining all eight moving count planes. Revisit old-only cells to
   restore static output. No adjacent-time assumption is made. An
   uncontacted pose of a cell can supply every hole in that cell.
   The K=1 and K=8 consumers merge sorted source cursors without
   copying a combined command, paint or coverage list.
5. Reject incompatible slots, an all-mobile proposal, or more than
   half the viewport in the old/new motion union. The last decision
   comes **after** discovery, so price it in addition to ordinary work.
   A refusal invalidates both histories. The next success sends a full
   result, not a patch against the last accepted exposure.

## Discriminators and accounting

* The coordinated negative `d03b33e44` deliberately keeps static Hybrid
  coverage after a class promotion. It disagreed at x=100, y=40, pose 1.
  `de1aef513` fixed that selection, not the contact scan. The [hidden
  edge](motion_test.cpp) covers both actual geometry behind an opaque
  layer and a sub-sample sliver: absence of moving commands is not a
  proof. `class_delta` is a count of packed pixel-steps different from
  an uncontacted pose, not a count of displayed errors.
* `97d61da03` passed all four controls, including two moving
  edges over an interior and idle discovery. It consumes pre-cull
  counts from each nonempty mobile row
  before scratch reuse. It still scans the old/new cell union. The
  sparse seek, exit, label-only edit, pan and broad-fill controls
  distinguish recovery work, retained state and abandoned work.
* Compare `source_u32` with `fresh_words` (headers + commands + coverage).
  `row_copy_u32` separately charges wide-command scratch → row → track
  and coverage row → track. `growth_u32` charges old output words when
  a track append exceeds capacity. These are logical copy counts, not
  bus measurements. Include paint arrays, sublists, ordinal reads,
  label traffic and static value checks separately. A key comparison
  counts one pair by its width, not two memory transactions.
* `retained_B` includes path copies, the static program, its prepared
  geometry, recovered alternatives and history; `buckets_B` and
  `alt_B` are subsets. `exposure_B` is additional storage live through
  consumption. `workspace_B` is the maximum named construction scratch
  (row and sublist capacities, temporary mobile builder); it does not
  overlap the consumer bank. A conservative named-buffer bound for
  an accepted visit is retained + exposure + max(workspace, consumer
  scratch), plus the receiver separately. It excludes transient vector
  growth, sorting temporaries, allocator, caller, stack and verification
  state. The independent fresh estimate omits stock builder internals.
  A full-size truth image, tagged pick rerun and skipped-lane checks
  are evidence only, never inputs to scheduling.

## Recompute instead of keeping two static representations

`Repair::OnDemand` retains a 16-bit **local static rank** per 4×4
cell, consulted only if exactly one static draw touched it. On a
promotion take the union of that rank (which may have emitted nothing)
and **all** ordinary commands touching the promoted cells. An ordinary
interior or occluder must not disappear when substituting the masked
stream. Rebuild those ranks once from their owned keys, sweep only
requested rows, then discard that representation on the next call.
This removes the standing bucket and mask arenas in exchange for the
owner table, selection and repeated geometry. `reflat_segments`,
`repair_u32` and `exposure_mask_B` are subsets of segments, source words
and exposure storage. The default keeps resident rows; never choose
between them on retained bytes alone.

## Transfer boundary: before or after stroke expansion

The separate `pq-illustration-test` uses the original C11 illustration
package via `PLD_MOTION_ILLUSTRATION` and optionally checks the opened
package key against `PLD_MOTION_HASH`. The target fixes the full
1920×1080 viewport; no cropped coordinate system or synthetic trajectory
enters its producer. The sample positions are eight shutter instants
**within** a frame. The closing hold uses the ordinary collapsed path.

* `Authored.ResidentRows` and `Authored.RankUnion` discover changes
  in expanded lists. A changed stroke
  often has an **identity transform** and different device points.
  Compare the paths too. Shared path identity saves comparisons only
  within an immutable, currently pinned input.
* `IllustrationProjection.BeforeExpansion` compares the [projected
  lists](motion_project.h) to a full bridge slot by slot, including
  labels, rules and all path data. First drop strokes suppressed by
  composition, then compare canonical Draw2 bytes after composition
  (including the stroke's scene map) under one resolver, frame size
  and precision policy. Trust the validated Worker's content hashes.
  Use original headers for the subset bridge. Rebind labels separately.
  A broad exposure, collapsed step or incompatible stationary list
  revokes the donor. A frame index never selects moving slots.
* `IllustrationProjection.IntoStrips` passes the two subsets directly
  without constructing a second dense Frame or rediscovering membership.
  The oracle alone uses the full bridge; equality is checked at the
  consumer boundary: current and previous support, every class decision,
  labels, ordered rank maps and every selected StripBuffer. This
  comparison does not itself run the fold or encode a video.

In the direct handoff, subset paths and their Draw vectors are temporary
through strip construction. Only the signature bank survives on the
projection side. Include it in live storage in addition to the producer,
and charge the selected bridge, label/tag stores, wire and comparison
bytes on their own terms. Logical inputs do not measure cache traffic;
an ordinary fallback after discovery still pays for that discovery.

## When no stationary list survives

The [band producer](motion_band.cpp) is a fresh exposure, not a cache
of the previous shot. On the private integrated tree `f9c1de8e4`,
build `pq-illustration-test` after configuring (the sweep, bucket and
bridge fragments are generated). Use the same illustration package
as above, with the filter
`Authored.Flight:Authored.GatedFlight:GateReach.*`. Flight starts with
already expanded inputs. GatedFlight includes the upstream alternative.

* First reject different **pre-occlusion** Hybrid classes. Within one
  aligned 4×4 cell, compare the visible command suffix back through a
  full opaque fill, or to exhaustion. The proof includes owner ordinal,
  paint, op and **all** aligned mask bits or opacity and point records.
  Equal spans need not start at the same column. Skipping payload
  comparison broke the packed result at (67,0), step 1 in `2c68fa104`.
  This proof preserves output, not diagnostics from hidden prefixes.
* ExactWords looks for earlier representatives, even after a change.
  On flight 200 there were 51 such returns but 726,652 adjacent matches.
  Adjacent lets the receiver simply extend the open run; Terminal only
  proves empty or top opaque fill. Compare each with its own discovery
  cost, not just the number of pixel poses replayed.
* Wide produces the **same** predecessor decisions as Adjacent, without
  per-cell last-command tables. Walk two 64×4 headers backwards, merging
  by paint rank then column, splitting a longer interval at the start
  of its shorter overlap. Each mismatch or opaque reset retires columns.
  A mask bit requests replay, not reuse. Only requested columns need
  entries in the receiver's command index. No resolved history
  crosses a row boundary.

## Expanding at first use

The [one-shot Gate](motion_gate.cpp) starts with a validated snapshot,
not the eager oracle. Keep all original ordinals, including zero-alpha
gaps, and bind every opening label independently of visibility. Its
draws can refer to local centrelines: do **not** pass them as ordinary
DisplayLists. Require positive device width ≤256 px and finite transformed
controls within ±65,536 px on both axes. The illustration control admits
only round caps with round joins. The bounded-miter experiment below
adds one other pair. All other strokes use the original eager bridge.

1. For round strokes pad the hull by the radius plus one pixel. Endpoint
   snaps choose another control. Round joins, normal crossings and
   clipped inner intersections stay within the radius of the centre
   hull, unlike unrestricted miters or square caps. The guard exceeds
   rounding over the admitted range and the sweep's 0.01 px X margin.
2. Reject Y first. Horizontal rejection is for the **entire** stroke.
   On the left all winding deltas apply at column zero and each closed
   contour has net zero crossings per half-open sample row. Hybrid64's
   gap test uses integer mask winding. Dropping individual offscreen
   edges, or extrapolating to a different filter or gap test, is unsafe.
3. At the first possible row, run the unchanged scene-space closure
   and device-space stroke and flatten. Free the outline immediately.
   A conservative start may precede actual contact: keep its bucketed
   geometry charged but inactive until the true first row. Release the
   physical Item after the last row. The complete compact palette is
   published up front, even for ranks that never acquire an Item.
   The active bitmap remains in **paint** order regardless of physical
   slot reuse. While pending,
   a rank owns an event link; once active it uses that word for its slot.

The gated oracle compares the original tagged stock headers, ordered
paint and every coverage operand, even behind opaque fills. A final
image comparison alone cannot catch a lost contact. The eager control
`61538e9d7` still expanded all 9,472 strokes. The Y-only `c4a3f6ee5`
passed both authored exposures and the reach check, skipping 4,352 stroke
calls per exposure; on flight 200 the output was 375,656 stroke points
instead of 682,656. With slot reuse and XY rejection at `b308f2cd7`,
flight 200 needed 808 physical slots and 4,290 expansions (315,120
stroke points). The 830 additional exclusions include eight whose
stock outlines also missed Y despite passing the conservative Y test.

Price the initial admission control transforms **and** those needed
by actual expansion. Gate retention includes recipe capacity, source
paths, Draw storage and labels. Item capacity is part of producer peak;
slot accesses, event links and recipe reads are separate logical work.
The gate-roll estimate adds retained inputs, named temporary paths,
rolling peak, receiver scratch and packet. It excludes Worker, snapshot,
receiver canvas, independent evidence, allocator and internal stroke
temporaries. Proof plus indexed replay bytes are neither that memory
estimate nor a timing.

## Independent transfer to a moving camera

The original 30 Hz C11
linearity scene counter-scales strokes as its camera zooms roughly 95×.
The samples fixed from the authored cues are 535 and 575 (zoom), 605
(tangent reveal), 978 and 1010 (restore). Use `Authored.Linearity`
with `PLD_MOTION_LINEARITY` and the verified `PLD_LINEARITY_HASH`.
Use the 2D overlay headers to establish camera motion, not the number
of 3D view steps. A collapsed exposure is not eight distinct poses.

For the camera comparison, use one fresh evaluator snapshot for both
stock and candidate. Separately record whether the Worker's snapshot
agrees: view-group composition can round differently before narrowing
to float, and a difference there would not measure stroke admission.
Count original ordinals in the emitted snapshot after stroke suppression.

The unchanged round-only transfer (`9e6b86f5c`, evidence `94616b5a6`)
found identical snapshots but **zero** eligible strokes out of 608.
The SDK defaults to a butt cap and miter join. Despite this, temporal
sharing reduced spatial replay from 7,589,790 to 2,753,409 pixel poses.
Admission and temporal reuse address different work.

The single extension at `e091cc1b3` admits butt caps with miter joins
only for limits L in [1,10]. Pad by radius × L plus the same pixel.
Stock emits an outer miter only if (1 + dot) × L² ≥ 2; its displacement
is radius × √(2 / (1 + dot)). Smooth interior joins turn round, cusp
flips bevel, and a closed two-point reversal has flat ends. Preserve
the complete device style for expansion, charging its recipe storage.
Compare with the original five positions, not easier replacement shots.
The baseline's 160 Y rejects eliminated only 3,216 of 205,600 fresh
segments. The larger opportunity is avoiding the scan and residency
of 224,290 expanded outline points against 59,337 centre controls.
Charge both the new admission scan and retransforming survivors.
The joint control passed four checks at `7a567bb3a` (receipt
`4d7fcbcce`). It expanded 291 of 608 strokes but still made 220,446
outline points. The meaningful changes were 284,627 → 115,830
control/device/hull visits outside flatten and a largest named
footprint of 2,901,422 → 2,107,550 bytes.

## Overlay reuse does not imply a held backdrop

[Damage](motion_damage.h) is specific to the two-colour CPU edge
`8(x+sx)+y+sy < edge8+5k` at the standard four positions. It bounds
changes between **exposures**, not the motion of the overlay. Its
[independent checks](motion_damage_test.cpp) use the sample coordinates
directly. The projected replay must still visit every cold, current
or prior-only overlay cell. In the remainder it may evaluate the static
overlay once, but not reuse the old **picture** wherever the view changes.

* At each sample the integer phase is 3, 7, 1 or 5 in sample order.
  Subtracting 5k for the eight instants gives extrema −34 and +7.
  A sample changes iff its integer coordinate lies between the two
  edge thresholds (lower inclusive, upper exclusive). For 11100 ↔
  11900, exact row spans contain 113,535 pixels in 7,323 cells, versus
  259,200 pixels in their bounding rectangle. These are geometric
  counts before overlay union and occlusion. Each row needs only
  two endpoints. A jump to a different edge model invalidates this proof.
* For a static packed overlay, area alpha one bypasses scene colour.
  Otherwise include each changed sample with nonzero transmission.
  If **all** point alphas are one, the normalized weights are four
  quarters, not zero. A uniform overlay lets lanes share the packed
  overlay, not its backdrop. Under an empty overlay at (1420,540) the
  bright sample count changes from 0 to 26 of 32, while the rightmost
  lane of the same cell ends with only 7.
* The support predicate assumes the same arithmetic route. If a step
  changes between direct backdrop and an edge record, also invalidate
  nonopaque colour on that route transition. Even changing only the
  sample with zero weight can switch three ordered float32 products
  by one third of 3.5 into a direct 3.5. Compare linear bits before
  quantization, not just encoded output.
* Resolve the **current** opening label by original ordinal. A zero
  label selects the view ID at sample zero even under an opaque overlay.
  Rebinding a formerly nonzero label to zero can expose a view ID
  without any geometric motion. Refresh that independently of colour.

The combined CPU witness passed five checks at `b7cc909b2`. For the
two hot visits, receipt `e23c49497` records 79,491 additional overlay
sites. An overlay-only update would have left 43,895 stale colour
and 41,227 stale resolved-pick pixel-visits. The sets may overlap.
Eight conservative edge/direct repairs are not eight proven errors.

## Borrowing the line before coverage quantization

The [cut stream](motion_cut.h) is independent geometry for a possible
different estimator, **not** a replacement for I4 or a way to recover
a line from a packed record. A line may vanish from all emitted
commands or have the same area and four point tests as another line.
Consequently identical packed runs, adjacent role maps and point
owners do not authorize carrying this geometry to a later instant.

The [collector](motion_cut_detail.h) observes each draw at the existing
sort of the sweep's tile links. The input is the actual flattened
device path, including the stock expansion of strokes, not the original
Bezier or an approximate reconstruction through alpha. Each link gives
a conservative pixel range. For each pixel-row midpoint, start with
the winding from pieces entirely to the left, add local ray crossings,
then add a spanning piece to the prefix **only** on its final tile.
An exact midpoint tie takes a symbolic step in +x, then +y. This is a
topological side convention, not a change to the stock sample tie rule.

* Require one contacting segment, no endpoint inside the pixel, and
  a strict straddle of its open square. For a directed segment let
  positive mean a positive cross product in numerical device coordinates.
  Counting downward crossings as +1 from the left gives
  `W_negative = W_positive + 1`. The ray fixes one side's winding.
  Apply the actual fill rule to both; a nonzero transition from 1 to
  2 is not a cut. Swap the original endpoints if necessary to put ink
  on the positive side. Keep the original draw ordinal and premultiplied
  paint's opacity, not a quantized coverage product.
* A different active draw covering even the entire square disqualifies
  it. Claim both conservative contacts and filled interiors, including
  gaps with no local edges. Revoke provisional cuts covered by later
  draws before handing out the row. Multiple contacts can be conservative
  near-misses. A rejected pixel says nothing about which estimator wins.
* `candidates` counts distinct contacted pixels, not partially opaque
  pixels. Reasons are exclusive. Charge the left-prefix piece scan,
  link, contact, ray and gap work as well as provisional writes, later
  compaction and 28 bytes per delivered record. The extra peak counts
  the row masks, local winding workspace and vector capacity, not the
  independent oracle, allocator or transient growth. The stock row and
  exact oriented endpoints are borrowed for one callback. Any longer
  dictionary or temporal identity needs its own storage and proof.

## Cold packets for sparse cut geometry

[The row codec](motion_cut_wire.h) is an **additional** payload beside
stock coverage. It does not encode paint RGB, stock point decisions,
packed run identity or picks. It preserves each cut's original ordinal,
opacity, oriented endpoints and pixel coordinate, in visitation order.
The only contract shared by sender and receiver is the 1920×1080 strip
layout and packet format. No palette, dictionary, adjacent row, previous
pose or live geometry is needed at decode.

* A packet starts with little-endian uint16 strip index and expanded
  record count. Even an empty row costs four bytes. The caller frames
  each packet; random indexing across a concatenation is not included.
* One 16-bit group word stores x, local y and a three-bit prediction
  mode. Start with a new paint (16-bit ordinal, opacity one or explicit
  binary32) and four binary32 endpoint coordinates. Subsequent groups
  may keep the previous paint and replace the line, reuse its end as
  the next start or vice versa, or repeat the entire oriented key.
  Compare float **bits**: a reversed edge, changed opacity or signed
  zero must round-trip, not just give a similar line equation.
* A two-byte prefix can extend one group to contiguous horizontal,
  vertical or diagonal addresses. Test successive input pairs; no
  resorting or prediction across packet boundaries. Count each prefix,
  group and literal, including repeated keys separated by gaps. Charge
  vector relocation separately. Encoder peak includes old and new
  capacities at growth; decoder state includes its borrowed byte span
  and one expanded edge. Neither includes the producer, consumer,
  verifier, allocator metadata or scalar register temporaries.
* Compare `wire_B` with both `direct_B` (28 bytes per emitted cut)
  and `stock_B` (headers, commands and coverage for the entire pose).
  Fewer bytes than direct does not imply fewer bytes than stock.
  [FineTraces](motion_cut_wire_test.cpp) compares **active-strip**
  sizes: frequent short direction changes cost endpoints where one
  ALPHA column can describe all four pixel rows at once. Don't charge
  the empty stock rows of the rest of the frame to this comparison.

## Which rejected cuts need more than one line?

The one-segment screen test is sufficient, not necessary. On the
200/201 illustration pair, `510946e02` reports 4,916,302 piece/pixel
incidences at 2,988,153 distinct contacts. Of these, 99,384 solo
multiple contacts already consume at least one excess incidence each.
So at least 785,043 of 2,613,808 overlap contacts have just **one**
piece incidence and other draws covering the entire pixel. This does
not say they are visible. It gives no lower bound on the visible
partial population; the same argument gives zero for 535/536.

The [reducer](motion_transmission.h) instead classifies the spatial
field `T = product(1 − opacity × inside)` on a trusted partition of
the pixel into convex, positive-area CCW cells. Include cells with zero
transmission. The product concerns only the backdrop estimator. It
**does not** commute the actual paint operations, replace the eight
packed words or owner, or define the shutter run key.

* Normalize only within a step. A uniform positive factor cancels
  from conditioned area and first moments, even for an intervening
  translucent layer. Constant zero has no defined visible backdrop;
  count it explicitly when the packed area alpha is below one.
* With two distinct levels, a straight separator must contain an edge
  of some darker cell. Test the supporting lines of those edges against
  every vertex on both sides. Convexity proves containment. A stripe
  or checkerboard does not reduce just because it has two values.
  Store the higher level as scale, orient the line toward the lower
  level and carry opacity (high − low) / high. Never let conversion to
  binary64 turn a positive transmitted side into zero.
* The test uses the supplied geometry, not an epsilon to discard small
  faces. Distinguish inseparable fields, three or more levels and
  representation losses from unresolved predicates and missing input.
  The full-cell reference must remain available independently of the
  reduction; a whole-pixel substitute is not ground truth for a
  complex field.
* Visit all 16 instants of all 16,200 sampled coordinates **before**
  any qualification. `retained_partial` counts uncertified partial
  steps at sites where at least one instant passed the original cut
  test. `never_partial` counts the omitted cohort. The original
  747 + 69 unknown partial steps measure only the first population.
  Draw, leg and whole-layer bins overlap and must not be summed.

Receipt `13ec7a1f8`: the bins matched the independent reader by
kind. Illustration's 747 retained unknown partials became 55 uniform,
26 lines, 664 complex and 2 uncertain. Its **other** 896 partials
were 64 uniform, 520 lines and 312 complex. Zoom's retained 69 were
9 lines and 60 complex; the other 21 were 1 line and 20 complex.
There were no missing arrangements or zero-transmission conflicts.
Do not pool these counts with packed-clear geometry.

## Transporting the discontinuities

[The signed boundary packet](wire.h) starts on the **sender** with
the full field, not with the 3D reference or the retained raw colours.
This tests the information needed across the seam, not the cost of
building a field directly from artwork. The decoder has no access to
the cell partition. Origin, orientation and scale must agree across
the seam:

1. A CCW cell contributes its transmission on each directed boundary
   against exterior zero. Group exactly coincident straight supports.
   Process endpoint events in lexicographic order, exits before entries;
   the jump on an interval is left transmission minus right transmission.
   Different subdivisions on opposite sides therefore cancel. Failure
   to prove coincidence leaves separate contributions, never an averaged
   coordinate or a snapped seam.
2. Each term represents a triangle from the pixel origin to the two
   endpoints. Include the square walls. Only exactly radial edges have
   zero signed contribution. If endpoints are reversed for canonical
   orientation, negate the jump too. Multiply by **signed** triangle
   measure, including for the first moments. A small surviving region
   opposite the origin can be the difference of much larger terms.
3. A rounded binary64 subtraction may not preserve both positive
   transmission levels. Carry its signed residual separately. This
   preserves the input doubles, not arbitrary real-valued geometry.
   A four-byte count and two-byte tokens refer to two bounded 16-entry
   tables and literal binary64 coordinates/magnitudes. Tables reset
   for every pixel-pose. No association to the preceding step or
   approximation by point taps is required.
4. `WireBill` separates the full cell geometry, encoded bytes and
   decoded fan storage. The sender scans carriers linearly and sorts
   endpoint events; these are real costs, not a proposed native fast
   path. The named sender peak excludes allocator overhead, transient
   growth and sort stack. Pixel/pose dispatch, stock records, creation
   of the input field and 3D polygon intersection are separate bills.

Receipt `cbb57ca9b`: 43,610 and 5,264 supplemental bytes for 984 and
80 nonopaque complex/uncertain visits. This **selected** comparison
cannot price an all-address handoff: the classification itself came
from the arrangement. The direct source experiment at the same pin
produced 3,541 and 336 fans at those sites, not necessarily the same
decomposition, even when the transmitted fields agree.

## Direct ordered handoff

[The direct codec](beam_wire.h) supersedes the private literal control
in `9eae40c33`. Both sides must use the same variant: the harness's
outer framing does not distinguish them. It consumes only sorted
addresses and sixteen original records per site. Neither the chart
of transmission classes nor the old qualified-site list enters it.
An interior jump passing through the fan anchor can leave **only
wall fans**, so preserve the sender's explicit nonuniform type.

* Position deltas refer to x-major addresses, not input traversal
  of a framebuffer. The count, addresses and one shared selector byte
  per site are separate costs. The other predictors reset per site.
* Stock half words and opening-owner words are independent. Each
  channel uses zero, one opening update, a 16-bit change mask, or
  literals when deltas would cost more. Changes to just one point
  record, just an owner, or just the backdrop program must survive.
* A mixed type sequence costs 32 bits. A boundary may reuse the last
  boundary at this address only if **all ordered bits** of its fans
  agree. This does not coalesce shutter runs. Each fresh fan carries
  five three-bit selectors and its weight sign. Encode +0 and +1
  directly; otherwise use binary64 literals or the five most recent
  literals for coordinates or magnitudes. Keep negative zero.
* Sum `count_B + address_B + modes_B + raw_B + owner_B + tags_B +
  geometry_B` for the actual body. Add external framing once. Payload
  size is not the receiver's resident size: this driver materializes
  all sixteen records and their vectors. Growth copies and named
  scratch are reported separately. No timing or device claim follows.

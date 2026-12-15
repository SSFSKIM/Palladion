# A2's reads: findings, cases and pixel tallies

C3 V7's A2 (`c3/v7-clip-weld`): each read's findings with their resolutions, and the review's cases
drawn through the CPU path. Moved from the pull request's body, which GitHub's size limit could not
hold whole; the text and every number are as the body stated them. Sections named here
("Acceptance", "Past K5.d's switch", "item 4 above") are the body's.

## Review findings and their resolutions

The first review (high, over 6a4bd7d54):
- **Important 1, the weld decided on plain values past K5.d's switch.** C3 ruled route (a). The clip returns each seam with both its forms. `decide_rebase` decides each seam again with the stroker's own test on the re-based values, and recuts the seam's subpath where the decision differs. The anchor and the stroke's cull count every seam's closing piece. See "Past K5.d's switch" below.
- **Important 2, the implicit closing edge.** The clip cuts the stroker's closing edge as an authored segment, so a closed curve whose authored edges all miss the box still draws its closing edge. Trunk had this defect already for an untrimmed closed curve (it clipped the curve and dropped the whole draw), so this PR fixes it there too. The frames are in the next section.
- **Nit 3, signed-zero bounds after a weld.** The bounds are taken again as a pass over what is returned, so `min` and `max` see the points in written order.

The narrow review (over 6a4bd7d54..5a8fb95c1):
1. **Ends float32 cannot hold invented closure.** Manim accepts an infinite bound (`inf <= inf`) and a NaN in x. Fixed: a subpath closes only where the snapshot's narrowing keeps it whole from its first point to its last. `AnEndFloat32CannotHoldClosesNothing`; `AFarChordIsDrawnOnlyWhereFloat32HoldsIt` passes unchanged.
2. **A point float32 cannot hold between the ends** breaks the uncut draw, yet closure was still inferred. Fixed by the same rule. `APointBetweenTheEndsFloat32CannotHoldClosesNothing`.
3. **The single-chord tests ignored implicit closure.** C3 ruled that the closing piece is kept, with no one-segment rule. `ADecisionIsAComparisonOfWorldCoordinates` and `LocalDoublesCoarserThanTheMarginCannotCoverTheFrame` now state the closure. The sweep checks the authored piece with every existing check, adds the closing piece's check, counts its failures and runs all five sizes.
4. **`stroke_draws` dereferenced an absent draws vector** (a test helper). It now reads one as none.

The final review (high, over 6a4bd7d54..b4b9fc450):
1. **The gate refused a seam the re-based stroker closes** where the scene map holds a coefficient only as a float32 subnormal. A re-based draw composes the map's double coefficients with q0 before narrowing, so its images move by up to 2^-150 |q0|, which the gate's relative terms missed. The review's case needs coordinates near 2.5e38. Fixed in 2ebfab77d: `off` gains 2^-149 (reach + 1). `TheGateAllowsForACoefficientFloat32HoldsOnlyBelowItsNormalRange` holds the review's case; it failed before the fix. The sweep's and the gate sweep's counts are unchanged.
2. **A joined run can be closed again by the stroker.** The stroker tests a cut run's ends as it tests a subpath's, so where a joined run's two cuts on the box pass its test, it draws a chord Manim never draws. The review's case is a zoom of 1024 about (32768, 131072). This is #257's second point.
   - C3 overruled shipping with it, and it is fixed by the guard: f554c27c9, narrowed in decbe17c4 after the confirm read. Where the run the closed form ends with has two ends that pass the stroker's test, and the chord between them can reach the frame, the subpath is written open, as on trunk, at the plain decision and past the switch.
   - `AJoinedRunTheStrokerWouldCloseIsNotWritten` holds the review's case. It failed before the fix, with the chord (−128, −512) → (128, 512) through the frame.
   - What the guard costs: the subpaths it reopens draw as on trunk, without the weld's closing edge and join. That takes a run whose chord can reach the frame, in the range above, or a frame float32 cannot resolve at the plot's coordinates.
   - What remains is trunk's own (limit 4).
3. **Nit: the decision copies the candidate subpath** to run `narrowed_path` and `stroker_closures` on it. That is the mechanism ruled for this wave (narrowed_path on the authored range, then stroker_closures), so the stroker's predicate stays authoritative. Its cost belongs to the pan rows, which are still owed, and A2p's arms show no change beyond their spread.

The confirm read (high, over 2ebfab77d..f554c27c9) found two cases where the guard, by reopening a weld, lets the open form's own run be closed with a chord across the frame. C3's rule for them: fix one that draws a frame trunk doesn't, log one that draws trunk's frame. Both were rendered at trunk, at b4b9fc450 (before the guard) and at the head:
1. **Both of the weld's ends on one edge of the box** (the loop (0, −16) → (128, 0) → (8, 640) → (−8, 640) → (−128, 0) → (0, −16), over 1024, in the review's frame). Reopened, each run goes from the seam to a cut, and the stroker closes both with chords across the frame.
   - Untrimmed, f554c27c9 drew trunk's frame (121,616 lit pixels in both).
   - With the trim held whole, trunk draws the whole curve, a blank frame. f554c27c9 cut it and drew the two chords, which is a frame trunk doesn't draw.
   - **Fixed in decbe17c4.** The guard tests the run only where its chord can reach the frame (since 6469ee8f7 and 6a4a9b8fb, judged on the ends as the snapshot writes them, against three quarters of the box), and the box holds the frame plus twice the stroke's reach, so a chord along an edge stays off the frame. `AJoinedRunWhoseChordStaysOffTheFrameIsWritten` failed at f554c27c9. It covers the 2^7-frame box and a box grown by a reach of 300.
2. **Past the switch, `view_cut` re-cuts the run** (a frame 16 tall at a zoom of 65536 about (0, 8192)). At f554c27c9 the guard tested the clip's ends, which lie on opposite edges, and reopened the weld. A run `view_cut` leaves, from the seam to its own edge, was then closed with a chord through the frame's centre.
   - Trunk draws that chord too, trimmed and untrimmed, and f554c27c9 was 0 px from trunk, so the case was logged as residue.
   - **Gone since 6469ee8f7.** Past the switch, the guard is taken on the runs `view_cut` leaves of the closed form. Their chords stay off the frame, so the weld is kept and no chord is drawn.
   - Drawn at 2e89090bb, trimmed and untrimmed, the head lights 8,153 pixels against trunk's 11,923. It lights none that trunk does not. The 3,770 that only trunk lights are its chord: a vertical line from the seam, rows 0–948 and columns 538–541 of 1080. b4b9fc450, before the guard, was the same 3,776 pixels from trunk. Nothing of the case is left for #2.

The medium read of decbe17c4 found two cases where the guard's exemption kept a weld whose chord the stroker draws across the frame. Both were drawn at trunk, 6a4bd7d54, b4b9fc450 and decbe17c4. Trunk draws a blank frame in both, and the other three draw the chord, trimmed and untrimmed, so both were fixed in 6469ee8f7, each with a test seen failing at decbe17c4 (below). Drawn again at 2e89090bb, the head draws trunk's blank frame in both, trimmed and untrimmed:
1. **Past the switch, `view_cut` moves the run's ends to opposite edges.** The case: a frame 16 tall at a zoom of 1024 about (32768, 131072), the node there, a stroke reaching 0.125; the loop (−15, 15), (32, 15), (32, 2304), (−32, 2304), (−32, −15), (−15, −15), (−15, 15), over 1024.
   - The clip's run ends at (±32, 2048), on the box's top edge, so the plain draw keeps the weld, its chord off the frame.
   - Past the switch, the stroker receives what `view_cut` leaves of the run: (−16.125, −15) → (−15, −15) → (−15, 15) → (16.125, 15). It closes that run with a diagonal through the frame's centre (26,118 lit pixels).
   - **Fixed.** `decide_rebase` takes the guard on each run of three points or more that `view_cut` leaves of the closed run (`rebased_seam_shows_chord`), and writes this seam open. `PastTheSwitchAViewCutRunsChordIsTested` holds the case.
2. **Narrowing moves a cut onto the frame** (below the switch). The case: a frame F = 2^-23 across, the plot at local y 256 placed 256 down; the loop (−2, −128), (2, −128), (2, 256), (−2, 256), (−2, −128), times F, 256 added to y.
   - The run's ends are cuts at local y 256 + 2^-16, on the box's top edge in double. float32 rounds that tie to 256, which is world y 0, and the stroker closes the ends (4F apart) with a chord across the frame (4,096 lit pixels).
   - **Fixed.** The guard judges the ends narrowed and placed, against three quarters of the box, with a margin for the float32 placement. `ANarrowedRunEndOnTheFrameIsTested` holds the case.
   - One rule covers both findings: the guard judges the chord the stroker would actually draw, from the ends it receives.

The medium read of 6469ee8f7 found one more case. The guard of 6469ee8f7 imaged the ends through the world's double coefficients, but the renderer places them through the float32 transform the snapshot writes.
- **The case:** a frame F = 2^-36 across, with world and scene map (x, 1.25u·y − 400F), where u = 2^-149 is float32's least subnormal. The loop (−2, 240), (2, 240), (2, 400), (256, 400), (256, 512), (−256, 512), (−256, 400), (−2, 400), (−2, 240) is scaled by (F, F/u).
- **What goes wrong:** its run's two cuts lie on the box's two x edges at world y 100F, beyond three quarters of the box in double. The snapshot writes 1.25u as u, which places both cuts at y 0, on the frame. They are 256F apart, inside the absolute tolerance, so the stroker closes them with a chord across the frame. Drawn at 1024x1024, trimmed and untrimmed, trunk and the head draw a blank frame, and 6469ee8f7 draws the chord (4,096 lit pixels).
- **Fixed in 6a4a9b8fb, by construction:** the guard places the ends through the transform as written (item 4 above). `TheGuardPlacesTheEndsThroughTheTransformAsWritten` holds the case, seen failing at 6469ee8f7 (below).
- `AJoinedRunTheStrokerWouldCloseIsNotWritten` is strengthened, not a test seen failing: it now states that its scene map and its transform differ, and that the guard judges the frame's coordinates. In the scene map's units both of its run's ends lie beyond the box, so a guard judged there would never test the run. Its new assertions pass at 6469ee8f7 too.
The medium read of 6a4a9b8fb found two more:
1. **The margin's term of the bound opened a weld that 6469ee8f7 kept.** The case: a 4x4 frame at a world scale of 1024, its scene 131072 out on both axes, a round stroke 1/64 wide, below the switch. The polyline is (0, −1), (128, −1), (128, Y), (640, Y), (640, 640), (−640, 640), (−640, Y), (−128, Y), (−128, −1), (0, −1), over 1024, with Y = 384 + 2^-11.
   - The run's ends image to (±512, Y). With the bound in the margin, the threshold was 384.0007, above Y (384.0005), so the guard opened the weld. Each open run's cut lies within the stroker's tolerance of the seam, so the stroker closed both runs with chords through the frame.
   - Drawn at 1080x1080, 6a4a9b8fb draws the two chords both trimmed and untrimmed (13,532 lit pixels). Untrimmed, trunk clips the curve and draws the same chords, 0 px from 6a4a9b8fb. With the trim held whole, trunk draws the whole curve, of which the frame shows one edge (6,480 lit pixels). There 6a4a9b8fb drew a frame trunk does not.
   - **Fixed in d811796f0:** the margin is 2^-20 of the images' magnitudes alone. `TheMarginIsTheImagesMagnitudesAlone` holds the case, seen failing at 6a4a9b8fb (below). The head draws trunk's whole curve trimmed and untrimmed, 0 px from it, as 6469ee8f7 did.
2. **Output aspect (logged; older than A2).** Both renderers scale both axes by the output's width over the frame's. A 16:9 frame drawn at 1080x1920 therefore shows y up to 14.22, beyond the frame, and the clip's boxes (trunk's included) assume the output's aspect matches the frame's.
   - The case: a zoom of 1024 about (131072, 131072), a round stroke 0.1 wide, the loop (0, −1), (3, −1), (3, 1500), (−3, 1500), (−3, −1), (0, −1), over 1024, re-based about q0 = 0. The view cut leaves a run ending at (±3, 9.05). Those ends close in scene units and lie beyond the guard's 6.8, so the stroker draws a horizontal line at about row 349 of 1920.
   - That is the reader's computation, re-based about q0 = 0. Drawn as a scene at 1080x1920 and at 1920x1080, the case stays below the switch (`past_switch` 0), and no horizontal line appears. There the head draws the curve itself at both aspects, trimmed and untrimmed alike: its two sides to the output's edge and its bottom edge (20,218 and 30,224 lit pixels). Trunk adds #257 chords from the seam at both aspects.
   - Main filed the cure as #360, for C12's delegate. Where the output size is resolved, a matching aspect will be enforced to within one pixel of rounding, and any other aspect refused by name. The guard notes that it relies on this.

**Tests seen failing.** On the head (d811796f0, merged with main), its tests were run against each earlier source of the four files (`curve_clip.cpp`, `curve_clip.h`, `frame_snapshot.cpp`, `scene_impl.h`):
- at decbe17c4's: `ANarrowedRunEndOnTheFrameIsTested` (the chord from (2.4e-7, 0) to (−2.4e-7, 0)), `PastTheSwitchAViewCutRunsChordIsTested` (the chord from (16.125, 15) to (−16.125, −15)) and `TheMarginIsTheImagesMagnitudesAlone` (two chords from (±512, 384.0005) to (0, −1));
- at 6469ee8f7's: `TheGuardPlacesTheEndsThroughTheTransformAsWritten` (the chord from (1.9e-9, 0) to (−1.9e-9, 0));
- at 6a4a9b8fb's: `TheMarginIsTheImagesMagnitudesAlone` (the same two chords).

Two tests are strengthened, not seen failing: `AJoinedRunTheStrokerWouldCloseIsNotWritten` (its scene map against its transform, and a check past the switch) and `AJoinedRunWhoseChordStaysOffTheFrameIsWritten` (a check past the switch). Both pass at every one of those sources.

Two expectations followed the guard's ends as written, in 2e89090bb:
- `ADecisionIsAComparisonOfWorldCoordinates` is trunk's test again, plus a comment. Float32's step at 1e12 writes its ends and crossings as one point at the frame's centre, so the guard writes trunk's authored piece alone.
- In `ACutsSeamsRecutToTheOtherFormAndBack`, the fifth loop's run ends at x −10 and −7.99, both beyond three quarters of the box on its left, so its weld is kept (three reopened, not four).

- **C3's bound for the next read:**
  - A finding that needs subnormal or non-finite coefficients, or scales outside float32's normal range, is degenerate. It is logged, not fixed, unless the construction already covers it, as it covers this one.
  - An introduced wrong frame at an ordinary scale gets priced options, not another round: dropping the exemption against keeping it.

## The review's cases, drawn

Every frame goes through the CPU path. Pixel counts are given as under Acceptance: (pixels more than 8 codes apart, pixels apart at all, largest difference). Trunk is 7444e3931, and main at cbdcfcf9a from 2e89090bb on; 6a4bd7d54 is this PR before the review, and b4b9fc450 is this PR before the guard. A2's cpp/eval and cpp/curve hunks at 6b156815e are those of 2e89090bb but for one comment in `chord_stays_off`, so the frames were not drawn again after the merge of 20f437951. Each frame below was drawn again at 2e89090bb against main at cbdcfcf9a, with the same counts as stated. The one exception is the confirm read's second case, which changed in 6469ee8f7. 6a4bd7d54's and b4b9fc450's binaries cannot read the merged SDK's packages (schema 30 against 29), so their counts are from decbe17c4's round. 6469ee8f7 and 6a4a9b8fb are drawn as their guards: the merged head built with their sources of the four files.

- **Important 2.** This is the review's scenario: three sides of a square 0.625 across, about y = 2^17, whose ends are within the stroker's tolerance there. The frame is 4/1024 tall, the stroke is 0.0002 wide, and the draw is below the switch. With the open side at x = 0, the closing edge runs through the frame's centre.
  - Trunk draws its whole curve (trimmed, which trunk leaves whole) with the closing edge: 60,480 lit pixels. It draws the untrimmed curve without it: 0.
  - 6a4bd7d54 draws neither: 0 lit pixels, trimmed or not.
  - The head draws the closing edge both trimmed and untrimmed, each 0 pixels apart from trunk's whole curve.
  - With the open side at x = 0.55, the closing edge misses the frame, and all three trees draw an empty frame.
- **Important 1, past the switch.** The view group is centred at (0.4, 0.3), and `pld-scene verify` counts the draw past the switch at every frame. The rectangle has sides 0.025 apart at local x 2^19.
  - 6a4bd7d54 welds it on the plain values and draws a closing edge 0.025 long: 44 pixels differ, at the bottom corners.
  - The head decides on the re-based values, leaves it open, and draws trunk's frame: 0 pixels apart.
  - Below the switch, the three trees are at most 4 codes apart (1,080 pixels along the band's edges). There the head and 6a4bd7d54 weld the rectangle, as `TheSameRectangleBelowTheSwitchIsWelded` asserts, where trunk draws its cut pieces open.
- **The reverse case, past the switch** (sides at 2^19 + 1/32 ∓ 4e-7). The head joins it, as the stroker's test on the re-based ends decides (`PastTheSwitchASeamThePlainFormLeftOpenIsJoined`). It is 32 pixels apart from trunk and from 6a4bd7d54, at the bottom corners. Trunk's whole curve gives no reference here: past the switch, trunk cuts the stroke to the view (limit 3), which loses the join, so its trimmed whole curve draws the same open frame.
- **The anchor moves, past the switch.** A seam the plain form leaves open has a closing piece that moves q0's x from 2^19 + 0.001 to 2^19, the frame's centre. Trunk, 6a4bd7d54 and the head draw the same frame, 0 pixels apart.
- **The final review's finding 2** (the frame 4/1024 tall about (32768, 131072), the node there). b4b9fc450 draws the joined run's chord through the frame: 62,640 lit pixels. Trunk and the head draw a blank frame, trimmed and untrimmed.
- **Route (a) on slanted shapes.** The split and the join again, with one arm slanted (x1 + 1000 at y 3000) so that their welded runs' ends lie far apart.
  - The split past the switch equals trunk (0 px), where 6a4bd7d54 is 41 px off.
  - The join past the switch is joined, 29 px from trunk at the corners, as b4b9fc450 draws it.
  - Below the switch the split is welded (15 px from trunk, 6 of them by more than 8 codes, at most 119, at the join).
- **The confirm read's cases.**
  - Both of the weld's ends on one edge: untrimmed, trunk draws the two chords (121,616 lit pixels) and the head a blank frame. Trimmed, trunk and the head both draw a blank frame. f554c27c9 drew the chords in both.
  - `view_cut` past the switch: since 6469ee8f7 the head draws no chord, trimmed and untrimmed: 8,153 lit pixels against trunk's 11,923, and 3,776 pixels from it, as b4b9fc450 was. The difference is trunk's chord from the seam.

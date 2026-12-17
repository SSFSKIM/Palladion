# Can a moving view keep only W′ and S′?

**With actual padded display proxy bounds, compare the 16-byte arm.**
The [follow-up](PROXIES.md) combines the measurements here with the
TraceCharge author's finite bounds. It predicts an additional 64 MiB
scratch saving when both products recycle, even with a simple full-width
strip. This changes which experiment is warranted, not the renderer.
The [Y10 audit](Y10.md) separates a conditional read saving from
the history change: the full view still has to be written.

**With only the infinite-plane test, keep the mixed 32/64-byte control.** Even a
correct 16-byte region would not lower the f17 trace's charge. At f83
the geometric test found a larger opportunity, worth revisiting if
the renderer can cheaply certify the actual display footprint or
already has a verified opaque cover. [Linux CPU observations](observed.txt)
are eligibility and layout counts, not native pixel equivalence.

| Width, frame | Floor only (insufficient) | Floor ahead of entire display plane, U8 | Eligible after bar exclusion | Proposed history B |
|---|---:|---:|---:|---:|
| 320 f17 | 25,984 | 0 | 0 | 1,925,120 |
| 320 f51 | 26,176 | 5,120 | 2,560 | 1,884,160 |
| 320 f83 | 26,176 | 15,360 | 12,800 | 1,720,320 |
| 3840 f17 | 4,143,872 | 399,360 | 307,200 | 263,454,720 |
| 3840 f51 | 4,173,376 | 1,075,200 | 983,040 | 252,641,280 |
| 3840 f83 | 4,181,824 | 2,457,600 | 2,365,440 | 230,522,880 |

All counts are pixels per exposure, not summed over steps. The
opening-only and all-pose accepted counts happened to agree for
this coarse test. A moving boundary control loses the opening tile;
an equal count in one shot is no reason to skip the other poses.
The maximum observed boundary deviation was below .005 px and the
largest depth residual below 10⁻⁵ in this model. No sample checks
were possible on the empty f17 preview acceptance set.

* At 4K the mixed baseline uses 268,369,920 B vs general 530,841,600 B.
  Excluding the 24 progress rows, the proposal removes 4,915,200 /
  15,728,640 / 37,847,040 B from **mixed**. At f51 that is still
  983,040 B above the 240 MiB class. Only f83 drops an isolated
  history from 256 to 224 MiB, or history plus one local screen plane
  from 384 to 352 MiB. With eight such planes all three remain
  1,280 MiB. These are sensitivity cases, not placed frames.
* The actual f17 mixed trace inputs below require at least 27,231
  tiles to reach any lower class. Only 4,800 qualify. The run slot
  and its logical boundary traffic shrink, but **none** of these
  eight scratch charges changes. Do not transplant f17's placement
  to f83. For the broader floor-only count to matter, the measured
  proxy would need replacing with a proven tighter card exclusion.
* At 4K holding the screen overlay while moving the 3D view would
  cost 259,031,040 / 248,217,600 / 226,099,200 B under this proof
  vs 265,420,800 B for 32 B everywhere. Conversely a held **view**
  with the moving bar needs only 5,898,240 B of general records on
  those rows if all other contributions are repeated at close. With
  neither held but a black background and no display draws the
  hypothetical 16/64 B history costs 137,134,080 B. These last
  controls change the inputs, not a saving measured on stock W-3d.

## Why 16 bytes can be exact

A 16-byte history is sufficient **within one unchanged overlay run**
if every step's display-linear contribution O′ is exactly +0. Keep
the four original binary32 sums W′, S′.rgb with the same ordered
adds; recover the step count from the global shutter ordinal. Rebuild
O′ as positive zero. There's no closed prefix or overlay record to
remember inside this one run. Changing 3D content is fine. Changing
the overlay without the ordinary run state is not.

This is a private [CPU coverage and work model](zero.cpp) at dff8e16d0,
not a renderer, new storage form or numerical relaxation. Run
`bash docs/doperpowers/ledgers/2026-12-17-zero-display/run.sh` in an
assigned guest checkout. References to the mixed control are at
f69f30aa4, `shaders/regions/compose.slang`. The 16-byte proposal is
**not** in that shader.

## Conditions that do and do not suffice

At `shaders/tier1/tier1_list.slang:43–69`, only display-referred
layers, a display-referred opaque end, or a non-black background
can add to O. With valid finite arithmetic, a +0 background and no
display draws suffice regardless of visibility. Otherwise, guarantee
a scene-referred opaque end at **all four samples** and rule out
every display contributor ahead of it. The latter includes possible
opaque winners, both kinds of transparent draws and all card
sub-elements. Check every required shutter pose. Background colour
is irrelevant where an opaque surface ends the stack.

This certifies the original per-sample O, so both the equal-sample
summary and the ordered q-weighted contribution have O′=+0. Keep
the original edge path and q arithmetic for W′ and S′, the current
overlay for closing the run, opening IDs and all original failure
checks. Neither a summary with zero O nor a rounded W of one proves
this. For example 13 scene layers with alpha 1/2 over display-linear
grey 1/256 give W=1−2⁻¹³ (stored as 1), but O=2⁻²¹ per channel,
eight minimum half subnormals. Replacing the background by a black
opaque scene end gives the same stored W and zero O.

## Conservative test on the stock scene

`perf/tools/w3d/src/w3d.cpp:242–247,332–349,358–459`: a solid
32×32 grid spanning [−6,6]², Z=0, scene-referred; **all** meshes are
scene-referred. Of nine world cards only the label on the moving
sphere is display-referred. The background isn't black. Replacing
the full mesh set by the floor for *this proof* can only weaken
the depth lower bound: a different opaque winner is also scene
and no farther (`cpp/render/view3d/src/view.cpp:486–488`).
No shading or layer is removed from the renderer.

1. Use the pinned workload grid, motion, eight camera poses over
   half a frame, 60 Hz, origin held at opening. Narrow the same
   camera and model matrices, then the product, as the producer.
   The CPU projection models separate float multiplies and adds,
   snapped at 1/256 px, screen y down. Require uncut near and far
   depths, the intact indexed disk and consistent front orientation.
2. For each of the four lines through adjacent outer corners check
   its 33 boundary vertices against the line. Retain only the inner
   half-plane inset by half a pixel when all deviations are strictly
   smaller than that. The boundary can deform to the four chords
   without crossing an admitted point, so the winding remains one
   in magnitude. Shared edges and consistent facing cover that
   interior. A missing face or unchecked seam would invalidate this.
3. Fit an affine reverse-depth plane through three snapped corners.
   Bound its error by the maximum residual at **every** vertex:
   barycentric interpolation inside a snapped triangle preserves
   that bound. This is a lower bound in the CPU raster model only.
4. Avoid assuming any particular font dimensions, ink support or
   quad padding. Treat the display card as covering the **entire
   screen** at its plane depth. Use the producer's actual
   `card_depth_plane` and `card_centre_depth` functions. Its depth
   depends on the plane, not the glyph. Sum the split coefficients
   in double for the linear test, including the pixel-centre anchor.
   Allow the full absolute mismatch of the two sample slopes from
   those sums plus 2⁻¹⁵ depth. The sum of absolute terms over the
   image is checked below one. Products use at most 11+12 bits;
   roundoff in eight TwoSum steps, the residual accumulation and
   final sample additions is well inside this allowance in strict
   binary32 (even 128 roundoffs of 2⁻²³ sum to less). Require floor
   depth **strictly greater**, since the later card wins ties.
   Saturating the card depth cannot introduce a winner below a
   strictly positive floor depth. See `shaders/tier1/tier1_abuf.slang`.
5. For each full 8-row band intersect these five affine constraints
   across eight poses. Each leaves an interval of x; round inward
   to whole 8-pixel columns and recheck endpoints. Drop a partial
   last band. Then exclude all mixed-overlay rows, even if their
   projected floor is safe. Only the remaining positions use 16 B.
   Recheck every pose against independent top-left scan intervals
   of the 2,048 ground triangles at the four sample locations. Check
   summed coverage and evaluate the actual rounded card depth at
   both ends of each intersecting interval. The analytic bound,
   not sampling interval endpoints, handles interior depth.

A native path would need an actual coverage guarantee under device
clipping, snapping, culling, depth precision and arithmetic. The
half-pixel inset and depth slack do **not** establish these on either
backend. Without that guarantee use ordinary records, or validate
against the current Y10 while consuming it and condemn and replay
the entire affected exposure on contradiction. Such a fallback needs
its own capacity, synchronization and publication proof.

## Work and placement

This is a scene-specific certificate, not an unpriced mesh detector.
Bind the known ground geometry and winding, scene/display classifications,
camera and all step data. A changed grid, additional display source,
unmatched content or failed guard must drop to the wider layout. The
probe gets the grid and motion from the fixed source; it does not search
for occluders. Per exposure the screen-space test projects 8 × 1,089
vertices, checks 8 × 2,048 triangle orientations, 8 × 132 side
deviations and 8 × 1,089 depth residuals. Add eight card plane setups,
then at most 8 × 5 × 270 strip clips at 4K. The diagnostic aperture is
the stock pinhole; this is not a continuous shutter or lens bound.
Independent triangle scans and depth checks are validation only.

For P pixels, B mixed-overlay pixels and Z certified pixels **outside**
those rows, charge 64P general, 32(P+B) mixed and 32(P+B)−16Z
bytes here. State traffic is 14 times those bytes at U8, not a claim
on total traffic. A possible packed index uses the interval endpoints
and an exclusive prefix of Z per 8-row strip. One u32 for two u16
endpoints plus one u32 prefix per strip takes 2,160 B at 4K, or
2,304 B aligned in Stream, before the common mixed-row header.
Allow its reads, offset arithmetic and any change to the Stream size
class. No per-pixel table or readback required. These are layout
counts; no kernel or allocation was made. A frozen view with fixed
overlay outside the bar is a stronger hold: repeat the same contribution
in the original order at close and retain only the changing rows.
Do not claim 16 B saved on pixels already eligible for that zero-history
route. A fixed overlay over *moving* 3D still needs fresh contributions.

The f17 cold placed scratch inputs below were supplied by the independent
TraceCharge author (f69f30aa4 and 2f67d6ae7,
`cpp/render/frame/tests/shutter_trace.h`; Keep, pick root, no writer,
fixture screen producer). Charges use the same
[per-part rounding](../2026-12-17-composite-slots.md). A certified
8×8 tile saves exactly 1,024 B of history. The class crossing needs
ceil((scratch − preceding class)/1024) such tiles when other scratch
is unchanged. This is not a new trace.

| Local screen planes | View stores | Mixed scratch B, Vulkan / Apple | Current → target MiB | Tiles needed, Vulkan / Apple |
|---|---|---:|---:|---:|
| 8 | stored | 1,927,914,752 / 1,927,298,048 | 1,920 → 1,792 | 47,722 / 47,119 |
| 8 | recycled | 1,695,671,552 / 1,695,054,848 | 1,664 → 1,536 | 83,066 / 82,463 |
| 1 | stored | 998,941,952 / 998,325,248 | 960 → 896 | 58,026 / 57,423 |
| 1 | recycled | 766,698,752 / 766,082,048 | 768 → 704 | 27,834 / 27,231 |

**What a tighter card bound would need to buy at f17.** The floor-only
set has 64,748 tiles and contains the 1,440 bar tiles (the stricter
plane test already contained all of them). That leaves 63,308. No
display-card proof alone can cross the eight-plane recycled-view
threshold. For the other three rows, testing the union of actual padded
display proxy footprints against these floor tiles could lose at most
15,586 / 16,189 tiles (eight planes, stored), 5,282 / 5,885 (one,
stored), or 35,474 / 36,077 (one, recycled), respectively Vulkan /
Apple, to still reach the preceding class. These are thresholds, not
measured footprints. A split interval or more general directory must
also pay its own addressing and storage costs. Test the **padded**
four-corner proxy over every step with clipping and rounding guards;
neither the baseline anchor nor a visible glyph box suffices.

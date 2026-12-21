# Can an edit repair both exposure rates and the opening query?

Yes on the frozen illustration trajectory change, 35 → 105 on
frame 200. **Retain the right original for each job.** The eight
midpoints serve the preview; 24 serve the final. Neither determines
the true opening labels. This is one 1080p Screen edit, not a
continuing cache or a proof for arbitrary packages.

## What survived the edit

[First run](lift24.counts) at `ee5aa497c`, using the same two
packages as [the original row test](../2026-12-21-lift-rows.md).
A is the old shot, B the edit. Retire the A evaluator before
loading B. Keep only the two integrated colour planes, labels,
view and checks, and 292,804 B of support including one digest
and 25 bounds per ordinal. No old geometry or old strips are
needed for B. Both stages preflight all 25 instants (opening,
eight centres, sixteen sides). The preview precedes side raster,
**not** all side evaluation: finding the union requires even
late-only changes, including expanding the changed strokes.

For the edit, compare ordered draws including entity at all slots.
Gather old and new extents of changed ordinals, including strokes
after expansion. Add unchanged draws from the current package
whose bounds at that pose intersect the union. Sweep selected
rows, preserve order and hidden contacts, pack the same ordered
64×4 tiles even if now empty. [Compare the two side programs to
their own centre](REFINE.md#compare-each-new-sample-to-its-own-preview-pose)
on the compact raster. Gather picks separately at the opening.

| Frame 200 | Cold A | Repair B |
|---|---:|---:|
| Per-draw signatures examined across poses | 55,425 | 55,425 |
| Draws expanded / strokes | 55,425 / 29,600 | 900 / 275 |
| Path resource bytes requested | 39,216 | 242,600 |
| Segments / packed commands | 3,501,626 / 1,154,007 | 93,050 / 62,365 |
| Pilot / additional display pixel solves | 2,517,486 / 2,573,411 | 224,626 / 231,180 |
| Opening sites | 2,073,600 | 138,240 |
| Pilot bank / replay peak B | 41,590,648 / 48,472,902 | 2,233,432 / 4,616,576 |

Only 24 of 2,217 ordinals changed. Their supports covered 474
tiles before and after, but not the same tiles: the union covered
540, including 66 departures and 66 arrivals. Repair gathered
600 mover and 300 overlap draw-poses. It still built 25 programs,
swept 2,350 row-poses, emitted 85,990 commands before packing and
wrote 3,429 explicit empty headers. Cold A and repair B are different
versions, **not** a timing ratio or two ways of rendering B. The
fresh verifier separately paid for 33 full programs per version.

Both images for both packages matched fresh stock colour bits,
rounded bytes and every opening label. Three ways to get that wrong:

* Using only new bounds leaves 8,816 stale rounded final pixels
  and 5,967 stale picks on the departures.
* Replacing the previous final with the revised preview outside
  the union changes 156,393 continuous pixel triples where the edit
  itself changes nothing.
* Of 77,947 changed picks, **3,304** had identical continuous colour
  at both rates. A colour-difference mask cannot select pick repairs.

## Keeping an old preview is a trade

The first run copied all 107,827,200 B of A planes to form B and
scattered 7,188,480 B over those copies. This cost is distinct from
the RGB8 pictures at the recipient. Keep A24 and apply A24→B8 then
B8→B24: 216,342 + 67,602 B in full-frame colour comparisons.
Keeping A8 too allows comparisons only in the damaged tiles for
A8→B8 and A24→B24. The first message shrinks to 170,015 B, but
the second **grows** to 173,619 B. A24 is the wrong predictor
for the changed region even though it is perfect outside it.

A receiver retaining A24 can reconstruct A8 using a 68,418 B
inverse correction instead of keeping a 6,220,800 B uncompressed
second image between edits. Restoring it still copies another full
image during repair. The trial validates this chain separately
with its own donor receipt. All comparisons here exclude the
common opening update: 288,144 B for compressed explicit address
and new label pairs, more than either individual colour update.

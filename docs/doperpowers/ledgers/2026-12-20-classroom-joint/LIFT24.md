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

## Publish and transmit a sparse revision

[Second run](lift24-sparse.counts) at `3a8f83c59`. Keep the 540
tiles of B in compact order: 7,188,480 B total new image storage,
not a second set of full planes. A 16,280 B view maps addresses
to these replacements or their matching A plane. Delivery reads
that view directly. Only the independent verifier constructs
full-resolution B planes, using a forward scatter and checking
every logical element against the view. The support, solve counts,
full-frame verification hashes, damage and old-only witnesses
matched the first run. Peak process RSS before audit fell from
410,756 to 316,136 KiB. This removes the producer's full-plane
copy, not storage of A or the recipient's decoded pictures.

For picks, group adjacent changes to the same entity within a
row. Across consecutive rows with equal run counts, predict
position, length and owner from the corresponding preceding run.
Of 3,436 runs, 2,431 used prediction. The packet went from
**288,144 to 4,012 B** under the same Zstd1-or-literal rule. The
recipient needs the exact old labels but no damage mask. The
full 8,294,400 B donor hash at each end, staging copy and two
parses remain. All 77,947 updates, including 17,799 clears, and
all unchanged labels were verified.

For colour, **use two sources for the final**. First update the
restored A8 to B8. Then start from A24, copy B8 into the affected
tiles, and send only their B8→B24 corrections. The 183 B selector
binds both receipts and includes the compressed tile mask. It
induces a 414,720 B copy. The 29,636 B correction modifies 20,831
pixels, as opposed to 43,572 if refining B8 over the whole screen.

| Receiver strategy | Preview incl. picks B | Both incl. picks B |
|---|---:|---:|
| Keep A24, transition through B8 | 220,354 | 287,956 |
| Keep both, correct rates independently | 174,027 | 347,646 |
| Restore A8, then select between B8 and A24 | 174,027 | 203,846 |
| Only request B24 from A24 | — | 177,631 |

The earlier 68,418 B inverse packet must already be local in the
third case. Sending it too makes 272,264 B. The probe retains A24
while copying 6,220,800 B each for the restored preview and a
working final. Wire size is not memory use. These are isolated
packets in one trusted job; no persistent format, general
concurrency contract or production playback assumption follows.

Reproduce with `pq-lift24 palladiond pld-ir` on the indicated
private pin and `perf/c11/pq_incremental/n1/lift24.py` under the
[Linux guard](HOLDOUT.md#reproduction-and-limits). The script
rebuilds both SDK inputs and checks their package identities.
The original eight-left keys establish a changed job; they do
not stand in for the actual midpoint or opening comparisons.

# Reuse the clear rectangle; sparse events change the retry tradeoff

**Keep the one-pixel discovery and inherited exclusion for this 1080p
orbit.** Do not infer that a packet retry is cheaper for its few
remaining events. At preview size there was no reduction in the
original peak and no sharing of retry box visits.

Coordinator :357, one eng1 CPU job, **PASS**. Joint source and recipe:
`70a7f50bc01aca3cecaefa889d5aa6bd1a00a1a8:docs/doperpowers/ledgers/2026-12-20-axis-events/README.md`,
[halo.h](halo.h) identical to `db83e27e0`. Raw receipt
`10a8fbdaca778c66c45404dfd65cfa6f91a4927f:docs/doperpowers/ledgers/2026-12-20-axis-events.counts`.
Same pin, `2026-12-20-motion-transfer.md` § Catching edges between poses
for joint colour and lighting results. Counts below sum f50–52.

| Width | Complete cut union | Additional nominees | Events | Inside proven hull | Outside (tiles) | Refused | Added (tail only) |
|---|---:|---:|---:|---:|---:|---:|---:|
| 320 | 936 | 654 | 13 | 7 | 6 (6) | 1 | 12 (12) |
| 1920 | 20,337 | 7,339 | 770 | 651 | 119 (80) | 15 | 755 (728) |

The complete union precedes signed cancellation and visibility.
At 1080p the union plus halo covered 27,676 pixel-frames (<0.45% of
three rasters). This is a discovery footprint, not the fraction of
a frame rendered. The field of view, speed bound and persistent
edges matter; no claim for newly appearing geometry. Both f51
positives (649,1049) and (642,1053) inherited **without more box
visits**. Nearby (641,1053) had no event and kept its fixed output.

## Marginal exclusion work only

The first two rows per width are the existing scalar controls in
the same receipt, not additional runs. Add inside and outside for
the scalar cost without inheritance. With inheritance only outside
needs testing. The last row is what the joint witness actually used
for that test. Each scalar draw transforms eight endpoint planes,
each mask draw 64. Plane pairs are two endpoint support tests.

| Width / population | Boxes | Plane pairs | Transformed planes |
|---|---:|---:|---:|
| 320 scalar inside | 179 | 494 | 616 |
| 320 scalar outside | 151 | 433 | 472 |
| 320 mask outside | 151 | 926 | 3,776 |
| 1920 scalar inside | 18,831 | 53,295 | 57,288 |
| 1920 scalar outside | 2,871 | 8,107 | 9,584 |
| 1920 mask outside | 2,068 | 10,989 | 50,112 |

At 1080p inheritance removes 18,831 of 21,702 marginal scalar
box visits. Grouping the remainder saves another 803 visits but
adds 2,882 plane pairs and 40,528 transformed planes over scalar
outside. Contrast the [much denser original retry](../2026-12-20-axis-predepth/REFINED-RESULT.md):
961 bits in 58 tiles, not 119 in 80. Total candidate gate cost
including prior selection was **22,118 boxes, 81,742 plane pairs,
114,008 transformed planes**. No runtime ranking from these counts.

Charge also the sparse shifts and carries, lists, rebuilding hulls
from 19,376 packet keys, another camera pair per frame, 58,712
edge tests, 4,437 roots, 121,861 intervals, 6,040 new pose states,
1,173 extra signed updates and paid lights. Largest 1080p dilation
payload was 7,440 B of tile keys/masks plus 20,416 B of nominees,
not total memory (excludes container overhead and later sets).

The direct 3×3 control matched the masks; scalar exclusion agreed
on every event. All refusals reached ambiguous leaves. The projected
audit saw no foreign leaf on evaluated squares at the 8+192 poses.
The geometry audit found no M192 change outside events in the halo;
32 events at 1080p were unseen by M192, not proven false positives.
On the same 20,585 original pairs the peak signed-error jump magnitude
fell 1.03683 → .26418 codes; 127 worsened by at most .01473.
531 more scored pairs and two more unscored bring totals to 21,185
and 86 relative to the prior refined cohort. No device, full-frame
speed or default rendering change.

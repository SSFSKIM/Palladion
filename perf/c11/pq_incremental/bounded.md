# F — bounded exact local work under one-source retention

Private pin db50d44f1 (implementation and diagnostic), 7753836e1 (reduction).
See [protocol](README.md), [C](results.md) for independent inputs, [D](outline.md)
for gap proof and [S](rows.md) for direct assembly. After an expensive extent
miss, one more such miss buys 16 deliberately dense non-holds. A hold doesn't
spend the cooldown; a new seed resets it. No history of rendered pixels or
commands of a previous *patch* is consulted. The previous complete CPU base
recipe remains charged for paint-only incidences. This does not describe
an encoder or readback cache.

## 1080: all 16 development 2D timelines

Same 21,407 positions, 6,919 holds, full key checks, 16 cold starts as C.
All compared successfully against independently fresh stock strip programs.
2,470 rebases (613 debt refreshes, 500 all-geometry changes, 340 extent
misses for geometry, 40 paint-extent misses, 976 cooldown, 1 all-selected), 14 additional same, 588 repaints,
11,400 local. The full-preparation flag is set on 1,737 of the local plans.
Unlike earlier pins it counts all **active** draws even if inactive draws
are present. Both sides of that cost guard have dedicated controls.

* CPU tile headers including packed replacements and modeled producer writes:
  **24,517,777 / 117,352,800**, down 79.1%. At 16 bytes/pixel, 100,424,814,592 /
  480,677,068,800 bytes written. Not traffic at the sink. This counts
  402,257 occupied-to-empty replacements. Nonempty cells 13,483,474 /
  21,590,923. Logical strip wire 5,089,945,220 / 9,665,481,856 bytes.
* Six shots show >10× fewer writes even after shared holds: vertex_form,
  recap, four_shapes, tangent, mvt and projectile. Not all shots gain.
  Camera and parallax exercise global refusal. physics writes 8,919,650 /
  8,934,300. Its 976 cooldown fallbacks trade 45,633 additional writes and
  88,276 segments against S for reducing outline work from 153,083,356 to
  17,321,143 units. No cooldown in the other 15.
* Harder metric: 106,118,120 / 170,355,506 segments (37.7% fewer), **688,708
  more** than C. 37,577,780 / 58,095,528 commands. 747,531 / 3,078,000
  possible local strip rows, but 3,384,035 / 4,757,664 actual draw-row
  sweeps compared to sweeping all selected lists. No pretense that the
  remaining CPU processing or cold work is free.
* Proof costs include comparison with the pinned slot/path contents,
  whole-draw bound scans, 102,825,891 outline units (verbs, box cells,
  segment-row visits), 14,193,982 marking/intersection row probes, rank
  creation and packing. These counts are not all CPU instructions. The
  largest pinned CPU payload was 13,123,472 bytes, plus up to 3,040,940
  additional direct-builder workspace and 269,244 temporary assembly
  bytes (individual maxima; excludes proof vectors, stock builder and
  allocator overhead). Serial Y5 payload 33,177,600 dense plus at most
  3,824 override tiles and 2,032 bytes of rank on this set. All these
  policies still decode geometry and expand strokes for all non-holds.

## Native 4K and disclosed retime

[Counts](bounded.tsv) include the same four original timelines at 3840×2160:
15,188,389 / 55,080,000 CPU headers and output cells, 52,963,347 /
73,189,702 segments. 31 extent refusals vs C's 237. 70,977 clears. No
cooldown. Largest patch 4,095; peak pinned CPU payload 22,422,408 bytes and
direct workspace 2,449,780 bytes. Rider edit: 104,076 / 4,244,400 warm,
plus 16,912,800 each cold. Flight edit: 129,871 / 2,883,600 warm,
plus 11,664,000 each cold. Regenerating one original at a time; these
are not simultaneous resident-source results.

The C11 retime, **already disclosed**, passed again including fresh pixels
in both 1080 windows. Pairs: 158,450 / 324,000 warm cells, 676,850 /
842,400 with seeds. Ordered: 510,300 / 510,300; eight extent refusals
plus 54 deliberate dense steps. This sacrifices the two local admissions
A found. The cooldown trades opportunities for bounded failed proof cost;
do not claim editing leverage transfers to arbitrary playback.

## Replay

On the CPU release build in README, use commands mode 0 0 at height 1080
for each name in table.py wide, and 2160 for pilot, pairs and flight. Use
F-NAME.log and F4-NAME.log respectively and the matching reducer JSONL.
The already disclosed retime uses the two original 1080 pixels invocations
with F-pairs.log and F-sequence.log in the challenge directory. Run
`python3 -I perf/c11/pq_incremental/table.py R F F4 Fchallenge`. The table
is counts only; zero times mean not timed. All bounds assume valid
single-step inputs processable by fresh Hybrid64.

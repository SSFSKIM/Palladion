# What the incremental producer actually omits

Private research. Evidence on the C11 package schema af966fac2, not a change to a
production setting. The [protocol](README.md) separates raw geometry, ready strip
programs, producer writes, the eventual full read and entity semantics. See the
[per-shot rows](results.tsv); zero time fields mean **not timed**. Reproduction
pins A 1502e65c8, B 40eb83a29 and C fab932c85. Input SHA256s in inputs.tsv.

## Discriminating pilot

A played 2,501 positions (vertex_form, camera_pixels, illustration, recap).
801 exact adjacent holds cost neither arm another build. It wrote 8,240,471 /
13,770,000 64×4 cells after holds but still flattened 49,930,792 / 54,469,442
segments and resolved programs containing 15,331,192 / 16,358,952 commands.
Neither commands nor segments translate one-to-one to GPU cost. The illustration
alone flattened 39,979,531 segments; A refused all 285 moving positions.

On the same pilot, B replaces pairwise tests by row masks, permits edits to
activity, and realigns a changed count by exact ends. Of 285 illustration key
changes, 240 change **all 2,217 geometries** vs the current base. The remaining
45 are local. Similarly, camera_pixels has 120 all-geometry changes. This isn't
an arbitrary refusal of everything on a camera-labelled shot. The all-moving
case doesn't prove every pixel changes; it does defeat this kind of draw reuse.
On recap B saves 5,702,195 of 6,285,600 writes yet still flattens 10,327,492
of 12,022,402 segments. Age reaches 1,390; keeping the original base too long
keeps reintroducing already-settled drawings. On vertex_form **every** one of
486 locals is a count splice against a stale base, with 2,294,234 / 2,306,146
segments. This is why C refreshes even when a logical patch remains valid.

Diagnostic single-thread process clocks (seconds; not wall or throughput) on
shared x86 Linux with tools/measure and C11 clear, nice 15, one-minute loads
0.07–0.63 at A launches, 0.47–0.93 at B launches. In A the pilot comparison
plus candidate build/pack took 18.412 vs 20.362 for stock strip preparation
alone. Both pay snapshot/key and non-hold expansion in addition. In B even
before expansion vertex_form took 1.734 vs 1.677; illustration took 11.468 vs
13.057. The global-motion proof is small but not free. C is counts-only on a
more shared host. These measurements exclude device work and are not gate rows.

## Edits are a different workload

The same-position revision is a source-available opportunity, **not** the
playback hit rate. Seeding each position cold charges every old frame, even
old holds. Requested holds are credited to both arms.

* A, rider revision: 522 positions, 391 matching keys, 131 local; 30,851 /
  1,061,100 writes warm, including 794 old occupied to empty replacements.
  Add 4,228,200 on both sides for cold originals. The pilot also checked every
  reused pixel over the first 120 original positions. Deliberately omitting
  patch lookup failed at position 2, tile 591, before restoring rank lookup.
* A, **independent** precommitted physics retime from C11, 810..873 inclusive.
  Only change in the staged script: (834, 855) to (822, 862) on the second
  rule fade. Selection hash in README; original and revision SHA256 in inputs.tsv.
  C11 ran both at 1080, pixels mode, with both key streams verified again here.
  Pairs: 24 holds, 20 local, 20 dense, 166,340 / 324,000 writes warm; 684,740 /
  842,400 including seeds. Ordered revision: 1 cold, 1 hold, 2 local, 60
  rebases; 494,550 / 510,300. Holding all 64 originals concurrently would
  already need 2,123,366,400 Y5 bytes or 199,065,600 tight NV12 bytes **before**
  recipe costs. This is external development evidence, not a project holdout.
* B, illustration flight: suite.edit changes APPROACH_LIFT from 35 to 105.
  Positions 181..269 change, 271 matching keys. All 89 revisions local,
  36,123 / 720,900 writes with 4,781 clears; 429,892 / 12,433,109 segments.
  Including seeds: 2,952,123 / 3,636,900 writes. The 360 old Y5 frames alone
  would cost 11,943,936,000 bytes. Here only **one** is live, regenerated
  per pair. B spends 0.086 s proof + 0.340 s build/pack vs 4.060 s dense for
  the revision side, but both still spend 0.545 s expanding and 1.352 s
  snapshot/key across that side (including matching keys for the latter).
  Original seeds cost another 16.536 s candidate strip work vs 16.485 s dense.
  No assumption that old pictures or cycles are free.

## C: 1080 development sweep

The 16 complete non-anchor, wholly 2D timelines contribute 21,407 positions.
This is not 16 independent productions. Omit anchors experiment, unit_circle,
formula and discs; reject expr_surface, cube_shell and the **entire** mixed
foundation_seams rather than stitching around unavailable observations.
All original keys matched C11, including 6,919 adjacent holds; all 14,488
non-holds count, including the first position per shot. Reused programs were
checked by exact command/paint/data comparisons, not a pixel digest or a
second copy of the predictor. The full sweep is not a pixel or device run.

* 16 cold, 3,711 rebase, 16 same, 606 paint-only and 10,139 local.
  Of rebases 440 are debt refreshes. The 4-shot pilot now writes 3,972,465
  cells and flattens 39,444,722 segments vs A's 8,240,471 and 49,930,792.
  On recap alone it flattens 4,377,817 vs B's 10,327,492.
* Overall **34,993,742 / 117,352,800** output cells (70.2% fewer, 231,670
  occupied-to-empty clears); at 4096 bytes/cell, 143,334,367,232 /
  480,677,068,800 logical Y5 writes. The consumer still reads a complete
  picture unless it too has an incremental path. 13,712,580 / 21,590,923
  nonempty cells; 38,080,455 / 58,095,528 commands. 105,429,412 /
  170,355,506 segments. 5,395,499,488 / 9,665,481,856 logical strip bytes.
  **112,314,600 / 117,352,800 stock grid headers** remain. This is not
  all CPU header work: the local and repaint paths additionally assemble
  34,993,742 − (16 + 3,711) × 8,100 = 4,805,042 packed headers. Counting
  both, C writes **117,119,642 / 117,352,800** headers, saving only 0.2%.
  In A–D the TSV grid column counts the stock grid only, so add tiles minus
  (cold + rebase) × cells per frame to compare with direct assembly.
* The largest serial pinned CPU payload (base + current override) was
  13,130,864 bytes. The maximum patch was 3,824 cells, or 15,663,104 Y5
  bytes on top of 33,177,600 dense plus rank (2,032 bytes). Not RSS,
  simultaneous in-flight frames, a residency measurement or an allocation limit.
* mvt writes 965,248 / 14,304,600 and projectile 1,097,651 / 17,423,100.
  By contrast physics writes 8,881,762 / 8,934,300: 1,094 extent refusals.
  standing_wave writes 9,936,861 / 11,461,500. Broad moving outlines, not
  repeated whole images, are the next discriminating case. Do not read
  a 10× savings on coherent writes as a 10× frame speedup.
  Illustration, physics and standing_wave together are only 2,988 of 21,407
  positions yet account for 69.9% of remaining segments, 59.4% of remaining
  tile writes and 66.0% of remaining wire bytes.

## C4: same policy, native 3840×2160 input

Same 2,501-position pilot and two complete edit pairs; fresh strip equivalence,
not scaled 1080p results. Playback: 21,451,381 / 55,080,000 cells, 53,649,198 /
73,189,702 segments, 31,428 clears. Max host pinned payload 22,453,016 bytes;
largest override 4,095 cells on top of 132,710,400 Y5 bytes. At 4K the same
16,384-pixel cap holds just 4,096 of 32,400 cells. **237 playback refusals**
due to extent, including 206 on vertex_form. Never assume the same hit rate.

* Rider: 104,076 / 4,244,400 warm cells (131 local), plus 16,912,800 on both
  sides for cold seeds. Flight: 130,118 / 2,883,600 warm cells (89 local,
  18,814 clears), plus 11,664,000 on both sides. The largest Flight override
  is 2,357 cells. Only one regenerated original at a time, not free history.
* The first collation of the edit results incorrectly accumulated debt across
  independent pairs; it failed its assertion. The reduction now verifies
  a cold seed and age one for each edit before checking debt against that
  seed. All raw runs exited zero. All 1080 rows were rechecked unchanged.

## Reproduction details

See README for configure, staged packages, arguments and scope. On Linux the
CPU release builds used C11's completed CLI tools (SHA256: palladion
067be0dc068fab8a9a0f8a3e9c81788ee1d66633558b2acc58dd6e76c6521689,
palladiond a7254a5e6cb7c2a0bf55c89ede794108bcabd8bc6129291123c35e26f0735be2,
pld-ir c58a942067d8fc4730c2cd0cc984dcc880f414dae321cfaa9872d1abc15e98f7).
Set PALLADION_PLD_IR explicitly for the private extraction, as stage.py now
does. The earlier missing solver refused four_shapes; no unverified substitute.
Use the executable at the indicated pin, and its sum.py, with independent
original keys. The C11 challenge CSVs and both key streams are separate,
not part of the 16 timelines. A successful raw log is required, not just
a partial count. For a root R with the runtime inputs and streams, place
each raw CSV in R/POLICY-NAME.log and its reducer output in
R/POLICY-NAME.jsonl; use pairs for the rider comparison and flight for
illustration. The independent directory R/challenge holds pairs.csv,
sequence.csv, their .jsonl reductions, spec.txt, original.keys and
revision.keys (one key/line). Run table.py with R and policy names. This
verifies keys, ordering, cold/dense equivalence of counts, debt timing,
strip capacity and raw vs reduced counts. Large per-position logs aren't
committed.

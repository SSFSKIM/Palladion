# Compress runs within a view; do not carry the hit list through an orbit

**Cross-view packing buys event storage, not less shading or ordering than
an equally fused fresh raster.** On the moving washer, 4.65 MB of endpoint
records became 2.01 MB. But the same 1.16 M masks were applied to the same
512,295 runs and the largest active walker set grew from 98 to 758. Keep
the independent spatial consumer as the control. No proposal to change a
renderer or its key.

[Observed](observed.txt) at ea79a5b98. All three arms matched at 402,278,400
sample positions and 12,571,200 final pixels across the seven scene cases,
plus the seam/tie control. Counts below include unsuccessful proofs and
fallback. Depth = sample evaluations plus any centre and opaque-output
evaluations, **not** including adjacent-pair guards in the next column.
Comparisons are sort comparator calls on this toolchain. No price equivalence
between columns.

| case | depth pixel → spatial | guards | comparisons pixel → spatial | GGX all arms | event bytes spatial → batch |
|---|---:|---:|---:|---:|---:|
| disc | 13,283,758 → 6,869,481 | 1,046,142 | 22,053,828 → 10,116,243 | 3,171,807 | 5,041,728 → 1,407,752 |
| fast | 13,307,121 → 6,954,629 | 1,062,063 | 22,229,762 → 10,313,127 | 3,176,990 | 5,046,288 → 3,085,088 |
| washer | 15,474,691 → 3,780,942 | 695,499 | 15,007,567 → 3,857,129 | 4,186,774 | 4,645,296 → 1,329,328 |
| washer 270 | 967,246 → 724,541 | 117,411 | 938,097 → 713,020 | 317,809 | 1,045,424 → 272,408 |
| washer live | 15,495,869 → 3,811,564 | 698,898 | 15,037,602 → 3,897,327 | 4,193,017 | 4,651,876 → 2,009,032 |
| blade drop | 23,918,132 → 4,709,938 | 852,536 | 18,831,786 → 5,242,274 | 6,361,988 | 5,167,108 → 2,145,992 |

On the live washer **273,282 of 509,320 proofs failed**, yet 1,617,608
of 1,907,502 occupied pixel-steps used certified runs (including singletons).
Failed proofs cluster on short boundaries. The tie case instead costs
**more**: 24,759 vs 21,549 comparisons, plus 1,100 guards. On the ordinary
disc, 241 previously covered but opaque-hidden occurrences became visible
at lane zero. Taking the last step for opening IDs changes 872 picks. On the
return there are zero opening/last ID or opaque depth differences but
104,857 pixels change at least one packed lane during the exposure.

## Scope and controls

Standalone CPU work census. No engine, GPU, wall-time, memory-bandwidth,
or render-key equivalence claim. Reproduce on an assigned Linux CPU checkout
from its root: `bash docs/doperpowers/ledgers/2026-12-17-view-runs/run.sh`.
The checker requires C++20, assertions enabled, an IEEE CPU and the
repository AgX tables. No image is written.

Use [scene.h](scene.h) unchanged (blob 62ff3378f, cinematic-shutter at
132c28899). Camera paths and 4x snapped DDA from camera-proof at that pin:
eight instantaneous poses, t/8 at 30 fps, .05 rad/s, return with a parabolic
excursion, fast at 16×, disc material 2 opaque. Frozen disc 49 and washer 150;
also advance washer 150 or 327 with the authored sweep, removing the blades
mid-shutter at the latter. Same geometry does not imply the same depth or
radiance. These are reconstructed cues, not production scene packages.

* [Geometry](geometry.h): project every vertex occurrence. No clipping; the
  corpus fits 1920×1080. Integer 1/256-pixel snap, top-left ties. Active edges
  use floor-rounded starts and steps in 2^-40 pixels, then ceil(x − phase).
  At most 4,320 units of downward error versus a nonzero distance to a
  crossing of at least 2^40 / (256 × 276480) units. Exact ties round the
  correct way. Check each generated sample by integer half spaces and check
  the total by independently enumerating the boxes.
* [Order and shading](consume.h): a **model** fixed plane for reciprocal
  depth. Quantize the vertex anchor and the two fitted slopes (per snapped
  coordinate) to units of 2^-48. Convert the resulting integer once to float
  at a covered sample. Adjacent faces in centre-depth order can stay ordered
  through [l,h) if the minimum separation exceeds 2^-26. Positions along x
  are affine and the four offsets from centre are ±32(3,−1), ±32(1,3), so
  one signed endpoint choice and two absolute dot products give that minimum.
  All covered depths here are in (0,1/8), so this bound dominates float
  rounding. If uncertain, pay for the proof **and** sort at every sample of
  the run, never interpolate from another view. One-face runs need no proof.
* Follow the relevant semantics of f3bd21b9a's tier1_list, tier1_abuf and
  resolve_store: nearer then later draw (material here), coincident same-key
  transparency selects larger packed BA then RG and counts once. Opaque
  ends the stack. GGX from the cinematic study, pixel-centre normals and
  view, per-face per-pixel colour shared only within one step. Black display
  background, scene-referred surfaces only, premultiplied half inputs,
  float accumulation then half lane words. Compare **all four** RGBW words,
  lane-zero opaque depth and front draw at every step including opening,
  then the final eight-view 4x mean (per-step half rounding) through the
  study's double AgX and packed RGB8. No card derivatives, native interpolation,
  hardware opaque ties within a draw, overlays, ID table, codec or driver
  behavior inferred. In particular the native sample depth is rebased on
  interpolants and derivatives, not this fixed plane. Do not substitute this
  raster contract on a hit.


## Work generation

[Three fused consumers](sweep.h). Each schedules edges by first and last
pixel row; the checker interleaves the views to compare results on the fly.
No frame of hit lists, expanded spans or deferred shading records is required.

1. **Pixel.** DDA fills one 4-bit mask per nonempty face/pixel pair in a
   stripe. Sort only contested samples. Fold equal per-pixel stacks just once,
   cache pixel shading by face and reuse the already computed lane-zero opaque
   depth. No writes of shaded hit records. This is not a linked A-buffer.
2. **Spatial.** Each span toggles one bit of the face mask at each end.
   Append to an x bucket, merging same-face toggles at the current head;
   increasing face order suffices. Consume occupied x in order using a bitset.
   At each boundary, close the prior half-open run before changing any mask.
   A run keeps the same candidate list. Prove order once, then fold only
   distinct visible stacks per pixel, including fresh opaque depth at lane 0.
3. **Batch.** Pack the eight 4-bit masks into one delta by face ordinal
   and x across all views. Ordinals here are independent array slots, **not**
   a temporal face correspondence: new or missing triangles are fine. Each
   delta wakes only the views whose bits it changes. Each woken view closes
   its run at most once at x. A single union split over all steps would add
   work (`jointRuns` in the raw log); lazy closure preserves exactly the
   spatial control's runs, fallback, depth and shading work. Every arm must
   discover every endpoint and project every pose; this does not also claim
   the earlier camera-proof's possible DDA savings.

### What the compression costs

Event bytes count one payload per emitted record, not DRAM traffic or even
total stores. The spatial record packs 12-bit face, 4-bit mask and 16-bit
link. The batch uses 16-bit face, 32-bit mask and 16-bit link. A larger
mesh needs wider indices or local remapping. On the live washer **both**
inspect 2,373,930 endpoints, read bucket heads and append or update the
current face record; packing can increase read-modify-writes. Consumption
reads each record once. A joint split would process 806,062 runs rather
than 512,295. The pixel control handles 15,513,875 covered samples and
4,193,017 face/pixel masks (at the same 12+4 bits plus link, 16.77 MB).
It needs no interval proofs or active-set updates.

The peak row event payload including heads and occupancy for the live
washer is 5,510 → 8,814 bytes, **not** including walkers (104 bytes each
in this code; 10,192 → 78,832 bytes at peak), active lists, projected
inputs, start/stop indices, shader cache, output or allocator overhead.
The checker runs all schedules side by side; the spatial numbers assume
streaming one step at a time. Its map, linear active-set searches,
irregular work distribution, cache fills and synchronization are not
priced. No claim that serial row sweeps beat fixed-function GPU raster.
A deliberately undersized 64-event batch failed on row 56 at 270p.
Discarded work included 297 events and 2,314 shades **before** the
independent complete retry (261,356 events, 317,809 shades). Overflow
is not a permission to publish a prefix.

Next: test upstream elimination on dense, subpixel triangles. The 270p
row and the tie case make the weakness clear: a spatial run can be only
one pixel long and still need a fresh fallback. A resident patch bound
could reject a group before projecting its internal vertices, without
ever trusting last view's visibility.

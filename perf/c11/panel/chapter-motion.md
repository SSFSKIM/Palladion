# Does math motion predict finished science chapters?

## Questions frozen before decoding

Use all 155 [development masters](masters.md) once each, not also
the earlier cuts. Keep the six escalations identifiable. No AMC 10
or A1. This is a **census of the pinned local copies**, not a random
sample of future productions. Packets and some frame equality are
already known. Do not use the scoring targets to choose a model.

1. Pool the [math scene census](motion.md) within the overlapping
   chapters. Use its active and broad adjacent-pair rates to predict
   counts on those chapters' finished movies, given actual lengths.
   Then use the finished rate of the overlapping chapters to predict
   each other series and the combined remainder. Show signed total
   errors and absolute chapter rate differences. Keep math and science
   series distinct even if their errors offset. Use only luma for the
   first leg; also compare full YUV on the second.
2. How much does a luma-only panel miss? For each series compare
   active and broad transitions, changed footprint and touched tiles
   across the two definitions. Report the chapters most affected,
   and how concentrated broad activity is. Choose a **coverage** panel:
   in each series take the chapter with the median color-active rate
   (lower median), the largest count of color-broad transitions and
   the largest number of extra active transitions from chroma. Ties by
   project; keep coincidences, no replacements. Do not give these
   deliberately selected cases population weights.
3. At about one minute per chapter, compare expanding the first six
   blocks by rate to distributing the same number of blocks across the
   chapter. For active, broad and touched tile totals, compute exact
   sampling SD under three uniform designs without replacement: six
   blocks anywhere, two per third and one per sixth. Strata start at
   floor(j × block count / strata). Use each block's proper inclusion
   weight, including a possibly shorter last block. Do not treat these
   as confidence intervals on elapsed time.

Decode every adjacent pair **within** each chapter at 1920×1080.
Count a luma pixel at absolute Y′ difference ≥16 codes. For color
also include the 2×2 footprint of each Cb or Cr sample changing by
≥16, counting overlap once. No RGB conversion or interpolation.
Active means any such pixel; broad means ≥1% (20,736 pixels).
Count touched 32×32 grid tiles including the short bottom row.
Archive consecutive blocks of 300 transitions starting at 0→1;
the next starts at 300→301. These are nominal ten-second blocks,
not PTS intervals. No artificial transitions, cuts or tails removed.
Compression can both create and hide changes. This is not a detector
of visible defects, exact holds, render keys, invalidations or work.

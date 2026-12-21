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

## Finished chapters give a different answer

**Keep the two physics series separate.** The same math rate
overpredicts broad transitions by **238%** in Physics 1 and
underpredicts by **89%** in Physics 2. Here “broad” always means
at least 1% of the picture crosses the code threshold, not a measure
of render cost. The method was fixed at `c6755e26c`. All 155 files
decoded at their original extent: **2,940,915 pictures**, 2,940,760
adjacent pairs. No cross-chapter seams.

| Finished files | Chapters | Active pairs (color) | Broad pairs (color) | Broad rate | Mean touched tiles per pair |
|---|---:|---:|---:|---:|---:|
| Calculus AB | 45 | 581,974 | 7,317 | 0.74% | 12.9 |
| Linear algebra | 21 | 203,153 | 4,253 | 1.24% | 23.3 |
| Physics 1 | 18 | 263,841 | 1,122 | 0.25% | 16.1 |
| Physics 2 | 26 | 301,811 | 33,211 | 7.44% | 62.0 |
| Chemistry | 45 | 467,443 | 45,882 | 6.48% | 44.1 |
| All | 155 | 1,818,222 | 91,785 | 3.12% | 29.5 |

The five largest contributors account for 28.04% of all broad
transitions. Four are from the same Physics 2 wave unit; the other
is a chemistry energy-diagram chapter. Even excluding **all** of
Physics 2 unit 14 after seeing this, Physics 2 has 10,728 broad
pairs out of 359,333 (2.99%). Omitting the six judge escalations
(all Physics 1) leaves 91,547 broad pairs out of 2,793,903 overall.
These sensitivities are not fresh forecasts.

### Transfer, given actual lengths

- Within the **51 overlapping math chapters**, the base scene clips
  contain 631,388 active and 8,358 broad luma pairs out of 1,078,864.
  Applying those pooled rates to their finished lengths misses the
  totals by −0.02% and −4.62%. But the chapter mean absolute **rate**
  errors are 7.43 and 0.89 percentage points. Cuts, omitted clips and
  repairs are not isolated here.
- Use those **finished chapters**, including cuts, as the next source.
  Their color-broad rate is 9,142 / 1,085,449. It predicts 15,626
  broad transitions among the **other 104 chapters**. There are 82,643.
  Giving the predictor the true length of each chapter does not
  compensate for the missing mix of work.

| Outside calibration | Chapters | Active error | Broad error | Mean absolute active / broad rate error (pp) |
|---|---:|---:|---:|---:|
| Calculus AB | 1 | −6.36% | +375.84% | 3.98 / 0.67 |
| Linear algebra | 14 | −1.33% | −19.31% | 5.59 / 0.57 |
| Physics 1 | 18 | −0.02% | +238.18% | 9.96 / 0.60 |
| Physics 2 | 26 | −13.44% | −88.69% | 11.28 / 6.53 |
| Chemistry | 45 | −11.35% | −87.01% | 9.20 / 6.10 |
| Combined | 104 | −8.15% | −81.09% | 9.32 / 4.46 |

Errors use color. Signed errors divide the difference of totals
by the observed total. Rate errors give each chapter one vote.
Using luma alone on both sides misses combined broad by −80.08%.
This is development evidence on related teaching series.

The [directory audit](science.md) also matters: 35 chapters had
no conventional base scene files. Their finished versions account
for **20,712** broad changes (22.57%). Their rate is 3.64% vs 3.00%
in the other 120. This includes both partial directories in the
120; no claim that the omitted chapters are a random subset.

### Which changes need chroma?

| Series | Extra active | Extra broad | Extra pixel footprint | Extra tiles |
|---|---:|---:|---:|---:|
| Calculus AB | 193 | 291 | 46,995,972 | 15,165 |
| Linear algebra | 39 | 97 | 16,574,163 | 3,256 |
| Physics 1 | 105 | 58 | 35,946,942 | 5,103 |
| Physics 2 | 133 | 1,825 | 102,883,485 | 27,934 |
| Chemistry | 105 | 5,052 | 155,789,009 | 17,021 |

Luma alone misses just **575** active transitions and 0.079% of
touched tiles but **7,323 broad transitions** (7.98%; 11.01% in
chemistry). A pair can already be active and cross the broad threshold
when color is included. The largest extra active count, 79, is in the
thin-film chapter, also absent at the conventional path. Don't infer
that the one selected thin-film shot explains them.

The largest extra broad count is in ideal gases (Chemistry 3.03):
1,430 of 2,690 color-broad pairs fall below the luma threshold for
broad motion. The equilibrium-shift chapter (Chemistry 7.05) has
the largest added footprint, 20,834,022 pixels summed across pairs.
Power and compound circuits (Physics 2 11.02) gains the most touched
tiles, 9,880. These diagnostics don't change the frozen selections.

### Which minute?

Each opening contributes 1,800 pairs. Each random design reads
about 276,500–276,700 pairs in expectation across all chapters,
vs 279,000 at openings. For each stratum with N blocks and n draws
expand by N/n. Sum N(N−n) times the finite population sample variance
of block totals divided by n, independently across strata and chapters.
Take the square root and divide by the census total.

| Color metric | Opening signed error | Six anywhere SD | Two per third SD | One per sixth SD |
|---|---:|---:|---:|---:|
| Active pairs | +8.97% | 1.20% | 1.15% | 1.12% |
| Broad pairs | +14.52% | 11.68% | 10.96% | 10.19% |
| Touched tiles | +5.30% | 7.98% | 6.57% | 6.46% |

The opening is one actual error, not an SD. **For a short motion
survey prefer one random block per sixth.** It reduces all three
design SDs here; even then broad motion is much less precisely
estimated than any activity. For renderer tests retain complete
shots and chapters. Random access changes cache and startup costs.

### Replay

[Archive](chapter-motion.jsonl.gz): one record per master in the
packet audit's order, binding the full movie SHA-256. Block fields:
pair count, then active, broad, pixel footprint and tile counts
for luma, then the same four for the union. 9,886 blocks. Software
FFmpeg 9.1 on Linux x86-64. The first 300 transitions of the Physics 1
vectors lesson also matched a separate NumPy plane, footprint and
tile count and the raw input mode.

```sh
tools/env python3 -B -m perf.c11.panel.chapter_motion
# Optional rebuild, with a new executable path and the local references:
tools/env sh -c 'c++ -std=c++20 -O3 -march=native -Wall -Wextra perf/c11/panel/chapter_motion.cpp -o "$1" $(pkg-config --cflags --libs libavformat libavcodec libavutil)' sh "$PROBE"
C11_CHAPTER_MOTION="$PROBE" tools/env python3 -B -m pytest -q perf/c11/panel/test_chapter_motion.py
tools/env python3 -B -m perf.c11.panel.chapter_motion --collect "$PROBE" "$REF" > "$NEW_JSONL"
```

Compare the **uncompressed** digest to `chapter_motion.ARCHIVE`.
The offline report includes the per-series chapter names in
`series.*.coverage` (typical by active rate, broad count, extra
active count). These are selected coverage cases, not new ports.

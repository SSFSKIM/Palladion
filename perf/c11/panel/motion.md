# Is the chapter draw representative of motion?

**Keep the unfiltered 106 and add ten whole movies.** Two per chapter
estimated the total number of frames to within 1.05%, but overestimated
broad transitions by **46.55%**. Just ten of 632 movies account for
4,484 of the 8,454 broad transitions (53.0%). Treating them as a separate
group reduces the sampling standard deviation of the broad total from
49.2% to 10.5% of its true value. This is a result about **decoded
reference motion**, not an estimate of rendering time.

We CPU-decoded every movie in the [development census](population.jsonl)
at native 1920×1080, nominal 30 Hz: **1,122,487 positions** across 53
chapters. Use the 632 individual scene files, not edits, assembled
masters or transitions across cuts. No AMC 10, anchor or repair-tree
movie. These are related teaching series; 44 chapters are calculus AB.
The results describe these files exactly under the stated measurement,
not independent samples of future films.

## What the earlier workloads covered

Of the movies in the [earlier hold audit](holds.jsonl), seven match
development census movie hashes. They account for 11,962 adjacent
pairs and 231 broad pairs. That's **1.93% broad versus 0.75%** in the
census, a factor of 2.56. None of the seven is in the unfiltered 106.
These are the *reference* movies for those ports. This does not assert
visual equivalence, or that other library entries are missing from
the engine. The earlier seven *feature selections* are a different set.

The two largest contributors are both in the chain-rule chapter:
`S14_Payoff` (1,271 broad pairs) and `S02_Gears` (954). Both show a
spinning gear train. The latter has **no selection tag**. All untagged
movies together contribute 2,432 broad pairs. The 106 include the
second movie, not the first: expanding its chapter pair to 14 movies
is a noisy estimate when motion is this concentrated.

## Where 320×180 misses changes

A quiet pair has no decoded luma sample changing by ≥16 codes; broad
means ≥1% change by that much. Byte-identical means the luma planes
match exactly. None of these are tests of chroma, authored stillness,
perceptibility, cache hits or the cost of drawing a picture.

Using the [same cadence audit](cadence.py) on all 186,607 complete
six-frame intervals:

- 86,367 looked quiet comparing endpoints on 320×180 area thumbnails.
  **26,977 (31.24%)** showed some change at full size: 23,645 at the
  endpoints, another 3,332 only in the per-pixel range over all seven
  pictures. Count the common endpoint in both intervals. Do not treat
  these observations as independent.
- With a floor of 208 full-resolution pixels, 9,233 (10.69%) were still
  missed; at 1,000, 2,741 (3.17%). The 208 floor is 0.01% rounded up.
  In `calcab-u8c01-average-value/S05_Formula` positions 288–294, the
  thumbnail endpoints looked quiet despite **41,987** changed native
  endpoint pixels and 71,754 pixels spanning ≥16 codes. A span need not
  be simultaneous damage. Compression can move an otherwise still pixel.
- Across **all** 1,121,855 native pairs, including trailing partial
  intervals, 473,326 looked quiet but only 78,433 had identical luma.

## Sampling error and transfer are different

The first two columns of errors below extrapolate totals, not averages
of scene percentages. Scale the seven feature movies' pooled count per
opportunity to the known total opportunities. Separately, use the original
[unfiltered pair](README.md#how-representative-is-the-draw) mean in each
chapter times its movie count, then sum. The last column adds the ten
movies under the design below. Signed error is relative to the census.

| Count | Census | Feature 7 | Unfiltered 106 | Augmented 116 |
|---|---:|---:|---:|---:|
| Quiet adjacent pairs | 473,326 | −3.78% | −0.67% | −0.21% |
| Broad adjacent pairs | 8,454 | +2.46% | +46.55% | +15.19% |
| Identical luma pairs | 78,433 | −56.55% | +28.57% | +28.68% |
| Quiet thumbnail intervals | 86,367 | −6.10% | −0.51% | −0.25% |
| Missed intervals, ≥208 pixels | 9,233 | −13.52% | +8.18% | +7.57% |

**Separate transfer check.** Predict each chapter's remaining movies
as one group. Multiply their total opportunities by either the rate
in the chapter's two sampled movies or the pooled rate in **all other
52 chapters**. Sum absolute errors over chapters and divide by actual
events in the 526 remaining movies. The local pair helped for quiet
adjacent pairs (14.71% versus 18.56%) but was worse for broad changes
(129.44% versus 116.76%) and identical luma (78.31% versus 46.45%).
Close estimates of aggregate counts can hide large, offsetting errors.
This retrospective comparison gives the outside predictor many more
observations. It is not an equal-budget contest or held-out film test.

## Panel to build next

This is an exploratory design chosen after seeing motion, before timing
these inputs. In [the report](motion.py), `augmented.fixed` selects
the ten highest **absolute counts** of broad transitions (ties by project
and scene). Count each exactly once. Draw the first two remaining movies
per chapter in the original hash order (`augmented.pairs`). Multiply
their mean by the number of *remaining* movies in that chapter. This
keeps all 106 earlier selections, adding eight extremes and two backfills,
14,876 more frames at 30 Hz. A missing port remains missing; never
redistribute its weight. Preserve the original draw for comparison.

The census lets us calculate exact design variances under uniform draws
without replacement within chapters, treating the hash order as random:
sum N(N−n) times the within-chapter sample variance of all N eligible
movie counts divided by n. Exclude fixed movies from N and from the
variance. Report the square root divided by the true count. A comparison
at the same 116-movie budget instead draws three movies in each of the
ten largest chapters (movie count, ties by project), two elsewhere.

| Sampling SD / census total | Two each | Extra ten by chapter size | Extra ten by broad motion |
|---|---:|---:|---:|
| Broad adjacent pairs | 49.20% | 40.77% | 10.46% |
| Quiet adjacent pairs | 3.26% | 3.13% | 3.15% |
| Identical luma pairs | 9.34% | 8.98% | 9.25% |

This improves coverage of rare broad motion, not every metric. A
different control (`adjusted`) uses the seven-movie rate r as a fixed
slope. Expand residuals y−rx on the original pairs, then add r times
known opportunities. It lowers quiet-pair SD to 2.45% but not broad
SD (49.34%). Do not transfer any of these error bars to elapsed time.

## Replay

```sh
tools/env python3 -I -B perf/c11/panel/motion.py
# Optional complete rebuild with the local reference set and CPU FFmpeg:
tools/env python3 -I -B perf/c11/panel/motion.py "$REF" > "$NEW_JSONL"
```

The [archive](motion.jsonl.gz) retains the cadence fields, movie
identities and original tags in project/scene order. The recorded run
used FFmpeg 9.1 for software decoding. Verify the uncompressed SHA-256
against `CENSUS`, not the gzip header. Reproduction checks every chapter
script and inventory, movie digest and decoded length. The count tests
also compare every field of the seven earlier cadence rows. No reference
media, source scripts or measured engine rates are stored here.

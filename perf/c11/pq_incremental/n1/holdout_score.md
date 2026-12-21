# Full-frame shutter holdout scores

[Scorer](holdout_score.h) `eba157934`, private CPU study. Unlike the
moving chair panel, this comparison scores Screen over the authored
constant background at **every** pixel. Nothing is cropped by motion
or selected from the candidate. Compare 8left, 8mid and 16mid to
64mid independently on each preselected pair. The reference is a
common finite schedule, not a continuous integral.

* **Population.** Per frame, 2,073,600 pixels; 2,072,520 horizontal
  and 2,071,680 vertical neighbour pairs. The score keeps three rows,
  not another image. First and second are candidate minus reference.
  Jump is second minus first of those residuals. Gradient is right
  minus left or lower minus upper, located at the left or upper end.
* **Units.** RGB display codes. RMS = sqrt(SSE/(3n)); combine SSE
  and counts, never average per-shot RMS. The byte path rounds each
  original endpoint first, using the float half-unit addition of
  [picture](../../../../cpp/render/regions/tests/no_view_fold.h).
  Differences are signed, never clipped. `different` and `over1`
  count pixels or pairs with any absolute channel difference above
  zero or one respectively. Empty groups have no peak or RMS.
* **Motion.** A site is dynamic if its two reference byte triples
  differ. Static includes held artwork, not only background. Both
  splits use the same population at both endpoints and on the jump.
  Missing means reference-only motion, false means candidate-only;
  both moving does not imply equal motion. On a held pair, check
  endpoint errors too: a persistent colour bias cancels on the jump.
* **Thin contrast.** At each interior pixel, look for a strict peak
  or trough between opposite neighbours. Use the smaller of the two
  absolute steps, keeping sign. Pick the strongest absolute reference
  response across horizontal then vertical, RGB order within each.
  Count it once at thresholds ≥1 and ≥16 separately (nested groups).
  Lost means no candidate response of the same polarity at that exact
  location, axis and channel. At-most-half includes lost. Background
  counts a non-background reference centre now equal to the clear RGB
  triple. New repeats the lost test with roles reversed. It can count
  a displaced feature also reported as lost. This is a local contrast
  proxy, not a count of missing objects, strokes or legibility failures.

## Two moving actions

Source `9cdf9538d`, receipt `678a5c12e:docs/doperpowers/ledgers/2026-12-20-classroom-joint/holdout.counts`.
Each row compares the signed frame change with 64mid; ridge counts
sum the two endpoints. Dynamic sites: 251,095 in illustration
116/117 at 60 Hz and 38,869 in linearity 522/523 at 30 Hz.

| Action | Clock | RMS full / dynamic | Pixels off >1 | Missing / false motion | Lost / new ridges ≥16 |
|---|---|---:|---:|---:|---:|
| Cross | 8left | 2.748 / 7.894 | 150,527 | 5,402 / 3,577 | 144 / 2,634 |
| Cross | 8mid | .849 / 2.441 | 45,717 | 2,240 / 256 | 11 / 2,432 |
| Cross | 16mid | .197 / .567 | 15,154 | 726 / 214 | 0 / 0 |
| Zoom | 8left | 2.845 / 20.778 | 28,658 | 1,386 / 166 | 7 / 65 |
| Zoom | 8mid | .655 / 4.780 | 18,935 | 1,934 / 23 | 1 / 59 |
| Zoom | 16mid | .190 / 1.389 | 7,986 | 191 / 24 | 0 / 0 |

Prefer 16mid for these actions. Midpoint placement at eight already
reduces RMS, but misses **more** moving sites than 8left in the zoom.
At sixteen, neither action lost or invented strong local extrema by
this definition. That is not exact reconstruction: peak channel
differences still reached 11.54 and 11.94 codes. The full-frame
averages hide a larger residual on the small moving part of the zoom.
Both dense 16mid pairs paid 66,355,200 pixel resolves apiece,
twice the eight-step count. Savings from skipping unchanged programs
need a separate comparison against dense **16mid**, not 64mid.

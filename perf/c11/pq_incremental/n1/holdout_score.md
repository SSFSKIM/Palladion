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

# Does 24mid calm shimmer relative to 8mid?

[Six-frame diagnostic](cadence.h) for linearity 520–525 and, if
budget permits, illustration 114–119. Compare each schedule with
64mid at fixed full-frame pixel coordinates, not along a tracked
feature. Six frames give five jumps and four three-frame windows.
They cannot establish a flicker frequency, perceptibility or a
continuous reference. Compare within each shot, not across frame rates.

* Let e = candidate − 64mid in display codes. The jump ending at t
  is e[t] − e[t−1]. The **second difference** centred at t is
  (e[t+1] − e[t]) − (e[t] − e[t−1]). Genuine acceleration shared
  with the comparator cancels. Spatial differences of this residual
  use right minus left and lower minus upper, without row wrapping.
* **Contrast** is the difference between signed temporal extrema.
  In each RGB channel a strict peak is positive, a strict trough
  negative, magnitude the smaller step to its two neighbours;
  otherwise zero. `cadenceTurns` classifies rounded channel triples:
  same polarity, missing, extra or opposite. Flat extras have three
  identical reference bytes. Over-one counts require both steps >1.
* **Recurrence** counts distinct pixel-channels whose rounded error
  changes sign across adjacent frames. Zero breaks the sequence.
  Multiple means ≥2 flips anywhere; consecutive requires alternating
  errors on ≥3 successive frames. A steady colour bias is not shimmer.
* Read pooled second RMS together with per-centre peaks, introduced
  reversals and recurrence. `cadenceCompare` counts pixels where
  24mid reduces, ties or increases the largest absolute channel error
  in the rounded second difference. `cadenceWitness` shows all three
  raw sequences at each candidate's largest continuous error.

Round original endpoints [as in holdout](holdout_score.md) before
byte arithmetic. Peaks identify frame, x, y, channel (−1 frame if
zero). Pooled RMS uses all channel observations. Two prior frames per
schedule must round-trip exactly through float; the retained byte
count includes both histories, sign bits, row scratch and counters,
not the caller's three current images.

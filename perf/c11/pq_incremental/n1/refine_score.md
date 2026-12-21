# Progressive preview: which pixels need more samples?

[Policy A](refine_score.h) is a private 1920×1080 Screen comparison.
Every frame begins at 8mid. Refine a 4×4 cell if **any** pixel at
**any** pilot instant differs from its first packed value, including
the four point-alpha words. The OR of successive change bits is
equivalent, even if the last value returns to the first. No dilation,
threshold, previous-frame mask, display result or reference input.
The 64×4 region is only a traversal group, not the selection unit.

A selected pixel uses all 24 ordered midpoints. Its pilot instants
are slots 1, 4, …, 22; the extra 16 are not 16mid. Unselected
pixels retain the actual 8mid value. A motion entirely between pilot
instants can go unseen. Conversely a point-only change, or a change
already integrated well at eight, can trigger extra work.

## Reading the comparison

Keep the [holdout definitions](holdout_score.md) for continuous
codes, rounded endpoints, signed frame changes and local extrema.
The independent 64mid comparator is finite, not ground truth.

* For **8mid, mixed and 24mid**, all scores use the same two
  pilot masks. The four jump cohorts partition the pixels by
  first then second frame's rate (low = 8, high = 24). Compare
  errors on the *same* cohort. On high-high, mixed follows full
  24mid; on low-low it follows pilot. Only the two switch groups
  take one endpoint from each.
* Seam X/Y scores use horizontal/vertical neighbour pairs split
  by a mask boundary. For jumps, include a pair split in either
  frame once. Compare against both uniform policies at these
  boundaries: the selector itself tends to locate strong edges.
* **Mixed minus 24mid** measures the omitted correction, separately
  from 24mid's own error against 64mid. An omitted correction may
  help or hurt. Jump residuals use both endpoints before squaring.
  `movingOnlyMixed` counts switch sites whose rounded RGB changes
  when neither uniform schedule changes there; the Static64 subset
  also stays still in the reference. `staticOnlyMixed` is the
  converse: both uniform schedules change but the mix does not.
  These are site counts, not judgments of visible flicker.
* The driver checks the region assignments and output equality
  independently of these scores. `refineMask` reports whole cells,
  selected pixels, touched wide tiles and early-exit queries.
  The light store accounts for its own indexing work. Multiplying
  selected pixels by 16 counts extra logical samples only, not the
  cost of preparing the shutter, building strips or delivery.

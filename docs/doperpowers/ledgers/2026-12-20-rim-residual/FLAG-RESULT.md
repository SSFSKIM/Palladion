# The classifier retains the background correction, not a free speedup

**Keep the spatial diversity signal; don't adopt this exact sort
without timing.** W-3d 320 f31→32 only. Joint CPU pin `c63568470`,
receipt `f6acaf07a0f0bafa6ded864f6f28b680b8ba7c5f:docs/doperpowers/ledgers/2026-12-20-rim-residual.counts`.
Four disjoint PASS slices [0,30), [30,140), [140,250), [250,360).
Pooled raw component SSE over 3n before square root. The [selector](flag.h)
sees neither light, quadrant weights nor reference paths. It tests for
possible order exchanges between draws or a projected unmatched edge
of a signed sheet. It cannot detect pure shading variation.

| Truth set | TP | FP | FN | TN |
|---|---:|---:|---:|---:|
| Active pose, simultaneous paths | 106 | 392 | 0 | 2,518 |
| Active pixel-frame, variation across either clock | 19 | 68 | 0 | 290 |
| Pair, variation at either endpoint | 21 | 66 | 2 | 271 |
| Dominant exposed path changed | 4 | 49 | 0 | 153 |
| Active site, same multiset reordered or side changed | 1 | 86 | 0 | 290 |

Zero misses applies to poses and active sites, **not** all pairs.
Two varying pairs have no flag on either active endpoint; their
variation must be on a fixed-only site. A pair can also change
dominant path without any simultaneous spatial split.

| Policy | Active rays | Direct tests | Shades | 360 jump RMS | 23 varying | 4 changes |
|---|---:|---:|---:|---:|---:|---:|
| Fixed | 12,064 | 599,668 | 20,117 | 4.23551 | 1.17508 | .71980 |
| Centroid | 4,899 | 258,645 | 8,076 | .49160 | 1.39009 | 2.57451 |
| Quadrants | 10,997 | 569,500 | 17,656 | .35642 | .37390 | .20502 |
| Flagged | 6,348 | 387,006 | 11,553 | .35635 | .37388 | .20502 |

The flagged and unconditional quadrant results are close, not
identical. Both reduce the pair peak from centroid 6.75381 to
3.21837. Against centroid, flagged won 53 and lost 31 pairs,
largest loss .46995 at (197,126). Ungated lost 186. These are
peak component comparisons in continuous film codes, not byte changes.

The selector skipped 614 fully covered poses and collected 119,539
faces over 2,402 more queries (1,033 floor-only). Collection can be
shared, but the scan, 130,332 vertex depths, 544 interval tests,
130,332 keys, 647,660 sort comparisons, 18,205 segment tests and
42,712 plane pairs remain. Peak key payload 8,192 B. Depth overlap
triggered 386 routes, unmatched edges 112. Even assigning every TP
to the former leaves at least 280 over-selections there. Sorting
and broad intervals must be weighed against 4,649 fewer rays and
6,103 fewer shades than ungated, plus quadrant geometry avoided.
No measured time or other scene follows from this.

# Keep several background contributions where paths can change

**The quadrant correction repairs both large secondary-path losses.**
Selective use had effectively the same quality as unconditional
use here, with fewer rays, but the selector also sorted 130,332
keys. Neither a runtime win nor a general visibility certificate
follows. The remaining failures include exposure timing and
unchanged neighbouring pixels.

Coordinator :378, serial Linux CPU at
`c63568470b4c1a1cd252736669ff14924d7cd675` ([recipe](README.md)).
Receipt `f6acaf07a0f0bafa6ded864f6f28b680b8ba7c5f:docs/doperpowers/ledgers/2026-12-20-rim-residual.counts`.
PASS for all ranges [0,30), [30,140), [140,250), [250,360).
Pair component SSE = 19374.676403 / 261.000767 / 137.194590 /
137.145075; divide by 1080 then take the square root. Fixed and
centroid reproduce [the preceding trial](../2026-12-20-rim-transfer/RESULT.md).
No new clocks, sites or eligibility.

| Matched population | n | Fixed RMS | Centroid | Quad | Adaptive |
|---|---:|---:|---:|---:|---:|
| All cuts | 377 | 4.96203 | .43103 | .30496 | .30488 |
| Prior refusals | 151 | 4.55656 | .59392 | .34794 | .34778 |
| Varying among them | 19 | 1.40229 | 1.39540 | .32847 | .32844 |
| Partial wave | 15 | 1.78950 | .30419 | .29679 | .29647 |
| Pairs | 360 | 4.23551 | .49160 | .35642 | .35635 |
| Varying pairs | 23 | 1.17508 | 1.39009 | .37390 | .37388 |
| Dominant path changed | 4 | .71980 | 2.57451 | .20502 | .20502 |
| Partial-wave pairs | 14 | 1.82140 | .71692 | .73448 | .73437 |

Continuous film codes, pair rows difference signed errors. With
the same eight times, varying-site spatial RMS fell from 1.50861
to .18336 adaptive; no varying site still missed by more than one
rounded code. Over all pairs, peak fell 6.75381 → 3.21837 at the
new worst (173,130). Same-clock jump RMS .39582 → .14478.
Against centroid, adaptive improved 53 and worsened 31 pairs;
unconditional improved 140 and worsened 186. Both lost at most
.46995, at (197,126). There the earlier unchanged blue error
+1.45812 meets −.15841, giving a 1.61653 jump. Do not infer every
adjacent residual improves from lower pixel RMS.

## The two counterexamples

* f31 (182,120): the centroid omitted the bowl. Weighted
  transmitted paths through and around it now have masses .27500
  and .27480. Signed red changed −5.78591 → +.50150 against the
  unchanged f32 +.24936. Peak jump 6.03527 → .25215.
* f32 (198,126): the torus now gets .33333 mass, floor alone
  .66534. Red +5.66042 → −.74179 against f31 −1.09340. Peak
  jump 6.75381 → .35161. All eight poses at both problem
  endpoints were flagged.

## What the classifier buys

The flag selected 498/3,016 active poses: all 106 with simultaneous
multiple signed background paths, and 392 others. At site level
19 true and 68 false positives, zero missed. At pair level 21
true positives, 66 false positives, **two misses**: that target
includes varying paths on fixed-only neighbours. All four
dominant-path changes flagged. The summed per-pose transmitted
path half-L1 fell 1.53359 → .48505 on either quadrant route.
7,810 positive lane probes, none lacking local path support,
maximum mass discrepancy <5.33e−14 and no skipped poses.

| Active work | Rays | Triangle tests | Shades |
|---|---:|---:|---:|
| Fixed | 12,064 | 599,668 | 20,117 |
| Centroid | 4,899 | 258,645 | 8,076 |
| Quad | 10,997 | 569,500 | 17,656 |
| Adaptive | 6,348 | 387,006 | 11,553 |

Adaptive also paid 54,120 fan tests, 3,405 fan clips, 530
wet clips and the flag work including 647,660 sort comparisons
and 18,205 segment tests. Unconditional Quad needed 290,608 fan
tests and 22,373 fan clips but no selector. Charge shared geometry,
collection and ordering as in the method. No whole-frame or
hardware claim.

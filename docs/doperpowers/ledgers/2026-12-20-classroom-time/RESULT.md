# Midpoint leads on average, not on worst jumps

**With independent opening picks, Mid8 is the strongest of these
three eight-pose candidates for this shot by mean-square error.**
It wins the displayed edit RMS on each pair vs R15. R15 has the
smaller worst edit jump; GL8 wins the smooth translating wall
integral but not the reveal. This is evidence, not a default.

[Private CPU comparison](README.md), five complete pairs PASS at
`0846d46a415218a649b78b725a052239ead01c67`. The initial source
`d37ff3345` lacked the moments namespace alias in exposure.h;
use the corrected coordinator pin above for reproduction. Raw
`4bd1936a9:docs/doperpowers/ledgers/2026-12-20-classroom-time/pairs.counts`.
NovaZeeke's Japanese Classroom via Benedikt Bitterli, CC BY 3.0.

## The same 2,852 targetJump site-transitions

Root pooled component SSE after dividing by 3n (scalar Y by n).
Y is premultiplied relative scene luminance before film. RGB
is in continuous display levels. Outliers count rounded edit
jump errors exceeding one level, not differing endpoint pixels.

| Clock | Y RMS base / coral / edit ×10⁻³ | RGB RMS base / coral / edit | Edit peak | Outliers | Paid shades |
|---|---|---|---:|---:|---:|
| R15 | .52145 / .65273 / .58810 | .08920 / .16416 / .14872 | 2.086 | 24 | 134,536 |
| Mid8 | .44477 / .56849 / .53639 | .07644 / .13424 / .12388 | 2.393 | 9 | 134,841 |
| GL8 | .88839 / .83358 / .90808 | .14800 / .21375 / .19954 | 2.696 | 52 | 135,315 |

Shade bills cover all 9,994 endpoint jobs, counting frame 59 twice
only for work. No geometry or budget fallback. Each arm's edit
jump RMS vs its own clipped clock is under 2.18e−8. The comparison
is effectively between times, not spatial rules.

| Start | n | Edit RMS R15 / Mid8 / GL8 | Mid8 wins / losses vs R15 by pixel peak |
|---|---:|---|---:|
| 58 | 28 | .39420 / .34029 / .44247 | 17 / 7 |
| 59 | 276 | .37193 / .33143 / .58858 | 141 / 113 |
| 65 | 771 | .09816 / .06265 / .06714 | 404 / 88 |
| 77 | 817 | .09236 / .07564 / .06536 | 379 / 112 |
| 89 | 960 | .08007 / .05113 / .07564 | 469 / 193 |

## Where the ranking fails

- f59→60 (962,501): M192 blue edit −2→−83, R15 −1→−82,
  Mid8 −1→−84. R15 misses both endpoints yet matches the
  rounded jump. Mid8 has the largest increase in continuous
  peak error vs R15 here (+1.455); its own worst error is
  nearby at (961,501). Worst *continuous* residual and worst
  *rounded* discrepancy need not coincide.
- f77→78: original Y RMS ×10⁻³ is .21153 / .22871 / .18640.
  Mid8 also loses to R15 in revised and edit Y here even as
  displayed edit RMS improves. Integration and display are
  not interchangeable objectives.
- Pooled edit RMS vs just the early 96 of the two interleaved
  halves is .14197 / .14716 / .21505, reversing the first two.
  Against the late half: .19056 / .14572 / .21355. Each half
  is phase shifted by ±1/384 frame; R15's mean is 112/225,
  close to the early mean, not .5. The halves are a sensitivity
  check, not two independent centred references or a bound.
- Across 352 translating normal/speed cases the phase-integrated
  coverage RMS is .001102 / .000574 / .000182. Both alternatives
  beat R15 on each integral, not at every phase. GL8's longest
  empty interval is .18343 frame vs .125 for Mid8. On the two
  reveal transitions GL8 edit RMS is .57667 vs Mid8 .33225.
  And a unit-range cosine at eight cycles/exposure integrates to
  .5 but Mid8 samples only zeros; at 7½ cycles R15 sees only ones.

[Span picks](PICKS.md) match all 39,976 ordered face and binary64
depth queries. The 12,560 vs 19,324,306 box counts exclude 2,709,000
new sign dots, 662,200 lane tests and 67,619 leaf rechecks. No device
speed inference. No unequal-view merge touched metal on this shot.
In the separate [glint stress](GLINT.md) at roughness .04 the R15
peak merge error .583 drops to .074 with roughness weighting at the
same shade count. That tests a deliberately sharp synthetic highlight,
not a general-purpose material weighting rule.

# A more uniform static footprint is not a safer moving footprint

**Keep fixed R15 as the comparison.** The same decorrelated table
that improves every stationary wall direction tested loses on
351/352 translating wall cases. On the classroom it lowers peak
edit error on four of five transitions yet raises RMS on three,
and has more losing than winning sites on **every** transition.

[Joint study](README.md) `4e13197a5`; coordinator CPU receipt
`defb31d83:docs/doperpowers/ledgers/2026-12-20-classroom-space/pairs.counts`,
five full PASS. NovaZeeke, Japanese Classroom via Benedikt Bitterli,
CC BY 3.0. Both alternatives use 319,808 ray/shade samples over
the five pair jobs (including the repeated endpoint 59), no face
or target disagreements with the independent projection, identical
opening face/depth vectors, no target hits outside targetJump.

## Motion of the displayed edit

Matched targetJump site counts. Continuous code RMS and maximum
absolute component across channels, fixed → net. Spatial compares
with clipped R15. Time compares clipped R15 with M192, shared.
Win/loss counts compare absolute pixel peaks, not squared errors.

| Start | n | Total RMS | Spatial RMS | Time RMS | Peak | Wins/losses | >1 rounded |
|---|---:|---:|---:|---:|---:|---:|---:|
| 58 | 28 | 1.021→1.037 | .896→.985 | .394 | 3.381→2.867 | 9/10 | 10→10 |
| 59 | 276 | 1.026→1.307 | .935→1.276 | .372 | 7.566→9.687 | 104/124 | 72→102 |
| 65 | 771 | 1.467→1.349 | 1.462→1.342 | .098 | 15.813→11.511 | 175/231 | 141→147 |
| 77 | 817 | 1.353→1.127 | 1.367→1.137 | .092 | 9.854→9.073 | 194/263 | 198→123 |
| 89 | 960 | 1.238→1.368 | 1.249→1.363 | .080 | 10.649→10.440 | 286/328 | 214→197 |

Pooling SSE over 2,852 site-transitions gives edit RMS
1.31683→1.28914 and 635→579 rounded outliers. This hides both
the 59→60 regression and the dependence on which picture matters:
original RMS .72906→.74251 (worse on four pairs), revised
1.44460→1.44373. These are not independent scenes.

- (957,501) f59→60 has zero eraser at f59. At f60 M192 and
  R15 area both give .518 exposure. Fixed .533 gives a blue
  change of −21 vs −20 reference; net .600 gives −30. The
  largest pixel regression here (+8.645 continuous levels) is
  not an opening-visibility change or a failure to find support.
- (952,500) f65→66 is the opposite: M192 blue edit −90→−74,
  fixed −90→−90, net −90→−80. Yet f65 alone loses more rounded
  edits (3→8). At (956,513) even on the strong 77→78 pair the
  predicted blue jump worsens from +34 to +42 vs +35 reference.
- At (881,519) f89→90 both miss a tiny first-frame green edit.
  Next exposure .0694 by M192, .0667 fixed, .1000 net; the
  latter's blue jump is −27 vs −18. This is distinct from
  recovering lost rounded presence.

[Analytic validation](VALIDATION.md): selecting a different offset at
each node helps a stationary stripe, but a translating contour already
moves relative to the repeated stencil. Uniformity of the marginal
positions is not uniformity after projection onto that moving normal.
The next comparison should measure **visible area per pose**, rather
than fit another table to these trajectories. No native cost inference.

# Both later clocks recover the reveal; preserve the opening explicitly

**R15 is the better candidate when opening visibility must come
from the eight shaded poses. Mid8 had the lowest RMS and peaks
for the edit jump if a separate opening query is affordable.**
Neither dominates at every pixel. Keep the authored rule unchanged.
The remaining error is mainly spatial on these two transitions.

[Credited fixture, method and controls](README.md), NovaZeeke's
Japanese Classroom via Benedikt Bitterli, CC BY 3.0. Coordinator
:391, Linux CPU at `398c4a45e9a610e9a2efe2803dc67cc1056d2400`,
both complete pairs PASS. Raw receipt
`e89882c5e75b16610b92f9cacd3ac0d479731a9b:docs/doperpowers/ledgers/2026-12-20-classroom/clocks.counts`.
U8 reproduced [the prior comparison](EMERGENCE.md). No native
timing or general clock ranking follows from one disocclusion.

## Same sites, same 192-midpoint reference

RMS of the change in signed display error, continuous 0–255
levels, from raw component SSE divided by 3n before rooting.
Edit is the difference of two displayed pictures, not film
applied to the colour delta. The two targetJump cohorts have
28 and 276 sites respectively; both include f59.

| Pair | Clock | Base | Coral | Edit | Edit peak | Edit spatial / timing RMS | >1 rounded edit jump |
|---|---|---:|---:|---:|---:|---:|---:|
| 58→59 | U8 | 2.473 | 2.891 | 2.493 | 6.043 | .744 / 2.380 | 19 |
| | Mid8 | .537 | 1.006 | .914 | 2.795 | .853 / .340 | 10 |
| | R15 | .573 | 1.107 | 1.021 | 3.381 | .896 / .394 | 10 |
| 59→60 | U8 | 2.258 | 3.391 | 3.490 | 12.284 | .925 / 3.411 | 208 |
| | Mid8 | .526 | 1.024 | .953 | 5.832 | .888 / .331 | 77 |
| | R15 | .569 | 1.111 | 1.026 | 7.566 | .935 / .372 | 72 |

The peak ordering is not the rounded-miss ordering. At 59→60
R15 has five fewer misses above one rounded level than Mid8
despite the higher continuous peak. Across the complete footprint
unions (938 / 905), edit jump RMS U8 → Mid8 → R15 is
.431 → .158 → .176 and 1.927 → .526 → .566.

At (962,499), the old second-pair peak, the reference blue
edit is −18 then −73, a jump of −55. U8 gives −68, Mid8 −56,
R15 −55. More generally the lost rounded edits at f59 fall from
six to two / three, and at f60 from 40 to 20 / 23 (Mid8 / R15).
Neither invents a rounded edit. At f60 the reference eraser
exposure is 84.84088 pixels, U8 74.43750, Mid8 84.78125 and
R15 84.68333. Close totals can hide wrong placement.

## What still goes wrong

Against U8, Mid8 improves 18 and worsens three edit jumps on
the first target set, then 209 / 29. R15 gives 16 / 4 and
201 / 35. The largest R15 loss is +5.006 levels at (958,500):
f60 R15 area .93891 but four lanes .96667 vs M192 .95474.
The blue edit rounds to −86 vs −79. At the new Mid8 peak
(962,502), f60 Mid8 area .89736 is close to .90165 M192, but
four lanes give .93750. Its blue edit is −81 vs −75. After
retiming, the same-clock spatial peak exceeds the timing peak
on both target sets for both alternatives. The two residuals
are signed, and compensation can help or hurt.

## Costs are alternatives, not cumulative

Each clock shades four lanes at eight poses: 60,032 / 57,920
primary queries across the two endpoints per pair. Mid8 adds
7,504 / 7,240 unshaded opening queries. Its first shaded pose
differs in face ordinal from opening on 679 / 878 lanes; it
cannot silently replace opening visibility. Retaining the actual
opening reproduced all four IDs and depths. R15 uses no extra
pose, but changes times and weights.

The independent material derivative and full precision response
matched the full edit. The compact two-byte response had no
rounded disagreement on the first pair but 4 / 5 / 7 on the
second in U8 / Mid8 / R15 order, despite peak error below .073
level. No rounded edit appeared or vanished from packing. This
is a same-clock storage trade-off, not the temporal error above.

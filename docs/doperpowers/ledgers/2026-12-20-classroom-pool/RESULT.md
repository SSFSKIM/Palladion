# No whole-pose reverts; the opening now matters

[Response pooling](README.md) removes the budget fallback on this
shot. The **later three** edit jump errors now come mainly from the
opening stencil; the first two come mainly from timing. The four
opening samples were preserved deliberately for ownership. They
need not be the estimator of opening *colour*.

Private CPU control `f9450f8e8`, coordinator receipt
`49fadbc45:docs/doperpowers/ledgers/2026-12-20-classroom-pool/pairs.counts`.
All five complete pairs PASS. NovaZeeke's Japanese Classroom,
Mitsuba version by Benedikt Bitterli, CC BY 3.0.

## Matched displayed edit jump

Continuous RGB RMS over the original targetJump cohorts; last two
columns are pooled peak component and count of rounded errors >1.
Opening is the replacement term vs clipped R15; time compares clipped
R15 with M192. These components can reinforce or cancel.

| Start | n | Fixed | Previous moments | Pool | Opening | Time | Peak | >1 |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| 58 | 28 | 1.021 | .394 | .394 | .00021 | .394 | 1.168 | 1 |
| 59 | 276 | 1.026 | .468 | .398 | .179 | .372 | 2.425 | 23 |
| 65 | 771 | 1.467 | .572 | .252 | .214 | .098 | 4.179 | 44 |
| 77 | 817 | 1.353 | .887 | .260 | .242 | .092 | 4.468 | 38 |
| 89 | 960 | 1.238 | .678 | .316 | .282 | .080 | 3.395 | 42 |

Across 2,852 site-transitions, fixed → previous → pool: base
.72906→.43802→.17148, coral 1.44460→.78740→.32234, edit
1.31683→.70088→.29506. Edit outliers 635→248→148. Opening alone
.24314, time .14872 (24 outliers). Do not add those RMS values,
or treat the clipped time residual as a lower bound.

- At (934,506) f89→90, the old blue jump +60 vs reference +49
  becomes +46. Pool recovers the f89 thin coverage that the
  previous seven later reverts missed but overshoots the correction.
- At (905,513) f77→78 the previous estimator had useful cancellation:
  blue jump −74 vs −75 reference. Pool gives −71. At f78 the pool
  mass is .95152 vs .96414 clipped R15, .96656 M192. The increase
  in continuous peak error is 2.908. At nearby (907,513) the
  pooled blue jump is −8 vs −4; clipped R15 already gives −4.

## Accounting and limits

Across 9,994 pixel-exposures (including f59 in two different
transitions) 39,976 opening queries remain. All 125,376 later
parts replay bitwise. Discovery drops from 50,647,724 BVH boxes
to 57,684 **plus** 1,816,257 span gates, 88,109 spans, 728,548
local tests and 1,227,366 polygon splits. Opening rays still cost
19,324,306 boxes. The 1,942 local vs nearest tag disagreements
across all parts each carry at most 1.12e−13 mass. Neither tag
changes the estimated owner.

165,352 unrestricted slots − 3,713 exact coalescences − 3,727
unequal-view joins = **157,912** vs 160,653 previous and 319,808
fixed. Exact sharing alone leaves 417 sites above 32, max 81.
Only those sites merge unequal views. No fallback masks needed;
the area-prioritization path has only synthetic evidence. Exact
and unequal stages each change zero rounded base, coral or effect
pixels. Unequal joins cost up to 8.41e−9 continuous jump levels
on the complete unions. No inference about sharper materials.

The schedule pays 1,022,516 key tests, 2,582,279 pair tests,
597,376 eligible distances and 63,825 moved group records. Peak
retained endpoint payload 938,144 bytes, per-site schedule scratch
35,832 bytes, excluding inputs, transient allocations and audits.
These are not wall times, full-frame or device measurements.

# Opening colour limits the later sweep, not the first reveal

Separating the four opening pick rays from colour **works on
this shot**. The same improvement is present when *only* opening
colour is replaced and later lighting is held fixed. After the
change the measurable residual here is time integration, not
centroid placement or regrouping.

[Private CPU comparison](README.md) `603f71321`, coordinator
`e288125d0:docs/doperpowers/ledgers/2026-12-20-classroom-opening/pairs.counts`.
Five full pairs PASS. Japanese Classroom by NovaZeeke via Benedikt
Bitterli (CC BY 3.0). Opaque analytic model, no native, overlay,
authored setting or pick behaviour change.

## Displayed edit jump

RMS in continuous display levels over the matched targetJump sites.
The hybrid and the time-only clipped control agree with area at the
precision printed here. Last columns are area peak and number of
sites with >1 rounded edit-jump error.

| Start | n | Stencil opening | Area opening | Peak | >1 fixed→area |
|---|---:|---:|---:|---:|---:|
| 58 | 28 | .39417 | .39420 | 1.168 | 1→1 |
| 59 | 276 | .39790 | .37193 | 2.086 | 23→20 |
| 65 | 771 | .25233 | .09816 | 1.068 | 44→1 |
| 77 | 817 | .25957 | .09236 | 1.092 | 38→0 |
| 89 | 960 | .31642 | .08007 | 1.163 | 42→2 |

The two reveal pairs pool to .39756→.37403; the three later pairs
.28035→.08981. Across all 2,852 site-transitions, base
.17148→.08920, coral .32234→.16416 and edit .29506→.14872;
148→24 rounded edit outliers. Edit jump RMS against the hybrid
was 2.07e−9 or less, against clipped R15 2.18e−8 or less.

- At (907,513) f77→78 the displayed blue edit jumps −8 by the
  previous pool, −4 by the hybrid, candidate and M192.
- At (961,501) f59→60 M192 jumps −88. The previous pool gives
  −85, the hybrid and area −84. Better spatial integration
  removes some helpful cancellation. At f59 none of these
  eight-pose estimates sees the .00781 M192 eraser mass here.

## Ownership is not coverage

39,976 unshaded ordered ID/depth queries all match. At opening,
4,609 site-exposures have positive target area, 4,515 a positive
lane. The 94 area-only cases total 5.0712 pixel areas; no
pick-only cases. This is instantaneous coverage, not 94 lost edits.
Frame 59 occurs in both pair jobs. Picks still cost 19,324,306 box
visits and 4,337,415 triangle tests.

Opening adds 8,246 batch boxes, 259,515 gates, 104,469 local builds
and 17,634 parts. Across all poses: 143,010 owners − 4,361 exact
joins − 4,113 unequal-view joins = **134,536** paid shade slots vs
157,912 with the stencil opening. No reverts. 418 site-exposures
use approximations; 575 reduced representatives include opening,
none metallic. The scheduler now pays 3,665,426 pair tests, up
from 2,582,279. No inference of speed or glossy-scene robustness.

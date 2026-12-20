# Discover both full transits and late arrivals

**Keep the event test for fast persistent edges at 1080p.** Just
27 of 755 new corrections were between the sampled instants rather
than confined to the tail. They accounted for **41.6%** of the
new sites' initial squared RGB error and both misses exceeding
one rounded code. But looking only for changes of sampled class
would leave the other 58.4%. At preview size the peak did not
move; these measurements do not justify the extra work there.

Coordinator :357, single Linux CPU run, [recipe](README.md) at
`70a7f50bc01aca3cecaefa889d5aa6bd1a00a1a8`: **PASS**. Raw receipt
`10a8fbdaca778c66c45404dfd65cfa6f91a4927f:docs/doperpowers/ledgers/2026-12-20-axis-events.counts`.
Three frames, same eight nodes and same 192 reference midpoints.
No native, timing or whole-image claim.

## Where the correction matters

Continuous 0–255 RGB component errors against clipped M192 after
film. Before means the prior refined policy, thus original four
rays per pose for these newly selected sites. Pixel comparison
from receipt lines 183–187. No new site had both a gap and a
tail event. Subtract tail n·RMS² from total n·RMS² and divide
by 27 before taking the square root for the gap row.

| 1080p additions | n | RMS before → events | Better / worse | >1 rounded before → events |
|---|---:|---:|---:|---:|
| Gaps only | 27 | .51642 → .00758 | 27 / 0 | 2 → 0 |
| Tail only | 728 | .11777 → .00456 | 557 / 170 | 0 → 0 |
| All new | 755 | .15136 → .00471 | 584 / 170 | 2 → 0 |

Peak on additions fell 1.83792 → .01578. The largest loss was
.01048; one tie to 1e−6. Peak absolute dwell errors for new top
and floor masses were .00004463 and .00006585. Neither correction
pointed away from M192 when both changes from R15 exceeded 1e−9;
three sites had no appreciable mass change. This is not a sign
guarantee on the original set. All 19,492 previously corrected
sites kept exactly their estimates.

- f51 (649,1049): floor .2 → .19284465 vs .19279343, solely
  j1→2. Peak error 1.03700 → .00991; jump into f52
  1.03683 → .00974.
- f51 (642,1053): all eight poses pure floor. The end covered
  .01569356 by extrapolated sweep vs .01566382 by M192. Peak
  .68154 → .00095. At adjacent (641,1053) no event, M192 pure
  floor; peak unchanged .000019. Both positives inherited
  exclusion; mere tile membership did not promote the negative.
- f52 (678,1011) still needed an unsampled floor light, despite
  already being discovered. Paid peak .06576 vs 5.42250 reverting
  the correction and .83474 holding the tail.

## Continuity and limits

Each row compares signed error differences on **matched pairs**.
The initial packet set is a subset of the prior refined set.
The expanded set adds 531 scored pairs, not 531 more observations
of the same population.

| 1080p pairs | Scored / unavailable | RMS before → events | Peak before → events |
|---|---:|---:|---:|
| Initial packet | 20,585 / 30 | .05725 → .05344 | 1.03683 → .26418 |
| Prior refined | 20,654 / 84 | .05730 → .05350 | 1.03683 → .26418 |
| Added | 531 / 2 | .16306 → .00463 | 1.83790 → .01580 |
| Expanded | 21,185 / 86 | .06219 → .05283 | 1.83790 → .26418 |

Of 471 affected prior pairs, 343 improved, 127 worsened (maximum
loss .01473). The new peak at (884,825) comes from two **already
active** sites, red errors +.17357 then −.09061. More discovery
cannot fix it. Likewise at 320 (147,137), both active: .36751
peak unchanged on 738 original and 769 expanded pairs, eight
unavailable on the latter. There all 12 added sites were tail
only, peak .00856 → .00059.

## Marginal work

At 1080p the 7,339 halo sites needed 58,712 finite edge tests,
4,437 roots and 121,861 sign intervals. The independent geometry
audit saw changes on 738 of 770 events and none outside them
within the halo. The 32 others are not validated by M192: it
can miss short contacts. Of 770, 651 inherited a proven rectangle;
119 required masked retries, 15 declined. Charge 2,068 additional
box visits over 20,050, 10,989 plane pairs, 50,112 transformed
planes, tile and set work, 6,040 constant states and 1,173
additional signed updates. At 320 the halo was 654 → 13 → 12,
151 additional box visits and 24 additional updates.

New 1080p sites used 617 anchor shades for materials represented
at R15 plus 343 newly exposed top and 137 newly exposed floor
shades. Of those extra shades 14 top and four floor lacked M192
support above 1e−9. No M192 lit region above that threshold went
unrepresented on admitted sites. Preview added 12 anchors and
12 extra top shades. These counts exclude verification; fewer
samples alone do not establish a faster implementation.

# Exposure support and light work, frames 50–52

**Finding the crossing does not supply the light.** On the 755 newly
admitted 1080p pixel-frames, 462 (frame, pixel, lit region) keys had
reference support but no eight-pose anchor. They are **keys**, not
necessarily distinct pixels. Even before looking at the reference,
617 anchors on 755 sites imply at least 138 sites qualified for no
eight-pose anchor. Treating side and end as a shared dark
term is specific to this stock fixture.

Private CPU receipt: `10a8fbdac:docs/doperpowers/ledgers/2026-12-20-axis-events.counts`,
joint source `70a7f50bc`, unchanged [audit](keys.h) from `3901c672b`.
Lines 170–187, threshold 1e−9 on integrated mass. The candidate uses
the same j4 virtual centre lighting for both kinds of call. M192 is an
independent midpoint reference, consulted only after the decision.

| 1080p cohort | Region | Eight-pose anchors | Additional calls | M192 keys absent at eight poses | Sum of their M192 masses |
|---|---|---:|---:|---:|---:|
| Prior 19,492 | top | 12,920 | 0 | 0 | 0 |
| Prior | floor | 13,342 | 215 | 209 | .233353 |
| Added 755 | top | 229 | 343 | 329 | .290530 |
| Added | floor | 388 | 137 | 133 | .055698 |

The expansion costs **1,097** centre calls, not just the 480 for
regions absent at eight poses. The original 26,477 calls include five
anchors no longer used by the corrected mass. The three shared dark
evaluations, discovery, and control work are separate. In the added
cohort the no-extra-light budget would revert 120 sites. The paid
arm left no M192 lit region unrepresented in either admitted cohort;
18 new-region calls on added sites and six on prior sites lacked M192
support. That does not prove waste: M192 can miss short contacts.
No inference about declined sites or continuous completeness.

* Lines 153–155: f51 (649,1049) and (642,1053) have floor support
  at sampled poses. Pay the floor anchor on admission and correct
  the duration; no additional lit region. (641,1053)
  remains fixed. Line 170: f52 (678,1011) had no floor anchor.
  Swept floor .002784 vs M192 .002807; peak code error 5.42250
  reverting **both** masses, .83474 holding the tail, .06576 paying
  for the floor with corrected masses. These differences do not
  isolate the light term alone.
* Lines 188–195: the worst added residual (.01578) has no missing
  key. Substituting M192 masses at the same anchor reduces it to
  .00161. Lines 201–203: the remaining .26418 peak jump is between
  two previously admitted sites with represented top then floor,
  not a failure to discover a new lit region.
* Lines 71–81: at 320 wide the 12 added sites cost 12 floor anchors
  and 12 additional top evaluations. Eleven top keys have M192
  support totalling .000187; no added site exceeded one rounded code
  before correction. This preview does not justify extra work on
  lighting grounds.

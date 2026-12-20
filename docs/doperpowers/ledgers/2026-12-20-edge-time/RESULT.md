# The sweep repaired the f52 loss; missing shades still cap the result

**Carry the refined signed sweep with the extrapolated tail.** At
1920 f52 (694,996), fixed rays missed by .45251 codes; R15 area
plus one shade per region missed by 4.54152. With exactly the same
shades, the sweep missed by **.09725**. Top mass changed .04657219
→ .03208672 against .03190831 at M192. The [continuous bound](loss.md)
also puts it closer than the lucky fixed estimate .03333333.
The held-tail estimate ties here; both fold the tiny new floor
into the dark constant. This one site would not justify the tail.

[Source](study.cpp) 425cd1295, coordinator's Linux CPU turn with
[the stated flags](README.md), all controls passed. Raw output
`e3dcaa3e9:docs/doperpowers/ledgers/2026-12-20-edge-time.counts`.
Original 448966de6 guard, 320/1920 f50–52, 328/9,061 admitted
pixel-frames and 325/9,824 adjacent pairs. **Not** the expanded
packet set. No new reference poses, native work or timing.

| Arm | 320 RGB RMS / peak / jump RMS | 1920 RGB RMS / peak / jump RMS |
|---|---|---|
| Fixed | 1.84117 / 11.466 / 2.01580 | 1.36030 / 24.595 / 1.51723 |
| One, R15 | .11471 / .536 / .14362 | .65790 / 6.258 / .72145 |
| Single diagonal | .45064 / 1.769 / .54375 | .86775 / 5.422 / .96183 |
| Refined, tail held | .15097 / .853 / .17613 | .64683 / 6.597 / .71376 |
| Refined sweep | .05957 / .205 / .07116 | .17184 / 5.422 / .18344 |

- Against one, sweep improves 242 / 7,872 pixel-frames and
  worsens 86 / 1,039; worst increase .10965 / .09132 codes.
  At 320 f51 (109,174) it actually worsens the old example
  .09206 → .09895. At 1920 f51 (652,1048) the originally
  unobserved top improves .28167 → .10260; (651,1053) floor mass
  .033130 → .013614 versus .013586 reduces the old one peak to
  .01030. Peak adjacent errors are .2530 / 5.4442 after sweep.
- The coarse control fails both pooled RMS comparisons. A single
  diagonal adds .05 to the synthetic twisting-edge integral;
  subdivision drops this to .001282. At 1920 the held-tail arm
  misses by >1 byte at 501 sites versus 467 for one and 31 for
  sweep. No altered light fits or additional poses explain this.
- Geometry RMS versus M192 (top / floor) at 1920: .004343 /
  .004812 for one, .000672 / .000292 for sweep. But on **internal
  cuts** alone, 2,546 sites, held is *better* on RGB (.25451 vs
  .31884) despite higher top RMS. The refined sweep leaves 30
  >1-byte internal misses versus 3 for held. The worst remaining
  5.42250 at (678,1011) equals one's peak there. This receipt
  does not identify that site's decision. Report those decisions
  explicitly in the joint control rather than inferring causality.
- No simplex failures. At 1920, 26+26+24 = **76** sweeps reverted
  for insufficient light support, vs none with tail held. Another
  34+37+36 = 107 charged small masses to dark, maximum .000937.
  At 320 there was just one small absorption. A one-shade estimator
  can use geometry from one pose to shade a region observed at
  another; it has no such shade if all eight poses miss. A new
  virtual evaluation at the existing anchor would be **extra
  lighting**, not an improvement at the same budget.

The three refined frames at each scale processed 192 unique
contributing edges in all, including the final intervals, in
1,066 / 5,704 patches, 2,132 / 11,408 triangles, 9,596 / 57,815
row visits and 17,660 / 119,681 clipped cells. Only 5,401 /
39,909 updates reached active sites. Still charge the original
geometry, guard, projection replay, triangle work, rejected
lookups and 572 / 12,300 anchor shades plus three shared dark
constants. The controls and references are additional audit cost.

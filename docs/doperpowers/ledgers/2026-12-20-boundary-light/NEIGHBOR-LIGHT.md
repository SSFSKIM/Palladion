# The inactive neighbour cannot be fixed by relighting its hits

**Restore correction eligibility at the failing pixels, not extra
lighting at already admitted pixels.** Both largest f51→52 jumps
in `4bdc80606:docs/doperpowers/ledgers/2026-12-20-packet-time.counts`
occur on pixels discovered at both frames. In f52 they failed
the packet check but passed the scalar neighbour audit. On the
unchanged f52 lanes the 1080 site has **no variable lighting**
and the 320 site can change by **less than .8 code** by choosing
different physical floor colours at its existing floor mass. Its
actual error exceeds 7.12. These are conclusions about the two
peaks, not every adjacent pair.

Joint evidence:

* `469cdf7db:docs/doperpowers/ledgers/2026-12-20-edge-time/joint.cpp`
  initializes **every** arm to the fixed four-ray output and
  only replaces the estimates and diagnostic anchors on active
  records. In particular the reported adjacent `anchor192` is
  **not** an oracle at an inactive endpoint.
* `0d698f311:docs/doperpowers/ledgers/2026-12-20-edge-time/NEIGHBORS.md`
  establishes the top and floor fractions, packet switch and
  fixed error intervals. `31ebb7048:docs/doperpowers/ledgers/2026-12-20-axis-predepth/ADJACENT.md`
  identifies real wave intrusions elsewhere in the same packets.
  These are distinct from missing-light fallbacks on already
  admitted sites.
* No new pose or rendering. The stock material is not the
  [edited specular bevel](../2026-12-20-region-light/RESULT.md).

## Colour contributions at the two inactive endpoints

| f52 site | fixed top / floor | M192 top / floor bounds | lit jump | inactive fixed error |
|---|---|---|---:|---:|
| 320 (151,133) | 0 / 2⁄15 | .02724–.02743 / .12772–.12859 | 7.34559 | 7.1277–7.2361 |
| 1920 (922,785) | 0 / 0 | .004097–.004123 / 0 | 1.51731 | 1.4131–1.6198 |

The remaining weight is the common ambient side A. All fixed
lanes miss the +Z top throughout f52. At 1080 each is a −X
face with negative N·L; its entire scene RGB is A regardless
of time or view. At 320 only the floor varies. The following
enclosure shows why a better floor fit is not the answer.

Use [the same lighting equations](../2026-12-20-temporal-light/AXIS.md)
with z=Vz, p=V·L, w=√((1+p)/2), l=Lz. The centre values at the
existing j=4 and full space-time enclosures are:

| width | z centre | p centre | p′ centre per radian | z range | w range |
|---|---:|---:|---:|---|---|
| 320 | .420933 | −.044789 | −.213022 | .418–.424 | .6894–.6928 |
| 1920 | .411817 | −.052372 | −.218066 | .4112–.4124 | .6875–.6892 |

Allow spatial chord √.5/f and rotational change of p at most
|p′|δ+.508 δ²/2 with δ=π/450 (the larger angular distance
from j=4 to an exposure end). Rotation does not change z.
For N=+Z write U=P D_GGX as in AXIS. By bounding P(z) and
the distribution separately, U on top is in [.273,.326] and
[.279,.297]. Thus the **direct** green is at least .492 in
scene units (2.91 times c+F(U−c), c=.6 l/π, F≥.0426).
The omitted positive green contribution is at least .01340
and .002015 respectively before film. On the 320 square
floor U∈[.1588,.1624], F∈[.0426,.0429], c=.18 l/π. Floor
RGB lies in [.172,.181] with each component varying by at most

    3(.0429 × .0036 + .0003 × .114) < .000567.

The extra floor mass versus M192 in the fixed estimator is at
most .005614, worth <.00071 scene green even using .181−A_green.
This does not offset
the missing top. The floor-colour change at the fixed mass is
less than .000076 per component. The area statement refers to
a physical region; the measured reference uses signed replacement
quadrature for floor, not conditional floor samples.

## Through film at fixed 320 masses

For any physical floor mean B at this site, A+(2/15)(B−A) lies
inside the channel box [.032,.034]×[.070,.073]×[.035,.038].
Use the matrices from [the square analysis](../2026-12-20-temporal-light/AXIS-SQUARE.md).
The positive input product's green column is (.373787,.754138,
.178872). Thus each inset component with green coefficient g is
in [.032+.038g, .038+.035g]. On those ranges the three contrast
outputs lie in [.267,.286], [.309,.324], [.242,.263], by
the increasing LUT on index ranges 1994–2031, 2092–2114 and
1932–1980. Signed inverse outset sums place the pre-power
components in [.260,.290], [.309,.335], [.226,.266]. After the
power and inverse primaries every channel exceeds .025.

A conservative maximum-norm gain in code units is

    112.1 × .025^(−1.4/2.4) × 2.33 × 2.2 × .335^1.2
        × 1.51 × 2.2 / (11.43 × .038) < 10,300.

Here the contrast slope in normalized log input is below 2.2
over [.47,.52], using the same generator polynomial; the
remaining factors bound sRGB, primaries, the power, outset
and log. Consequently a floor recolouring changes the displayed
result by <.8. This argument does not assume green is the peak
channel and does not multiply a coverage RMS by a contrast.

## What scales

On 19,376 **active** 1080 sites the paid sweep was .04546 RGB
RMS / .20585 peak; dense masses with the same anchor were
.03054 / .10616, the sweep versus those anchor colours .02162
RMS. Of 26,117 base virtual lights, another 215 floor evaluations
were paid, none top. The 81 budget refusals improve from
1.86473 RMS (revert to one) to .06859 (pay); the budget's worst
5.42250 falls to .06576 at that site. This is an active coverage
and missing-area problem distinct from the adjacent packet switch.

On these two **inactive** sites the ordinary R15 geometry already
contains the top (.027538 and .004857), so the existing one-shade
path would request its colour if admitted. A cheap scalar
recheck on failed packets has a route to both witnesses; more
accurate light inside the untouched fixed region does not. Do not
attribute all 1080 adjacent RMS to the two peaks or ignore the
30 pairs where even scalar isolation could not be established.

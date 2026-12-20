# Transfer the ordered correction to cuts, not the entire patch

**All five sampled cuts improved; all four uncut neighbours got
slightly worse.** This establishes a full transmitting prefix
over a real layered background, not a partial wave or a general
changing stack. Coordinator :365, eng2, [one serial CPU run](README.md)
at `0ee3dc48faf0e724ddeedbfc6bd9d831b50bb90e`: **PASS**. Receipt
`06e979b20b30b7f1b2cca64590e26eb3edd28c94:docs/doperpowers/ledgers/2026-12-20-mixed-rim.counts`.

| f31, 320 | Fixed → region RMS | Peak before → after | After spatial / timing RMS |
|---|---:|---:|---:|
| Five cut sites | 5.89082 → .01910 | 13.86388 → .04713 | .00457 / .02203 |
| Four uncut | .00038 → .00078 | .00067 → .00123 | .00088 / .00042 |
| Nine sites | 4.39075 → .01425 | 13.86388 → .04713 | .00346 / .01642 |

At (190,122) the independent M192 partition gave wave then ball
over .31661191, wave then two torus hits then floor over .68338809.
The ordered wave, transmitted ball and transmitted background
contributed red .066964, 1.148557 and .025820 before film.
Four rays estimated .5 sphere. R15 integrated area .31619825
gave (210,187,176), matching the rounded M192 result instead of
(224,199,181). Signed red error −.03565 combines +.00733 spatial
and −.04298 timing. The remaining peak at (191,122) is another
clock effect: fixed mass zero, R15 area .00835181 and M192
.00840170. Its same-clock error was only .000282.

The nine sites cost 104 rays and 324 shades vs 288 and 910 fixed
after shared collection. Of those, three uncut sites always
saw the background (four shades per ray) and one always saw the
sphere (two shades). Thus **cut sites alone** cost 72 rays and
212 shades vs 160 and 462. There were no retries or sphere
removals on complement rays. Include contour, certificate, hit
tests and sorting. The verification partition visited 754,013
cells with no actual reciprocal-depth reversals inside them;
only the synthetic control forced one. Spatial quadrature
sensitivity stayed under .00000022 code. None of these are
device timings.

## What would falsify broader transfer?

The partial negative (190,127) really has wave→sphere on opening
lane 0 and direct sphere on lane 3. It was refused, not corrected.
On f31–32 only, the broader proof in
`553566fba:docs/doperpowers/ledgers/2026-12-20-rim-census/GUARD-RESULT.md`
reduces the wave test to G=Z−H(X,3) at the outer row. This does
not certify the background colour. In that proof's notation,
k=dX/dY, m=dZ/dY. At Y=3 the row has −.112<H′≤0 including
narrowing, and G decreases in raster x,y. With B=U(s−rc)>1644,
B<1853, d=√60.25 and eye azimuth θ in radians,

    |G_x| ≤ (7.5s−3)d/B · (mc + .112/(s−rc)) < .0045
    −G_y ≥ (7.5s−3)7.5/B > .0177
    |G_θ| = |−mX + H′(3+kX)| < .64.

The last bound uses −.94<X<.45, m<.61, k<.378 and the sign of
H′; the continuous piecewise-linear roof retains the bound at
knots. At the existing j4 instant a margin .00447 exceeds
.64·(π/240)·8/15. Top-left below minus this margin is dry for
the shutter; bottom-right above it is wet. The remaining possible
transition band spans <(.0045+2·.00447)/.0177 < .76 pixels in
height per column, touching at most two rows per exposure. This
is an analytic bound, not a histogram or a required optimization.

A whole-population comparison must separate the 226 previously
clear cuts from 151 refused, the 14 never found and the adjacent
union of 360 pairs. Intersect the projected outer-row strips
with the actual directed sphere contour, not its hull. Check
joint moments independently of the radiometry. Compare against
uniform-only with fixed fallback on spatially partial poses:
improvements confined to full sheets do not demonstrate benefit
from splitting. Worsened matched same-clock errors or jump peaks
where exposed suffixes change would implicate conditional shading
even with correct moments. The [unsampled arrival](../2026-12-20-rim-census/ORDER.md)
is not repaired by a more precise prefix.

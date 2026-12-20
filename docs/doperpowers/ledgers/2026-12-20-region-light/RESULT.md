# One shade is a material shortcut, not a visibility property

**Do not route glossy regions on the cheap lobe test.** On a
stationary glossy top the test accepted every site, including
3,661 errors over one code at 1080. The interval was conservative
on every checked case, but for three sharp materials it admitted
at most 141 of 5,866 active top sites. Even a perfect refusal
would not suffice: fresh centre lighting per pose still loses
up to **71.98** codes on the spatial bevel at preview and
**10.50** at 1080. Spend the next work on integrating that
surface, not on another decision rule.

[Private source and design](README.md) at
`9640db7b8015b531d71a69f9a1292d37ecc1f16b`. The coordinator's
eng1 Linux C++20 run passed including all six original populations,
the old green witness, the two stock RMS checks, the identical
anchor control and interval containment. Receipt:
`f931c2b3e2e34b45a72215af15888cf5d222e6a8:docs/doperpowers/ledgers/2026-12-20-region-light.counts`.
No new times, visibility changes, native measurements or timings.
Only stock is the original authored material. All arms use the
original guard; the larger pre-depth population is not included.

## Same input, different answer

The stationary and moving .16-roughness tops share **exactly
the same anchor light, position and area observations** for this
one-shade estimator. They differ at other shutter times. At
1920 f50 (702,1027) their common result is (204.51,206.13,201.73).
Their actual R15 spatial integrals are (208.12,209.42,205.45)
and (60.03,110.53,55.99). The blue separation alone is 149.459.
No function of only those common observations can be within
74.72 codes of both. This does not apply to methods using the
normal trajectory. Across the two widths 195/328 and 5,655/9,061
reference pairs differ by more than two codes. At 320 f50
(114,174) the largest separation is 89.81.

Errors below are **RGB RMS / maximum absolute component / number
of pixel-frames over one continuous code**. The target integrates
the clipped spatial regions with the *same R15 times*, not M192.
The two populations include 83 and 3,195 sites with no appreciable
top contribution.

| width / stress | one per region | one per occupied pose |
|---|---:|---:|
| 320 stock | .02518 / .08272 / 0 | .00219 / .02583 / 0 |
| 320 satin | .02135 / .06849 / 0 | .00247 / .02408 / 0 |
| 320 parked | 1.26382 / 5.30113 / 94 | .61352 / 2.30209 / 46 |
| 320 sweep | 28.75276 / 88.63797 / 205 | .27452 / 1.12021 / 4 |
| 320 bevel | 33.65277 / 109.64230 / 183 | 14.75509 / 71.98114 / 175 |
| 1920 stock | .03467 / .10681 / 0 | .00019 / .00611 / 0 |
| 1920 satin | .02820 / .08662 / 0 | .00018 / .00510 / 0 |
| 1920 parked | 2.03564 / 9.34138 / 3,661 | .03575 / .32647 / 0 |
| 1920 sweep | 37.97203 / 145.77050 / 5,740 | .02938 / .29293 / 0 |
| 1920 bevel | 31.84939 / 117.59252 / 5,292 | 1.04066 / 10.50294 / 1,613 |

The worst per-pose bevel misses are f52 (108,172) and (638,1044);
169 and 1,295 pixels still miss by >1 **rounded byte**. For the
bevel, the two spatial rates disagree by at most .000029 and
.000704 codes. For the other cases the maximum is .000111.
These differences are sensitivity checks, not error bounds.

## Rejection is not reconstruction

| 1080 panel | cheap accepts active top | cheap accepts over 1 | proven accepts active top | interval routed shades | interval LUT knots visited |
|---|---:|---:|---:|---:|---:|
| stock | 5,866 | 0 | 5,866 | 12,300 | 46,159 |
| satin | 5,866 | 0 | 5,825 | 12,500 | 54,923 |
| parked | 5,866 | 3,661 | 102 | 48,505 | 2,872,169 |
| sweep | 0 | 0 | 14 | 49,094 | 26,033,614 |
| bevel | 349 | 76 | 141 | 48,315 | 17,622,618 |

* **Veto:** having little movement compared with lobe width
  does not bound film-code change even with fixed normal. The
  cheap test accepts all parked sites at both resolutions.
  It warns on every active sweep, but at 1080 it lets through
  76 bad bevel cases and increases the combined count from
  1,613 to 1,689 compared with per-pose centres alone.
* **Enclosure:** no accepted error over one code; at 320 the
  five active-top admission counts are 131,120,36,3,8 of 245.
  The largest admitted error is .214 or less across both sizes.
  A failure to prove is not a demonstrated error. Of 1080's
  parked sites 2,103 refusals already lay within one code.
  Over the original stock the enclosure is much more useful,
  especially at 1080. It is conditional on the stated shader,
  known normal field and support, not a native rendering guarantee.
* **Cost:** one vs all occupied pose virtual lights is 572 vs
  3,426 at preview and 12,300 vs 58,015 at 1080. The interval
  implementation also evaluated 12,828 lobe boxes and 9,061
  film intervals per 1080 material, including signed matrices
  and search across intervening contrast knots. The scan is
  an implementation cost, not a lower bound. Pre-vetoing the
  moving glint could avoid 26,032,026 of those knot visits at
  the expense of 14 admissions; for the parked case it saves
  nothing. These counts do not establish a speed advantage.
* **Actual refusal path:** the interval policy followed by
  per-pose centres still has 175 and 1,613 bevel errors over
  one. Do not report the zero violations of the admitted
  intervals as the output quality of the complete policy.

The hard bevel is a useful next control because it needs no
additional poses or occluders. Its normals depend on one world
coordinate inside the existing top polygons. Integrating across
that coordinate can attack the actual missing contribution;
a more accurate mask or a brighter centre cannot.

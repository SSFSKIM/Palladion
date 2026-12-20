# Recolour at the chosen shutter samples, not across clocks

**Keep the two full-precision response sums for exact recolour.**
The 16-bit alternative preserved which pixels changed in this test,
but not their final bytes. More accurate integration still matters:
an exact response at a missed eraser exposure is exactly zero.

Private Linux CPU joint pin `398c4a45e`, [response control](response.h)
`d5f0b331b`. Complete disjoint-key coverage **within each pair** at
`e89882c5e:docs/doperpowers/ledgers/2026-12-20-classroom/clocks.counts`,
lines 152–171 and 361–380. Pairs overlap at f59; do not sum them.
Geometry: NovaZeeke's Japanese Classroom, Mitsuba adaptation by
Benedikt Bitterli, [CC BY 3.0](https://creativecommons.org/licenses/by/3.0/);
retain the modification notice and source links at
`01fd2283d:perf/c11/library/classroom/LICENSE.txt`.

## Same-clock audit

For each visible eraser hit, separately shade dielectric white
and black, using camera position to orient the face. Subtract
the two RGB results. Their integrated difference is the diagonal
response to the base-colour edit. This check shares the shade
function and lane ownership, not the [two-sum derivation](../2026-12-20-classroom/RELIGHT.md).
Also compare both estimates against the direct coral reshade.
Across all six cases the white-minus-black and two-sum estimates
each agreed with fresh shade to within 1.71e−13 unrounded film
codes, zero rounded pixel disagreements. This does not imply native
half-buffer equality or transport beyond the authored light model.

The compact control stores the exact integer eraser numerator in
six bits (denominator 32 for U8 and Mid8, 60 for R15). The other
ten bits round πg/m to the nearest of 1,024 values over [0,1],
where m is eraser mass and g the directional gain. The response
payload falls from 16 to 2 bytes per positive exposure, excluding
the retained pre-film colour/alpha and sparse addressing. Require
the analytical half-step bound on scene radiance, not on film.
This packing does not represent arbitrary polygon areas or M192.

| Pair | Clock | Target hits (direct) | Updated pixel-frames | Bytes full → compact | Compact peak codes | Pixels differing after rounding |
|---|---|---:|---:|---:|---:|---:|
| 58→59 | U8 | 52 (51) | 17 | 272 → 34 | .00164 | 0 |
| | Mid8 | 80 (75) | 21 | 336 → 42 | .00227 | 0 |
| | R15 | 74 (71) | 20 | 320 → 40 | .00244 | 0 |
| 59→60 | U8 | 2,434 (2,269) | 232 | 3,712 → 464 | .06892 | 4 |
| | Mid8 | 2,793 (2,611) | 256 | 4,096 → 512 | .06090 | 5 |
| | R15 | 2,646 (2,480) | 252 | 4,032 → 504 | .07201 | 7 |

For 59→60 the compact RMS over updated pixel-frames is .01072,
.01096 and .01173 codes respectively. A sub-.073 code error can
cross a rounding threshold. No compact mismatch erased or created
an edit relative to the original bytes. Neither that observation nor
the first pair's zero mismatch licenses lossless use.

## Cost and scope

Per clock the two endpoints cost 60,032 or 57,920 primary shades.
As audit work add two basis and one coral shade per target hit.
A fused first render would instead retain the gain and mass, then
evaluate one update and view transform per affected pixel, not a
new GGX query. Mid8 additionally needs 7,504 or 7,240 opening
rays for picking, not shading. Other clocks reuse the opening.

Against M192, RMS of the signed jump in the displayed **edit**
on 28 / 276 matched target pairs was 2.493 / 3.490 for authored
U8, .914 / .953 for Mid8, 1.021 / 1.026 for R15 (lines 77–88,
246–257). Mid8 worsened 3 / 29 and R15 4 / 35 compared with U8.
These are integration errors using full precision, not storage
errors. A response belongs to one camera path and clock; for
example, switching U8 to Mid8 in the second pair requires 256
positive responses instead of 232. No default changed.

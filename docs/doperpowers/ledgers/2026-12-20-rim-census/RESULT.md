# Correct just over half the rim; separate exposure from layer mixing

**Rebuild the silhouette at each pose.** On the clear part of the
rim, reconstructing region colour at the same eight poses removed
almost all spatial error even where the exposed edges changed.
The remaining peak is a real arrival after the last sample.
The larger limitation on reach is the lack of a reference and a
correction for overlapping layers, not that missed arrival.
[Two distinguishing cases](ORDER.md).

Coordinator :363, serial CPU on eng2 at
`13ff03c36d7f39e48cf8c19213d97c19d7574b80`, [recipe](README.md):
**PASS**. Raw counts:
`e57717232dea398d7afde44960236fed2e06eaf7:docs/doperpowers/ledgers/2026-12-20-rim-census.counts`.
320×180, W-3d mesh only. No native or full-image claim.

## The whole denominator

| Frame | Rim | R15 cuts | Corrected | Declined cuts | Clear / blocked misses | Corrected on changed edges |
|---|---:|---:|---:|---:|---:|---:|
| 30 | 205 | 199 | 95 | 104 | 2 / 4 | 4 / 19 |
| 31 | 200 | 194 | 111 | 83 | 3 / 3 | 16 / 22 |
| 32 | 191 | 183 | 115 | 68 | 8 / 0 | 4 / 10 |
| All | 596 | 576 | 321 | 255 | 13 / 7 | 24 / 51 |

The 321 corrections represent 53.9% of the rim but only 43.0%
of the fixed-lane squared **isolated coverage** error. Refused
cuts carry 57.0%. For those 255 sites the four-lane coverage RMS
is .03156 at R15 and .02924 even at M192, while R15 area alone
has .00129 RMS. These are geometry errors before applying any
transmission, not errors in the colour seen through a blocker.

The gate observed foreign first hits at 248 of 255 declined cuts,
239 on actual R15 lanes, nine more on polygon probes. First
observed draw: wave 189, torus 55, green axis four. One other
refusal showed projected overlap alone, six were unresolved.
This is not a count of layers in front of **sphere hits**: the
complement can have its own stack. Do not treat the refused
population as a single sheet with constant attenuation.

## Quality only where the ordered scene was certified

RMS over signed RGB components after film on the 0–255 scale;
peak is the largest absolute component. Spatial compares to
integrated light at the same eight poses. Timing compares that
reference with M192. The timing and spatial vectors add, not their
norms.

| Matched population | n | Fixed → policy RMS | Fixed → policy peak | Policy spatial / timing RMS |
|---|---:|---:|---:|---:|
| Corrected | 321 | 5.3223 → .26976 | 54.0986 → 2.28265 | .00308 / .26967 |
| Clear but missed | 13 | .56202 → .56202 | 2.72769 → 2.72769 | .000073 / .56202 |
| Both above | 334 | 5.2189 → .28676 | 54.0986 → 2.72769 | .00302 / .28668 |
| Corrected turnover subset | 24 | 4.6150 → .24949 | 21.5703 → 1.16966 | .00481 / .24959 |
| f30→31 jumps | 190 | 4.9367 → .29440 | 47.1369 → 2.28262 | .00213 / .29432 |
| f31→32 jumps | 215 | 4.1681 → .31110 | 31.2317 → 2.72766 | .00363 / .31103 |
| All jumps | 405 | 4.5449 → .30338 | 47.1369 → 2.72766 | .00302 / .30330 |

Of the 321, 292 improved and 29 worsened. Misses over one rounded
code fell from 123 to five. At the largest loss, f31 (170,138),
fixed .08333 coverage fortuitously beat R15 area .08469 against
.08287 M192. Red error rose .18254 → .68697, of which .67879 was
already in the eight-pose reference. Only 30 admitted sites were
always directly lit at quadrature points; 20 mixed signs and 271
were dark but emissive. This does not establish glossy performance.

Of 731 pair attempts, 306 lacked both endpoints, 20 lacked only
the earlier one. Seven unavailable pairs had a corrected endpoint.
The 381 clear fixed-only neighbour pixel-frames outside the rim
had RGB RMS .000223; they are not part of the 334 above. Among
scored pairs 34 had both endpoints corrected, 357 one and 14
neither. The f32 peak (202,136) belongs to the last group:
R15 zero vs M192 .00183623. The largest corrected-pixel residual
at f31 (199,137) had zero fixed hits, R15 area .00090238 vs M192
.00247273. Both failures are dominated by time. Perfecting the
spatial integral at unchanged times would leave jump RMS .30330.

## What the candidate costs here

24 poses, 25,965 grid sign decisions, 72 exact facing tests,
3,952 edges, 6,620 pieces and 319,552 edge checks for uncut states.
Candidate gate: 37,808 BVH visits, 118,420 plane pairs and 10,688
triangle pairs. Accepted centroid queries visited 192,020 sphere
boxes and tested 125,308 leaf faces. They paid 2,008 sphere and
2,010 floor shades vs 10,272 fixed; no fallback. These counts
exclude the baseline, audit, neighbours and reference. High/low
quadrature differed by <.00018 code at either clock. Maximum
area and first-moment disagreements with independent front-triangle
clipping were below 2.11e−14 and 1.45e−14. No rate inference.

# Relight results for the classroom moment study

**Reuse fixed-direction light responses, not a local damage mask
for illumination.** Changing the authored source powers and spectra
changed rounded output at every tested exposure, including 4,884
without an eraser hit in the moment arm. A 90° yaw with the new
spectra broke the same cached response at 9,884 of 9,994 records.

Private CPU joint source `912f03bd3`; five complete PASS ranges in
`a2146c97a:docs/doperpowers/ledgers/2026-12-20-classroom-moments/pairs.counts`,
`illumination R15mom` and `illumination R15` rows. See
[method, inputs and attribution](ILLUMINATION.md). NovaZeeke's
Japanese Classroom via Benedikt Bitterli (CC BY 3.0); retain
`01fd2283d:perf/c11/library/classroom/LICENSE.txt`.

| Pair start | Pixel-frames | Moment hits | Multi-mesh records | Tagged H bytes | Changed with no eraser | Yaw disagreements |
|---|---:|---:|---:|---:|---:|---:|
| 58 | 1,876 | 24,655 | 153 | 5,548 | 1,853 | 1,822 |
| 59 | 1,810 | 25,805 | 520 | 14,290 | 1,536 | 1,809 |
| 65 | 1,958 | 33,064 | 430 | 12,278 | 500 | 1,949 |
| 77 | 2,062 | 36,665 | 431 | 12,406 | 515 | 2,030 |
| 89 | 2,288 | 40,464 | 525 | 14,888 | 480 | 2,274 |

Treat these as work totals across jobs, not distinct locations or
a full-frame forecast. Frame 59 occurs in two adjacent tests. The
9,994 original linear RGB and coverage records take 319,808 bytes
in doubles. The additional environment field H costs 59,410 bytes
for moments (one byte per record plus 24 for each of 2,059 mixed
ones) vs 239,856 uncompressed. Fixed uses 53,722 tagged bytes.
The explicit two-field basis costs 479,712 bytes plus coverage.
The tag stream decodes exactly for the chosen canonical H; this
is not a native memory traffic or random-access estimate.

Same-direction reconstruction and the explicit basis each matched
their own arm's full reshade with zero rounded RGB disagreements.
Across both arms the worst decoded-field residual after film was
below 2.28e−13 codes. The check used 160,653 moment vs 319,808
fixed positive-weight hits, with three extra control evaluations
per hit (unit directional, new mix, yaw). No new visibility queries
for these checks. The yaw residual peaked at 45.6751 codes on
moments; 9,885 fixed records also disagreed. These comparisons
isolate the lighting representation, not the error in quadrature,
ownership, or timing against M192.

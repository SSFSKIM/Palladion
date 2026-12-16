# Motion-selected holdouts at e6bca30b3

Benchmark-audit selected two washer crops after freeze, then ran these exact
commands on Linux x86-64 from the repository root after the standard
`bash "$d/run.sh" build` in the [study](../README.md). The four raw reports
beside this note are byte copies of that independent run.

```sh
d=docs/doperpowers/ledgers/2026-12-16-cinematic-shutter/region
bash "$d/run.sh" custom 16 256 washer 881 868 137 6
bash "$d/run.sh" custom 16 256 washer 1035 519 324 6
bash "$d/run.sh" custom 32 512 washer 881 868 137 6
bash "$d/run.sh" custom 32 512 washer 1035 519 324 6
```

**Outer rim (881,868).** At x=4.4/6 the analytic normal's view dot changes
sign between local 139 and 140. Crop centred near the projection at 139.75.
U8, M8 and E4 all missed a 69-code peak even though E4 at its *own* spatial
points scored .126 RMS vs U8's 4.707. Q1 lowered the peak to 8.51 but lost
to E16 on RGB RMS (1.309 vs 1.090), spatial (2.119 vs 1.715) and sum of work
counts (601 vs 574). Temporal RMS 1.494 vs 1.606. Refined reference changes
.0492/.0028 RMS halving space/time; .306/.021 peak.

**Inner rim at blade disappearance (1035,519).** Near x=2.2, radius 1.
Q1 had .120 RMS and 1.26 peak vs E16 .104 and 1.05, M8 .310 and 2.53.
Reference halves differed by .0044/.0068 RMS and .039/.081 peak.
No opening-ID mismatches in either crop. This checks held-out motion, not
a second implementation of shading. Both became development crops after
this result; future fits to them are not independent validation.

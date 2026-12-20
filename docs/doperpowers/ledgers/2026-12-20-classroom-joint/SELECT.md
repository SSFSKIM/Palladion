# Which visibility work survives an overlay revision?

**For an unchanged moving 3D shot, reuse at the same pixel and pose
across revisions, not at a neighbouring time.** First retain the four
opening hits, then test a compact single-owner directory alongside the
pre-film light cache. Rebuild missing visibility. Within a fresh solve,
deferring apertures removes 57.03% of local aperture evaluations here
but none of the search for candidates. Do not read this as a frame
speedup or evidence of reuse across camera changes.

## Evidence and scope

Private CPU geometry study, not a native implementation or a setting.
NovaZeeke's *Japanese Classroom*, Mitsuba adaptation by Benedikt
Bitterli (CC BY 3.0); preserve the modified conversion and licence
at `01fd2283d:perf/c11/library/classroom/` and the AgX notice.
Static opaque triangles, double geometry. Camera moves. Screen histories
Illustration 200/201 and Linearity 535/536 are each paired by ordinal
with Classroom 59/60, eight midpoint poses per frame. One address per
128 display pixels: 16,200 complete histories per pair, not a dense
1080p render. Repeated Classroom inputs are not extra independent shots.

Paths below are in `docs/doperpowers/ledgers/2026-12-20-classroom-joint/`
unless noted. Use assembled **5ee3e016c** (`DIRECT.md`, `direct.cpp`,
`directpath.h`, `polygons.h`, `sparse.h`, `rank.h`), coordinator receipt
**15fdb32cc:direct.counts**. The [polygon adapter](polygons.h) originated
at `aaf15b9c2`, deferred probe at `2330089aa`; neither pin alone contains
the coordinator's axis fix. Read only the two `directPair` through
`PASS direct` blocks. Count one `directDiscovery guardedOrAll` per
input, **not** also the independent whole pass or the smaller sector
experiment. Playback finished before opening the reference film.

The first assembly `45d78c4b2` failed 174 ownership comparisons on
535/536, despite no rounded jump errors for the conditioned estimators.
See `11343b8dd:direct-dispute.counts` and `15fdb32cc:owner-dispute.counts`:
174/259,200 mismatches even without Screen. Exact overlap can involve
distinct vertices and reversed winding. Both solvers already favoured
the lower source ordinal on identical computed depth planes. Rounding
two different fits could break that equality. **d5e340825** uses the
exact common world-axis coordinate when all three vertices share it,
independently in the local depth vector and projected reference.
Apertures and IDs remain separate; no depth epsilon was enlarged.
This is not a general solution to arbitrarily tilted coplanarity.

## Fresh discovery and the local alternative

| Per input, all 16 steps | Illustration | Linearity |
|---|---:|---:|
| Packed opaque / visible | 123,949 / 135,251 | 3,736 / 255,464 |
| BVH boxes / leaf tests | 517,864 / 1,096,731 | 610,092 / 1,404,698 |
| Triangle setups / row gates | 987,091 / 58,527,776 | 1,358,562 / 78,742,240 |
| Rank calls / nonempty spans | 22,853,125 / 555,758 | 30,845,860 / 876,368 |
| Active IDs = eager apertures = deferred depth dots | 736,575 | 1,262,369 |
| Strict proofs incl sky / sky | 111,819 / 4,458 | 211,861 / 5,894 |
| Escalated / ultimately single among them | 23,432 / 325 | 43,603 / 978 |
| Deferred apertures opened | 297,700 | 561,167 |
| Nomination comparisons / affine tests | 605,782 / 440,936 | 1,012,799 / 706,499 |
| Escalation failed full / failed dominance | 22,947 / 485 | 42,238 / 1,365 |
| Clip face pairs / polygon vertex tests | 923,384 / 6,917,689 | 1,739,624 / 13,220,888 |
| Ordered whole parts incl sky | 178,505 | 336,425 |
| Peak ranked queue / output bytes | 1,218,388 / 2,680,504 | 1,348,580 / 3,522,784 |
| Peak compact map / retained polygon bytes | 196,608 / 32,080 | 196,608 / 23,120 |
| Probe peak plane pool / local bytes | 3,189,944 / 12,288 | 3,435,184 / 24,576 |

[Ranked dispatch](RANK.md) filters by requested coordinates after the
canonical gates. Of 26,654,135 spatial spans, 25,222,009 (94.63%) were
empty at sampled addresses. The 137,270,016 gate tests and 53,698,985
rank calls remain even if local ownership were free. The geometry
output peak includes the polygon allocation; these capacity peaks
are not additive RSS. Scene retained separately: 15,096,416 B.

**Deferred is an instrumented alternative, not the path that shaded.**
After shared rank admission, cache only triangles with emitted spans.
For every active ID evaluate the reciprocal-depth plane at the local
origin. Nominate the largest minimum over the pixel, breaking ties by
smaller source ID. If it has full aperture, it also wins this ranking
among full candidates. Require strict positive slack against *every*
rival using the minimum of the affine **difference** over the square.
Otherwise open all remaining apertures in original order. Empty is sky.
Partial foreground needles and equal depths force escalation rather
than a lane-based guess. No temporal assumption enters the proof.

Across 390,715 visible steps there were zero missed proofs. On early
wins the probe checked ordered cut bits and the proof against fresh;
on escalation it checked every ordered ID, full flag, depth and wall
coefficient bit entering the existing clipper. It did not independently
shade or time the reduced list. Continue to charge the full fallback
classifier and clipping on escalation, including failed nominations.

* Against eager evaluation with the **same** cache, both pay 1,998,944
  local depth dots. Edge dots fall from 5,996,832 to 2,576,601 (three
  per opened aperture). That saves 42.78% of just depth + edge dots.
  Eager edge work is computed from actual admitted IDs, not timed.
* The cache itself charges 371,453 triangle-pose records (184 B each,
  not simultaneously resident), 1,432,126 span links, 1,485,812 crosses,
  742,906 normal/denominator dots and 3,714,530 slope dots, plus
  construction, division and memory traffic. These are on top of the
  shared rank pass. The local saving alone does not justify adding
  this cache to a different architecture.

## Retaining the actual polygons

Only nonopaque Boundary inputs request rings, independent of any
reference label. Keep each surviving convex piece during per-face
subtraction, including disconnected components and sky. Split
non-strict rings into positive triangles as needed. A single final
owner gets the canonical square, but that does not confer a proof.
No extra visibility traversal. Whole moments remain in original order.

| Adapter and signed integral | Illustration | Linearity |
|---|---:|---:|
| Visible Boundary / strict proof | 3,519 / 2,940 | 1,895 / 1,537 |
| Final single / multiple | 2,955 / 564 | 1,539 / 356 |
| Turn tests / rings retriangulated | 14,423 / 8 | 9,872 / 9 |
| Pieces / vertices emitted | 4,766 / 18,956 | 2,780 / 11,042 |
| Guarded pieces / vertices integrated | 1,826 / 7,196 | 1,243 / 4,894 |
| Guarded / all fan-piece pairs incl retries | 6,708 / 14,961 | 4,213 / 8,107 |
| Wide pairs in either path | 1,569 | 1,089 |

Both estimators pay for all these exports. Guarded uses the whole
centroid on proved squares, so it is an approximation even when the
owner is certain. It skips square integrations, not the difficult
intersections. No proof covered a mixed reference Boundary. Export
audit only: 14,906 fan checks, mass and first L1 each below 2.3e−16.
The independent reference after the fix had zero mismatches; peak
whole L1 below 2.1e−11 and normalized Boundary L1 below 8.8e−12.
Across 32,400 address transitions the whole estimator differed on
43 rounded base jumps; guarded and all differed on zero, with
continuous peak errors 0.002475 and 0.000042 display codes respectively.
This is same-clock quadrature evidence, not bit equality or a shutter
quality comparison. Do not narrow rings silently: the separate sector
witness at 60.0625 doubled transmitted mass when a mask collapsed after float32 narrowing.

## Exact reuse proposal for a Screen-only revision (not measured)

Illustration donor only. Require unchanged world, source order, camera,
sample positions, aperture/clip/depth rules, arithmetic and pose index.
Keep the old input identity, including exact ordered transmission data;
neither equal packed colour nor equal opening hits proves the same
transmission. Never read an opaque donor's absent visibility on reveal.

1. **Opening picks.** Retain 32,400 frame-sites × four independent
   3D hits × 16 B = 2,073,600 B (1,555,200 B split ID32/depth64).
   Recompose stock labels and final picks separately. The two opens
   matched all 129,600 BVH IDs and depth bits. The contiguous span search
   in `../2026-12-20-classroom-time/picks.h` is a poor fit for these
   dispersed addresses: 4,435,704,874 sign dots and 710,364,728 lane
   tests vs 70,937,720 boxes and 16,771,795 triangle tests in the BVH
   control. Prefer that control for sparse misses. Do not charge both.
2. **With pre-film light reuse**, keep a 32-bit word per address-pose
   (1,036,800 B) tagging absent, strict owner incl sky, late single,
   mixed without rings, or an offset. Reuse the same pose's exact light
   for Constant→Constant or identical Boundary input. Guarded alone
   can also keep whole light across a transmission change on a strict
   proof (16,907 B if one bit per visible donor step).
   For All on a changed Boundary, a known single supplies the canonical
   square but needs its transmitted centroid recomputed; other cases
   need exact ordered rings or fresh discovery. A proof alone licenses
   unit whole moments. A late single does not: retain its original
   mass and centroid for whole shading or refill.
3. **Small optional supplement.** For the 579 visible Boundary steps
   without proof, store two u32 counts per record, up to 1,826 ordered
   whole parts at 32 B, 1,826 piece headers (ID and count, 8 B) and
   7,196 XY64 pairs at 16 B: at most **192,808 B** beyond the directory.
   Each positive owner has at least one exported piece, so the part
   bound is conservative. This covers changed Boundary→Boundary and
   Boundary→Constant, including 15 late singles. Constant→Boundary on
   a mixed owner, or any new reveal, still needs fresh geometry.
4. **Without light reuse**, retaining all unresolved whole lists costs
   23,432 u32 counts and (178,505 − 111,819) × 32 B for ordered parts;
   with the directory **3,264,480 B**. This is an alternative, not an
   extra charge on top of the same lists. Whole moments cannot recover
   a changed transmission cut. Rebuild revised runs in order in all cases.

These are payload budgets, not allocation measurements; add keys, stock,
light, output, workspace and misses. Neither donor coverage nor savings
on an actual edit follow from cold proof rates. Judge reuse by charging
cold capture, the change search, donor reads and sparse refills against
independent fresh output including opening picks and rounded and
unrounded colour. For camera motion between distinct poses, test reuse
of conservative candidate sets with a new local visibility solve; the
single-owner directory is not itself such a certificate.

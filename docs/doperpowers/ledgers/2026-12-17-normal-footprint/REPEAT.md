# Should the texture cache hold radiance instead of normals?

**REPEAT1** [source](repeat.h) at `f752ef4b6`, modes `build repeat`
then `repeat`. After the [varied texture failure](README.md), try
a different order: keep the actual 4,096 slope texels. Shade each
one, then build a table of *those responses*, not slope moments or
approximate directions. Moving illumination now invalidates the table.
Is there enough exact sharing to pay for that update?

## Fixture

Use the same varied map, GGX roughness .35, .18 neutral dielectric,
constant environment and single directional lamp, double diagnostic
radiance and AgX. As before, the explicit filter box covers a
piecewise-constant normal map. Each query has a constant view
direction over its own footprint. The supplied visible windows are
the starting point for every arm; no coverage, culling, transparency
or raster savings. 48 fresh lighting poses with moving UV offsets
and a moving lamp. No shutter integration or history accumulation.
This is a synthetic material study, not timing or package evidence.

Eight repeats of an 8×8 patch, each site 7.3×7.3 texels with a
fractional translation per patch. In the dense case all 512 windows
per pose are used. The sparse control has just one per repeat. The
orthographic case shares V across the chart. The perspective stress
uses a horizontal fan of directions normalize((sin(.94), y, cos(.94)))
with y spanning (−.36,.36) across 64 columns, common within each
column and distinct across columns. This isolates angular variation,
not a full projection or change of filter support. Reference and
controls see those same footprints. The lamp is set from a rotating
half-vector about the central view, never from measured errors.

## Controls

- **Direct:** sum each texel by exact area, use each query's view and
  the current light. Also compare eight fresh Hammersley points.
- **Union:** while traversing exactly those overlaps, check a stamp
  for each (view, texel) and evaluate GGX at most once. Input is
  already in column order. Recycle the stamp and value arrays by
  changing a version at a new light or new view. Charge all lookups,
  all first touches and the same area-weighted gather as direct.
  Check exact RGB against direct *before* the view. The counter uses
  the fresh value for a first touch, no separate second shader cost.
- **Single:** one 65×65 float32 integral image per lighting pose. For
  this grey material the lamp response is its RGB energy times a
  scalar. Verify the decomposition per texel. Exclude constant
  ambient, accumulate scalar response in double and store each
  prefix once. A rectangle uses four bilinear corner queries, up
  to 16 scalar reads before caching. Restore RGB and ambient, then
  apply the film. `precision` checks this path against direct area
  at the central view even when the actual fan differs. `gain2`
  checks that doubling lamp energy at unchanged direction can use
  the same response in this model. `stale` deliberately uses the
  preceding direction with current windows and central view.
- **Interpolated:** five such tables for y = −.36, −.18, 0, .18, .36.
  Linearly interpolate current-light integrated responses in y, **not**
  view-transformed codes. This is an approximation. Count five full
  bakes per pose, including the centre (the verifier also builds
  separate controls). It needs 84,500 bytes of resident prefixes and
  up to 32 scalar reads per site. One table needs 16,900 bytes. The
  source chart loader also constructs FOOT1 summaries; those are
  unused by all these arms and not required or priced here.

For each table update, beyond 4,096 evaluations there are 4,096
prefix writes and two running sums (row, then column) per texel,
and ordering before consumers. A parallel build is not a free
substitution for this serial accumulation order. Direct needs no such
storage. The union probe uses 4,096 int stamps and 4,096 three-double
values; a scalar layout would reduce this but change the arithmetic
of the exact check. No traffic coalescing or parallel scheduling claim.

## Results and decision

[Raw results](repeat.txt). Entries are tested shading pairs before
the positive-cosine guard, over all 48 poses. Rejection counts and
the time-adjacent signed error are separate in the log. Fewer pairs
are not a measured rendering speedup.

| input | queries | direct | exact union | full table(s) | display peak vs direct |
|---|---:|---:|---:|---:|---:|
| dense, shared view | 24,576 | 1,692,965 | 184,350 | 196,608 | .00029 |
| sparse, shared view | 384 | 26,428 | 25,994 | 196,608 | .00014 |
| dense, varying view | 24,576 | 1,692,965 | 1,514,715 | 196,608 / 983,040 | 81.02 / 18.08 |
| sparse, varying view | 384 | 26,428 | 26,428 | 196,608 / 983,040 | 66.48 / 10.74 |

**Start with the exact union as the warm control.** It has the fewest
shading pairs for the dense shared view, but still needs 1,692,965
stamp probes and area contributions. One full prefix costs slightly
more shading yet needs at most 393,216 corner-sample reads, plus
updates. Eight direct points would match its number of shading pairs
but peak at 108 codes and have adjacent error RMS 19.96 vs .00005.
The full prefix's 24,576 central-view outputs agree in RGB8 here, not
by construction: double the light energy and **two** pixels disagree
despite peak error below .0003. Leaving last pose's direction in place
peaks at 15.21 codes and misses by >1 on 16,893 of 24,064 queries.
A real exact integration would have to address rounding and explicit
invalidation, not treat the table as a substitute for old keys.

**Reject universal pre-shading.** In sparse use the single full update
already costs over seven times direct in shading pairs. In the fan the
five tables still miss by >1 on 9,034 of 24,576 dense queries. They
also cost five builds, double the corner reads and storage equal to
the original moment cap. The precision control remains accurate at
the central view, so this is angular loss, not a float table artifact.
Multicolour lights, varying materials, curved geometry, occluders and
an authored workload distribution are untested here. Profile actual
repetition and shared directions before considering a native path.

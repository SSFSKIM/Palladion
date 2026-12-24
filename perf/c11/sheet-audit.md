# Did the review sheet show the edit?

**Three of 21 revisions produce identical samples across all 12
cells.** The full-size frames at those positions were already identical.
Larger thumbnails would not fix these misses. Time a complete default
sheet as an overview, not as a first look at the requested change.

## Same-length edits, one sheet per version

[Record](sheet-audit.json.gz) at `b7f5f08d5`, Linux release. One
ordinary edit for each development math and illustration timeline:
30,675 positions, 17 origin labels. The record has nine timelines,
the [native cuts](library/native-cuts.md), under the names that end in
`_native`. No A1, AMC 10, 3D or mixed content. The
edits were chosen as probes, not sampled from production frequencies.

Use the [CLI's 12 cells](../../cpp/daemon/cli/src/palladion.cpp#L336),
including both ends. Compare two schedules at the same cell budget:

- **Uniform:** the [daemon's spread](../../cpp/daemon/jobs/src/jobs.cpp#L364),
  nearest integer to k × (length − 1) / 11, k from 0 to 11.
- **Targeted:** leave the sheet unchanged if it includes a position
  with a different one-step key. Otherwise substitute the lower median
  of all changed-key positions for the nearest interior cell, breaking
  ties earlier. Use the new positions for **both** versions. This is
  a proposed benchmark control, not a daemon feature. Selection uses
  keys, not raster results, and requires both complete key sequences.

| Edit missed by uniform | Changed positions | Replace → inspect | Different RGB pixels, 1080p → cell | Peak cell difference |
|---|---:|---:|---:|---:|
| Local linearity: final highlight padding | 57 | 2175 → 2339 | 4,854 → 374 | 223 |
| Tangent: emphasis scale | 47 | 1963 → 1901 | 436 → 43 | 220 |
| Squeeze: reaction halo lifetime | 215 in nine runs | 1054 → 1021 | 3,641 → 374 | 124 |

This changes three cells out of 252 and gives every pair at least
one different thumbnail here. It neither shows all nine halo events
nor guarantees a visible difference in general. A changed key can
even give the same pixels (Standing Wave frame 0). Record the actual
previewed position and check the relevant object before counting a
consumer result as useful. Charge selection and any extra reads or
renders to a live comparison. Do not compare a targeted revision
sheet to a stored uniform original without realigning the cells.

## What downsampling costs

Build and verify both packages. For the union of the two schedules
(255 position pairs), including matching keys, export the display
list at 1920×1080, one step. Render CPU Hybrid64 over the list's own
background, round to RGB8, then [average the stored codes](../../cpp/daemon/jobs/src/jobs.cpp#L623)
in 4×4 boxes with half-up rounding. The cells are 480×270. The record
keeps, for both grids, [number of differing pixels, peak absolute
channel difference, number with any channel differing by ≥16 codes].

Of the 252 uniform positions, 120 change key and 119 change RGB bytes.
All 119 still differ after reduction, but only 118 have a cell pixel
differing by ≥16. At Four Shapes frame 1007 the peak falls from 54 to
15 and only four thumbnail pixels differ. These are code distances,
not perception thresholds, GPU bytes, a test of PNG delivery or latency.

## Real chapter repairs: different is not necessarily new

Independently spread 12 samples over each cut of the [12 repair pairs](panel/ripple.md).
Use exact full decoded YUV picture identities, **before** any resizing.
A different cell compares corresponding sheet slots, potentially at
different positions; a novel picture is absent anywhere in the earlier
movie. The latter includes compression changes and ignores timing changes
to existing poses. Neither detects a missing passage by itself.

| Selection | Different slots | Revised slots with novel pictures | Novel positions in whole revisions |
|---|---:|---:|---:|
| Primary five | 13 / 60 | 6 / 60 | 12,057 |
| Seven enriched for shifts | 63 / 84 | 12 / 84 | 23,015 |

Two primary pairs have identical sample sequences despite 1,413 and
180 novel positions (Waves and Symmetric). In Accumulation, **nine
slots differ and none shows a novel picture**, despite 1,871 novel
positions. The cut grew by ten frames. Don't interpret a different
sheet as evidence that a replacement passage was reviewed, or a
matching sheet as evidence that a revision did nothing.

## Replay

```sh
tools/env python3 -B -m perf.c11.sheet_audit
# Re-record the shot pairs at the measurement pin; writes a new file only:
tools/env cmake --build --preset release --target palladion palladiond pld-ir pld-overlay-pdl pld-tier0
tools/env python3 -B -m perf.c11.sheet_audit --build "$NEW_RECORD.gz"
```

Recorded again on schema 36 (`f2201aac0`, 2026-12-22): every changed
position, sample and count is the same. Only package and key digests
differ, so the archive stands. A replay refuses an altered archive.

The repair comparison replays the same committed tape in both commands.
The live panel follows the development catalog, so keep later additions
separate from this sample.

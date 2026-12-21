# Screen work before 3D work

**Separate visibility, paint changes and picking.** On the two
[paired Classroom edits](SCATTER.md), skipping all eight geometry
and film visits for covered exposures worked well in the contiguous
window. The scattered population still spends most of its visible
work on unchanged paint over moving 3D. A held tuple can skip a
decode; it cannot skip a light sample.

Use the original stock arithmetic throughout. The [CPU driver](scatter.cpp)
does not see either fresh reference until both edits have been
published. At each seal, a separate in-memory recipient has the two
RGB8 values and tagged pick at *every* endpoint, not merely an
unread linear picture. Check that recipient against a snapshot,
then check every snapshot against fresh reconstruction, including
the two triples of unrounded continuous codes and both linear triples.

## Route by the current source, not the damage rectangle

In the [packed input](scatter-source.h), keep a 16-bit visibility
mask alongside the raw transitions. The 16-byte directory entry
does not grow: the fixture bounds permit 14-bit slots and 26-bit
page addresses. Force a run start at each opening, even when the
raw words carry across. Neither mask is the damage mask.

* For an [all-opaque endpoint](opaque-film.h), visit only raw starts.
  Preserve the stock comparison of all four tap words and the
  ordering of weighted additions. A signed-zero-only change may
  merge. A NaN tap is unequal to itself even on a held record.
  Cache nonlinear sRGB decodes per channel by exact input bits.
* Otherwise [advance the film](scatter-film.h) in pose order,
  reading paint on raw starts. Give [geometry](polygons.h) only
  the visible subsequence and map results back before the next
  pose. A Boundary still uses that pose's ordered fan. The
  compact route checks visibility against the decoded alpha and
  validates every ordered ranked event against the old walker.
* Compute [opening tags](opaque-pick.h) before replacing the
  picture. Even an opaque exposure may require a lane-zero 3D
  query if Screen supplies no tag. Bound each batch to 512 requests
  in original order. Check each issued ID and depth against scalar
  traversal.

## What changed

Totals across the three publications. The comparison is the
[earlier staged replay](scatter.counts) on identical packets, not
a dense frame. The [adaptive routing](scatter-adaptive.counts) and
new run have identical row, view-transform and shading counts.

| Named work | Dispersed | Window |
|---|---:|---:|
| Entirely opaque / delivered endpoints | 17,246 / 34,958 | 65,279 / 78,422 |
| Source paint reads | 279,664 → 50,087 | 627,376 → 143,034 |
| Raw paint payload read, B | 1,305,878 → 298,104 | 5,013,666 → 1,205,262 |
| Routing + raw rank mask reads, B, new | 247,858 | 616,688 |
| Film slot visits, logical B | 3,146,220 → 2,991,610 | 7,057,980 → 2,112,830 |
| Opaque channel powers avoided / requested | 53,880 / 85,824 | 274,191 / 358,527 |
| Visible poses, unchanged | 139,753 | 92,996 |
| GGX evaluations, unchanged | 139,456 | 94,453 |
| Opening boxes | 1,884,582 → 1,864,529 | 781,496 → 730,354 |
| Opening sign dots | 1,078,822 → 928,680 | 524,462 → 470,692 |
| Opening triangle tests | 280,806 → 289,195 | 31,576 → 31,620 |

Do not sum those rows. Fewer boxes did not mean fewer triangle
tests. Count a mixed film slot again for each light submission,
including sky skips. The savings in dispersed slot traffic are
small. The 4,096 B opaque decode table adds key and value reads
and replacement writes. The picker, renderer and viewer each scan
activity. Reconstructing coordinates for visible poses raises
pixel lookups from 34,958 to 156,893 dispersed, 78,422 to 103,160
in the window. These are logical counts, not wall time or measured
memory bandwidth.

| Capacity in bytes | Dispersed cold | Window cold | Window last edit |
|---|---:|---:|---:|
| Driver before → after | 2,476,416 → 260,694 | 2,207,616 → 184,592 | 1,513,176 → 92,738 |
| Larger exposure film before → after | 836,888 → 397,992 | 1,167,896 → 248,088 | 849,196 → 89,478 |

Driver: previous vector payloads vs the larger of preparation
(including requests and returned hits) and held openings plus
mixed arrays. Excludes picker internals, geometry, film, picture,
source, verification and recipient. Film includes the new opaque
cache alongside the larger mixed exposure. Neither is process peak.

## Pay for display when the viewer reads

In the [picture](scatter-picture.h), keep linear RGB exactly. Cache
the rounded RGB8 triple at first display of a live palette handle.
Invalidate it on assignment, including after reuse. Changing a tag
cannot change a colour. The viewer receives every replayed endpoint;
no oracle, colour comparison or inferred pick selects the update.

* Dispersed: 17,823 RGB transfers for 34,960 lookups including both
  differing materials. Display storage 52,800 B. Final picture
  687,104 B vs 634,264 B before.
* Window: 29,202 transfers for 78,422 lookups. Display storage
  44,000 B at the last seal. Final picture 598,928 B vs 562,056 B
  before. Changed write order also increased cumulative palette
  probes from 173,149 to 201,253.
* Each recipient held 518,424 B. The edits changed picks **without
  changing either rounded colour** at 93 dispersed and 379 window
  endpoints. The opposite also occurred: 411 and 7,845 colour-only
  changes. This is an in-memory update, not a compression result.

Count the earlier final encodes once (34,960 / 78,422); do not
claim the extra verification encodes as savings. This cache is for
a display client, not a reason to grow an unread linear surface.
Full audit snapshots encoded 97,206 / 97,200 triples separately.

## Reproduce

[Receipt](opaque.counts), `8235b80e5`. Use [the same staging,
compiler flags and two runs](SCATTER.md#reproduction-and-limits)
with this pin's scatter.cpp. Preserve NovaZeeke's Japanese Classroom
conversion via Benedikt Bitterli (CC BY 3.0), its licence and the AgX
notice. Both manifests passed verification in their own export
directories (directory identity is part of the manifest). All
ten packet hashes match the original playback. The 194,400 recipient results, 194,400 continuous endpoints
and 1,555,200 source records matched. Negative controls in the
receipt were isolated film or picture tests before their fixes.
No changes to the production resolve or native candidates.

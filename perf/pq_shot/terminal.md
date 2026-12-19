# Select the terminal blur cut, not the whole reverse traversal

**Yes for the private R256 pull consumer, not from layer bounds
alone.** The existing *full-coverage runs* for two paths can supply
the missing proof. Use them only to suppress final vertical blur
dots and their output spans, leaving **all** source coverage,
horizontal dots, other filters and root paint order intact. No
special circle test, second producer pass, alpha image scan or
history. This is one source-only integration fixture, not a new
renderer or a measured run of the selector.

## Why this cut

The archived [f51 counters](reverse.txt) separate the incremental
benefit from three very different changes. The strong control already
skips zero and constant footprints and shares blue and alpha. Both
arms charge even the two precomputed constant dots.

| Change | Tap-channel terms saved |
|---|---:|
| Suppress hidden atmosphere V destinations | 115,004,619 − 66,517,173 = **48,487,446** |
| Also remove their exclusive H inputs | 42,720,171 − 39,187,188 = 3,532,983 |
| Remove 29 whole stars with halo checks | 68,438 |

The first accounts for **93.09%** of the [combined saving](demand.md#cpu-check).
In the tested reverse pass every retained V had the exact original H
inputs. Restoring *all* H therefore changes neither that V count nor
its values. On exactly the tested interior, V only would cost
109,237,344 atmosphere terms and 819,545,980 total vs 868,033,426
for strong fresh (5.59% fewer across 50 filters), not a speed estimate.
This drops at least 3,397,712 logical bytes of returned float4 payload
on that shot, **not** necessarily any vector capacity. It does not
shrink source work, common scratch or output extent. It removes the
mechanism behind the 109,767 wrong rounded pixels when an earlier
trial cut source without carrying its halo.

## What metadata exists, and when

* In [support.cpp](support.cpp) the private consumer already owns the
  isolated layer tree, transformed path bounds and paint evaluators.
  Execute::run resolves layers by descending preorder index, then paints
  root items in their original order. Thus a later sibling's child draw
  and clip masks have already passed through Execute::runs by the time
  the preceding blur needs its destination list. The masks are normally
  ephemeral, **not** present in the finished Image::plane. The selector
  observes them as they pass. If the interface exposes only completed
  span boxes, the answer is **no** without an additional witness. Two
  paths with the same bounds, paint and outer contour can differ by an
  interior hole. Even a list of nonempty pixel spans cannot distinguish
  a single missing coverage lane from full coverage.
* Scan the 52 ordered root items (50 filters and two direct draws),
  at most 51 adjacent pairs. Prefer a blur immediately preceding a
  shadow on the same placement group. The [archived census](boundaries.md)
  has 49 distinct filtered groups and identifies the sole repeated pair.
  The generator at `5197ba019:spikes/s1/workloads/src/illus.rs:150–201`
  puts that pair adjacent. This yields just **one candidate, not 50
  opacity scans**. Co-motion predicts overlap, not overwrite. The sun
  disc is a direct draw, the aquarium has extra siblings and no matching
  preceding blur, and other groups need no analysis under this policy.
* Demand a private single-use blur with no other reader. Require unit
  layers and no outer clips, the shadow containing just one unfiltered
  clipped child with a full-opacity first paint and only source-over
  draws. This last check inspects up to 4,410 item tags. For a radial
  paint require opaque stops, pad, unit opacity and a zero-radius
  interior focus with margin: here 90²+110² ≤ 0.75 × 265². This avoids
  a missing-root transparent return in PaintEv::at. The pinned paint,
  gradient and valid nonnegative alpha assumptions are those of the
  [overwrite proof](demand.md); a group opacity or matching colour alone
  is insufficient. Recompute upon any edit; never reuse by group ID.
* During the existing child paint and subsequent clip, retain the
  interval of **all 256 bits set** containing the column at the
  floor of the blur bounds' midpoint. Intersect those two intervals
  per row; absent or partial means no cut. Never fill a hole by taking
  the hull of two runs. Every such covered lane starts opaque, subsequent
  valid paints preserve alpha one, and the clip multiplies by exactly
  one. The resolved child is therefore opaque there. The shadow is
  *under* it, and the parent sees a full-mask source with unit alpha.
  Its own shadow still needs the complete input. Only the earlier
  blur's returned V interval can disappear. Subtract it before V dots,
  including from the spans the root reads.
* The consumer pays two int32 endpoint pairs per row (17,280 B at
  1080p), up to one extra split per output row, and row and span
  checks. The fixture compares two IDs per active runs call (the f51
  59,168,000 sample-row rays / 256 = 231,125 calls), tests an observe
  flag at range emission, and calls the observer for runs of just the
  two selected paths. For these convex paths at most 512 sample
  endpoints per row per path, hence ≤511 callbacks per path-row,
  ≤545,748 for both over a conservative 534 clip rows. At most one
  interval per path-row can pass the anchor test. No extra sample
  queries. The archived 809,069 transposition visits and 2,738
  atmosphere mask runs still apply. A failure to find an interval
  loses these checks; it cannot lose a pixel.

## Why the measured interior is contained

This argument prices the selector; the implementation does **not**
recognize a disk. At f51 the anchor is 420. Every row of the tested
radius-260 disk about (420,340) crosses that column. It is inside
both full masks by the original geometry and arithmetic proof.
Each sampled row of each convex flattened path is a single interval,
so the intersection over samples is one interval too. The watcher
cannot miss a point of that disk. Hence the V-only saving above is
a **lower bound on avoided terms for this selector** in that model,
not an observed selector output. Count work on mixed windows, not
just area: 106,577 of the 212,357 certified V sites in the measured
cut were already constant; the other 105,780 account for the saved
dots. A tiny interior wholly inside a constant plateau can avoid
output writes but **zero** mixed dot terms.

There is also a shot-wide bound without assuming repeated pixels.
At each stored pose take the floored centre as integer origin.
From the generator, scale is 1 to 1.0035 and centre y is at least
345 − 4 − 355 × .0035 > 339. The floored x is at least 419.
The two concentric cubic paths' cardinal endpoints survive flattening;
the x midpoint of the transformed blur bounds is its centre. Allowing
the unit-cell diagonal and the same .01 slack as the original proof,
the 260 reset, 284 full source and 292 outer radius tests still hold
at every phase. The vertical reach down to relative y=−338 stays
on canvas. Thus the [mixed V lower sum](demand.md#price-against-sparsity-and-constant-skipping)
of 15,196,458 per lane translates with the integer origin. Over 60
poses that is **at least 2,735,362,440** three-lane terms vs the
same strong full-grid policy. This is geometry and accounting, not
a new 60-pose raster, exact pose counts or a percentage of the older
rectangle baseline. It is not a guarantee for an adaptive kernel.

## Integration boundary and verification

[terminal.cpp](terminal.cpp) is the standalone fixture. Its
selectPairs and Reset do not name a globe, radius, frame or group
number. The **test harness**, unlike the selector, is specific to
W-illus f51 and the existing single-solid three-lane circle control
in [reverse.cpp](reverse.cpp); unsupported shapes need their ordinary
filter, not this specialized comparator. The ordinary support probe
does not compile in the observer. The fixture checks the original
root hash, identical source/H work and sample-row count, exact
opacity on every certified site, the V ceiling, equality of all root
float words, half-opacity invalidation and an intentionally stale
negative. The control and audits are not selector inputs. It uses
the [same pinned inputs and compiler settings](demand.md#cpu-check)
as reverse.cpp, substituting terminal.cpp as the sole translation
unit. **Not built or run** in this source-only follow-up; exact
callback counts, realized extra coverage and parity of the wiring
remain unverified. No new guest or timing request.

Keep this off forward [push](push.md). There the needed foreground
metadata arrives too late; a lookahead holds another layer packet
and changes scheduling. The measured largest child was 13,042,544 B,
not the size of this particular foreground. Do not trade that lifetime
for a predicted win without a separate comparison. Likewise the old
S1 prototype orders targets by depth then increasing index
(`5197ba019:spikes/s1/proto/src/strips.cpp:1004–1019`), uses byte stores
and may decimate. And main `60a36a37b:cpp/ir/schema/snapshot.fbs:171–224`
has solid overlay draws, not these 50 filter boundaries. The ordered
draw proof at `d4507e353` correctly keeps hidden classification edges;
nothing here permits dropping them. The applicable boundary is the
private isolated-image consumer, not pre-strip culling or generic Y5.

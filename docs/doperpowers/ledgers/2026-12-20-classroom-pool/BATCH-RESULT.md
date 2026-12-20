# Row-span replay and the cost still paid at opening

[Method](BATCH.md), coordinator study `f9450f8e8`, full CPU receipt
`49fadbc45:docs/doperpowers/ledgers/2026-12-20-classroom-pool/pairs.counts`.
NovaZeeke’s Japanese Classroom, Mitsuba adaptation by Benedikt
Bitterli (CC BY 3.0); retain the full notice at
`01fd2283d:perf/c11/library/classroom/LICENSE.txt`.
All totals count **pair workloads** (58, 59, 65, 77, 89), so f59 is
deliberately present twice. These are not independent frames.

## What changed

All 125,376 ordered parts of 69,958 pixel-poses agreed bitwise with
the per-pixel BVH solver, including the masses, centres and hidden
flags of parts the old budget would have declined. Neither solver
refused geometry. The independent projected target-mass check peaked
at 7.37e−14 or less.

* Instead of 50,647,724 node visits, 70 traversals visited 57,684
  nodes. Instead of 16,156,783 leaf triangle tests, the candidate
  paid 32,633 broad setups, 791,739 triangle-row attempts and
  1,816,257 half-plane tests. Its 88,109 spans covered 846,704
  pixel positions including holes; 836,336 expiry checks and 728,548
  local triangle tests yielded the same 671,169 admitted apertures.
* The change does not remove the 2,299,226 face-pair comparisons.
  Splits fell from 1,318,748 to 1,227,366; sorting comparisons
  increased from 2,405,014 to 2,464,939 with the new input order.
  Peak row queue 37,664 bytes, peak active 39 IDs, peak one-pose
  output 135,176 bytes, already included in the shutter lists.
  These are partial payloads, not process memory or GPU timings.
* The 39,976 opening rays still visited 19,324,306 BVH nodes and
  tested 4,337,415 triangles. There were no fallback rays. Thus the
  drop in **discovery** visits is not a rendering speed ratio.

## Is a hidden centroid an ownership discrepancy?

Before any budget rule, 270 local and 2,142 nearest-ray checks
labelled their part hidden. Both flagged 235; **all 1,942 disagreements
together had mass 3.870e−11** before shutter weights. The largest
was 1.118e−13 at time 60.8, (975,516), faces 69193 and 40228.
That bounds disagreement mass for any accepted subset, including
the earlier 1,632 mismatches. It does not justify replacing a
face by the centroid's nearest hit: even the agreed hidden cases
carry about 1.7023 summed pixel-pose mass. Nor does it justify
dropping small faces for picking, which is a point query.

## What opening colour can change

On the same 2,852 target transitions, pooled displayed edit jump SSE
was 744.914: spatial 505.788, timing 189.247 and a **positive**
49.879 cross term. The opening-only substitution contributed
505.788 SSE in isolation; the later centroid term was 3.57e−12.
There is an important split. For starts 58 and 59 together,
timing SSE was 127.590 against 26.658 opening; over the three
later pairs, 61.657 against 479.130. Retain these groups separately
when testing area colour at opening. The all-area timing component
(RMS .14872 pooled) is a comparator, **not** a lower bound: errors
may cancel and reallocating the 32 shades can change other terms.

Use the original ordered ID/depth queries independently from colour.
A future shared-discovery comparison must include faces rejected by
positive-area clipping (edge ties and slivers) and match the original
depth arithmetic; the ordered moment replay alone proves neither.

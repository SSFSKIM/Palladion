# Stable mesh instances across shutter views

Private CPU [work and output model](runs.cpp), 021e6b72a.
`bash docs/doperpowers/ledgers/2026-12-17-instance-runs/run.sh`
from the assigned checkout. Not C11, an engine build, a device test
or an indirect indexed API proposal.

## Result: batch the current visible sequence, not the shutter union

[Observed](observed.txt): every planned sequence matched its ordered
reference. Both rasterized alternatives matched the unculled sample
records throughout, including orientation, opaque IDs, transparent
depth ties and coverage after masking. Opening picks and hybrid
final diagnostic RGB8 also matched. All figures below span eight
poses. One host draw per admitted instance is the first column.

| case / width | host | direct | stride | hybrid | flags | union | noCull |
|---|---:|---:|---:|---:|---:|---:|---:|
| all visible 0 / 320 | 4,128 | 2,200 | 1,296 | 272 | 96 | 272 | 272 |
| grouped 1 / 320 | 9,932 | 5,384 | 3,455 | 872 | 262 | 912 | 1,008 |
| shuffled 2 / 320 | 9,932 | 8,374 | 7,322 | 6,794 | 4,988 | 9,336 | 11,312 |
| alternating 3 / 320 | 9,932 | 9,932 | 9,686 | 9,669 | 9,669 | 13,040 | 16,416 |
| on-screen occlusion 4 / 320 | 8,864 | 4,883 | 3,130 | 762 | 288 | 1,008 | 1,008 |
| grouped 1 / 960 | 9,724 | 5,276 | 3,393 | 868 | 260 | 912 | 1,008 |

The no-cull control already amortizes planning for the stable case.
On the moving 320 grouped case the union saves planning (1,767
visits vs 10,796) but issues more calls and 67,592 vs 50,054
triangles. Per-pose hybrid writes 17,066 B of ordinal tables, needs
2,192 B at peak for one pose and adds 131,856 logical map reads
under vertex pull. Per-record sidedness raises those reads to
149,082 in exchange for fewer calls. Grouping the **same** survivors
after shuffling becomes much less useful. The alternating case saves
only 263 calls with hybrid against 19,593 planning visits. Do not
pay table setup unconditionally.

| case / width | flat tests | grouped fresh | swept | covered rejects | lost with opening only / endpoints |
|---|---:|---:|---:|---:|---:|
| 0 / 320 | 4,128 | 520 | 65 | 0 | 0 / 0 |
| 1 / 320 | 16,416 | 10,744 | 13,833 | 2,136 | 1,402 / 488 |
| 2 / 320 | 16,416 | 18,440 | 14,137 | 2,136 | 1,403 / 487 |
| 3 / 320 | 16,416 | 10,744 | 13,833 | 2,136 | 1,408 / 489 |
| 4 / 320 | 16,416 | 7,376 | 18,689 | 7,552 | 3,376 / 1,713 |
| 1 / 960 | 16,416 | 10,264 | 13,649 | 2,205 | 1,454 / 505 |

On-screen occlusion isolates the decision: no frustum rejects and
every union instance retained, yet fresh grouping removes 7,552
covered pairs. It submits 44,330 triangles instead of 81,976.
The moving panel's swept intersection is too weak. Prefer fresh
group tests there. Shuffling hurts group locality; the flat host
then beats per-pose grouping. The expected call reduction depends
on *author order*, not the number of distinct mesh resources.

At 960, grouping opaque commands by mesh regardless of order changes
1,891 opening picks; dropping mirror information changes 31,905
sample-zero records. 95,887 of 96,914 mesh picks change entity on
renumbering. A one-entry-short table on each pose would require
3,393 fallback stride calls plus the discarded hybrid preparation.
Keep current global draw and entity identities. Test the simple
stride form against hybrid natively **before** adopting the extra
binding; the costs above are not throughput ratios.

## What changes in the command

Reference: `d0e03ca34:cpp/render/view3d/src/{prepare,view}.cpp`.
Frame preparation acquires the meshes and splits opaque and translucent
lists in original order. Recording pins a range and emits one draw at
a time, pushing its global ordinal and double-sided bit. The comparison
here gives the **host** the same visibility test as the candidate,
not just that unculled baseline. Static sharing of a mesh blob does not
combine commands or make vertex transforms shared across instances.

In each pass, remove only certified rejects. Never sort by mesh. A run
requires the exact same mesh binding, range, pass, fetch and state.
With first instance zero, the vertex entry can recover the logical draw
as base + local instance × stride, or load it from a packed table.
Use that original index everywhere: current record, determinant sign,
opaque output (+1), translucent key (<<16), and current entity via
meta.z. A lookup is not a replacement for a draw. One-sided rejection
still uses the per-instance winding after derivatives, not one common
mirror bit. Retain all mesh records and the original card slots.
The screen panel here has ID zero and commands for the mesh list
decode index + 1. The native output sentinel is distinct.

* **direct:** consecutive global IDs, same pushed sidedness.
* **stride:** greedy arithmetic progressions, no instance table.
* **hybrid:** one command per maximal compatible subsequence. Use
  arithmetic if possible, otherwise a u16 table of original mesh
  ordinals; charge a lookup for each pulled corner on that run.
* **flags:** same, but allow the double-sided bit to live in each
  draw record as well. This needs a shader change.
* **union:** plan hybrid once over instances admitted at **any** of
  eight sampled poses and submit the whole list at every pose.
  **noCull:** identical planning once on all instances, no bounds.
  Planning once saves neither command issue across passes nor per-step
  transforms. A step-local stream might need its bytes uploaded again.

Expand and check the ordered sequence on each route, including the
per-pose subsequence of the union. Check whole-pose fallback to stride
if the hybrid table is one u16 short; count the lost planning too.
The u16 payload excludes final word rounding. `plannerVisits` counts
run-start and continuation record inspections in addition to the
admitted IDs copied to the table. `sequence` scans the full ordinal
list twice per planned list (or scan the already split pass lists
once in total). `pullMapReads` is a logical access count, not traffic.
Count the same 240-byte per-step draw records and mesh acquisition
separately; no free pin or transform reuse across poses or retries.

## Visibility discovery

Synthetic perspective field of repeated faceted spindles and folded
pennants. Local rotation, one axis reflected on some draws, independent
drift, mixed sidedness, transparency and camera translation. Eight poses
t = 0…7/8. Case 0 is all on screen, mild pan. Cases 1–3 use a broad
moving screen panel; case 1 has spatially ordered assets, 2 permutes
placement and draw associations, 3 deliberately alternates meshes
within passes. Case 4 has the moving panel but **no frustum rejects**.
The panel itself is two opaque triangles in every arm and excluded
from draw and triangle counters. It is not a sampled depth heuristic.

Use a conservative world bound per instance: fixed local radius
inflated to enclose every rotated vertex plus the full translation
excursion. Group consecutive eights by union, without spatial sorting.
Setup per frame: N leaf bounds, N−ceil(N/8) merges, min/max over eight
translations and panel positions. The test assumes those analytic
motion bounds are available. Arbitrary per-step transforms would
require acquiring or constructing them; otherwise use per-pose bounds.
No uncharged traversal of mesh vertices during selection.

A **test** translates the box by the camera interval and divides
the extrema by both positive depth endpoints; uncertain near cases
stay. Pad by 2.1 pixels. Reject only outside the full viewport or
strictly behind and wholly inside the intersection of opaque panel
interiors. Admit a group without descending if strictly inside the
viewport and safely outside occlusion. Revisit partials. This uses a
known rectangular, hole-free, nearer plane. Without such a guarantee
disable that rejection. Device clip arithmetic, snapping and near
intersection require independent conservative bounds.

1. Flat scalar host: `tests` across all pose–instance pairs.
2. Grouped fresh: `freshGroup + freshGroupLeaf` at individual poses.
3. Shutter interval: `groups + sweptItems + perPose`. A group interval
   classifies all its poses at once. On a partial, test each leaf
   interval once then all eight poses of each unresolved leaf.

Check the keep bits against the scalar route, including every reject.
Budget one byte per instance for eight bits (the diagnostic uses u32).
`hostVisible` is admitted pairs, `live` those owning at least one
resolved opaque or surviving transparent sample. `coveredCulled` counts
rejected pairs that really rasterized before depth masking. Opening
only and first/last union losses count **live pairs**, not pixels.

## Output check and limits

Use the [fixed-grid scan model](../2026-12-17-moving-frontier/projection.h)
and cross-check the shader's four standard sample coordinates.
Compare unculled against expanded hybrid and union on every sample:
opaque winner, reversed float depth, global ID, diagnostic colour
and all sorted surviving transparent layers. Later draw wins a depth
tie. Deduplicate equal depth/key with a packed diagnostic tie break.
Also compare hybrid's front positive-alpha opening picks, float
display-linear sums over all 32 samples and final sRGB8. Face-dependent
byte colours expose side errors; this is not native GGX or half packing.
`renamed` counts opening picks affected by current entity renumbering;
`localIdWrong` counts bad instance mappings, not pixels. The A/B/A
coplanar control must lose picks when reordered, even with a later
zero-alpha layer; dropping the mirror sign must change sample-zero
results. The checker does not validate hardware fragment order.

At the reference pin, `gpu.h:987–998` has an instance count for
direct indexed draws but no indirect indexed draw. `shaders/view3d/bind.py`
uses the pushed ordinal, not an instance index. A native comparison
needs a new vertex entry and binding for any table, a pin from the
current recording for every range used, correct per-pass triangle
charges, a test of within-draw primitive order on both backends and
the same overflow/retry and ID checks. Do not compare timings or
recommend a default from command counts alone.

## Where this can matter outside the synthetic field

The [W-3d generator](../../../../perf/tools/w3d/src/w3d.cpp) serializes
positions, normals and indices into each mesh key. Its three axis bars
have different baked positions. The two consecutive panes alone share
a mesh; both are two-sided and translucent. See the corresponding
assertions at `d0e03ca34:cpp/render/view3d/tests/prepare_test.cpp:39–50`.
With no culling, batching that pair would take the 8-step indexed
control from 104 to 96 mesh commands, or 112 to 104 including cards.
It would save **no** per-instance vertex work. Keep the current
one-draw-per-mesh trace as the control, including retries
(`record_test.cpp:1109–1139` at the same pin).

At the opposite extreme, 216 identical consecutive single-sided
translucent [unit meshes](../../../../perf/c11/library/cube_shell/scene.py)
would need one base+instance command per full view, no table.
These are source-derived command predictions, not new runs, and
neither workload justifies a universal table. For the alternating
case see [mixed runs](../2026-12-17-mixed-runs/README.md).

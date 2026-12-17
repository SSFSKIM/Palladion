# Opaque views after a transparent shot

Private CPU sizing comparison, not a change to #490. Reproduce with
`pld_view3d_record_test --gtest_filter=View3dRecord.OpaqueViewsDropOnlyUnwritablePools`
on the release preset. At `944b1767f` the old sizing fails: even at
320×180 the opaque view still has 1,843,200 bytes for links and four
indirect pages without history. At `fce094f51` it has one addressable
record for the nonzero guard, no tickets and one empty indirect page.
The cleared head and count planes still exist.

W-3d position 17, just its opaque meshes and camera, no screen overlay.
Eight stored views, requested-count implementation, opening pick. Keep
a demand of one sample-difference record per eight pixels in both arms:
an opaque silhouette still uses these. Compare no list history with
a synthetic prior high-water mark of two links per pixel and one
tail32 ticket per eight pixels. These are **total trace reservations**
at 3840×2160 in bytes, not physical usage, actual demand or times:

| Trace class | Old, no history | Old, with history | New, either |
|---|---:|---:|---:|
| Apple tile | 3,716,003,072 | 3,989,681,664 | 3,450,536,704 |
| Vulkan core | 3,849,330,176 | 4,122,521,088 | 3,583,247,104 |

**Effect on the admission budget.** N2's
[`frameCharge`](../../gpu/src/core.h#L65) rounds each part separately.
Only scratch changes. The measured scratch requests before rounding
were 1,393,507,328 / 1,394,124,032 bytes without history (Apple / Vulkan),
1,667,185,920 / 1,667,314,944 with history and 1,128,040,960 on both
afterward. All are between 1 and 2 GiB, so the step is 128 MiB.
The derived scratch charge on either class is **1,408 → 1,152 MiB**
without history or **1,664 → 1,152 MiB** with history. Thus admission
asks the budget for 256 or 512 MiB less per frame, not eight times
those numbers: the physical scratch slots are already shared across
serial views. This does not show that a particular second frame fits
or that physical placements, growth or readback holds cost less.

Restoring either the translucent meshes **or** the card glyphs alone
restored the full original allocations in every case. A terminal node
verdict still refuses. Trace records the small opaque case and sizes
the large one; no device executes these commands. The record, trace
and tail suites passed. No claim that ordinary mixed W-3d saves memory.

Advance the small sizing change to a device comparison, not a new
renderer form. Check the actual partial-coverage edges, opening picks,
zero indirect groups and replay on both native backends before adoption.
This saves capacity, not raster work. Dropping the head planes and the
entire build pass would need a different resolve and planning decision.

## What the replay fixture must distinguish

The on-demand `n4-view3d-opaque` selector is a **separate** comparison,
not a different baseline for the reservation numbers above. A 112×112
red square moves one pixel per pose with two edges bisecting pixels.
That takes 224 sample records per pose, no links. The full control adds
one offscreen translucent draw to keep ordinary list sizing enabled.
Both schedules go through a one-record initial edge budget, retry and
learned first fit. Compare the learned fit with a full control with
the same edge budget. A difference in whole frame charge here includes
the additional draw's upload, not only the pool.

An ordinary opaque picture is a poor oracle for a missing edge store.
Equal weighting produces exactly the same colour from the summary.
Two held black half-pixel stripes instead cover the right-hand samples
at the outermost columns. Opening and closing should give red codes
0 and 50 after composition, versus 35 from a summary on either side.
Check the complete linear and encoded planes and opening picks against
the full control. The fixture supplies the overlay records directly;
the 2D renderer isn't under test.

An idle queue doesn't establish that the command writer emitted zero
groups. A test-only copy after the tail captures the first triple in
the full control and the **only** one on the compact path. Require
(0,1,1) on every view of every attempt, failed attempts included.
The CPU trace checks the recording and uses synthetic demand; only
a validated native run can establish these GPU results.

At `399cb6730` the full release trace suite and selector shell test
passed, including the two opaque cases on CPU (one checks rejection
of missing or malformed triples and the summary-only colours). The
offline gate planner selects build and this job on mac and l4.
Neither selector execution on a native device nor its result is
implied by the plan.

## When a cold forecast undoes the saving

**Project a missing edge count from this attempt's list overflow, not
from the device's capacity table.** The graph's size callback sees
the retry demand for a role if present, else the table's value
([instance.cpp](../../graph/src/instance.cpp#L565)). After that merge
the numbers alone cannot identify the source. A new stream can have
no adjacent observations while the device has seen a much deeper shot.
This is a hazard for integrating the two experiments, **not** a claim
of a shipped defect. The original pixel comparison installs its cold
projection only with an empty table.

Private CPU test `CapacityForecast.ListHistoryCannotExpandTheFirstEdgeStore`:
same W-3d opaque subset as above, this time **no** edge history or
current demand. Compare an empty table with a synthetic history of four
links per pixel and one tail32 ticket per eight pixels. The adverse
control at `183d78cbd` feeds those counts to the requested-count cold
rule as if they were retry evidence. Even though no links can be written,
the edge store grows from 518,400 to 2,937,600 records per 4K view.
The corrected proposal at `2f779da73` leaves it at 518,400. These are
**whole-unit** charges in bytes from the trace device's own
`frameCharge`, not just scratch or actual grants:

| Class and eight-view schedule | Merged control | Separate evidence (= empty table) |
|---|---:|---:|
| Apple, stored | 4,597,018,880 | 3,321,950,464 |
| Vulkan, stored | 4,865,454,336 | 3,590,385,920 |
| Apple, recycled | 1,778,446,592 | 1,644,228,864 |
| Vulkan, recycled | 1,912,664,320 | 1,778,446,592 |

That is **1,216 MiB** of avoidable charge with stored views and
**128 MiB** with recycled views in this stress case. Don't add these
to the earlier deltas: different history, different edge allowance.
A real opaque edge overflow still has to be retried.

The [test adapter](tests/cold.h) keeps current verdicts separate until
it checks the resulting sizes against the joint slot limits. An
explicit current edge demand takes precedence. On the small frame-317
control a real node miss still proposes 16,300 edges; injecting an old
tail512 count no longer turns that into 57,600. No new demand is
persisted. At `3b9d4e5f6` the release record (28) and trace (13)
tests passed. No production loop, shader or device test uses this
adapter. The loop has access to the separate sources before merging;
no change to the graph's capacity identity is required for this test.

## First native result

**Passed on NVIDIA L4.** The integration runner reported gate exit 0
for `build n4-view3d-opaque` at
`fff70c1e1e944432bfa5390aa32235838b2dfc7a`, run
`20261217-034720-c12-s3-opaque-fff70c1-183159`, NVIDIA 615.71.10,
Vulkan 1.4.351. `ViewControl.OpaqueEdges` passed. The log lacked a
separate validation-state line; [the executor](tests/pixels.cpp)
requires hardware, running kernels, API validation and no device errors.
Later diagnostics print the device's validation state explicitly.

The small offscreen-writer control and the compact path matched on
both schedules, including edge contributions, IDs, retries and
the indirect argument checks above. This is not a 4K grant, a timing
comparison, a Metal result or a run of the cold-forecast adapter.
The harness reads its bytes inside the segment hook; it does not test
holding those bytes for asynchronous delivery.

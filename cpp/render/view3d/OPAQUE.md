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

# Frame memory and scheduling

How to open a note, and what the columns mean: [the index](README.md). Rows run keep, open, mixed, reference, drop.

## Keep

| Question | What came out | Evidence | Taken | Note |
|---|---|---|---|---|
| Does processing the final output in the same bands as the picture stop reuse of shutter-step memory? | Yes. A byte output that joins the picture's bands blocks reuse of per-step buffers, about 0.93 GB of overlay scratch at 4K with eight steps. Encoder surfaces and object IDs alone do not. Give outputs their own split and keep the dispatch time limit. Source analysis only; no device run confirmed the saving. | reasoning | Frame-loop plan S16 (docs/doperpowers/plans/2026-12-14-p1-c12-n4-frame-loop.md); PR #625 | `52f3e8ef55:2026-12-17-terminal-runs.md` |

## Open

| Question | What came out | Evidence | Taken | Note |
|---|---|---|---|---|
| Can the shutter composite store less per pixel on rows where the 2D overlay provably does not change? | Yes, exactly: 32 bytes a pixel instead of 64 outside the changing rows. On one 4K 3D frame all but 24 rows qualify, and the frame's memory charge falls 256-384 MiB on a trace device. Matched on software Vulkan at 65x33. Needs a CPU proof per frame; no speed result, and not enabled. | untimed GPU | docs/doperpowers/specs/2026-12-11-below-package-design.md, listed as an untimed candidate ('the composite's stored rows in a mixed layout') | `f69f30aa40:2026-12-17-c12-overlay-boundary.md` |

## Mixed

| Question | What came out | Evidence | Taken | Note |
|---|---|---|---|---|
| Should eight shutter steps reuse one memory slot for the 2D overlay as well as the 3D view? | Keep both forms for comparison. Recycling the overlay saves 0.93 GB of scratch at 4K, but a late retry rewrites 1.06 GB. An output pass joined to the composite defeats recycling: 4.77 GB charged against 1.95 GB when split (Vulkan). Placement figures from a trace device, not speed. | CPU model | docs/doperpowers/plans/2026-12-11-p1-c12-n3-frame-graph.md, the split rule (item 2): splitting is the default, `run_across_recycle` restores joining | `92bf9b86a2:2026-12-17-c12-dual-cycle.md` |
| How much 4K memory does a mixed 32/64-byte per-pixel shutter record save when only a few rows need 64? | The record falls from 531 to 268 MB at 4K, eight steps, with 24 full-size rows. The frame's scratch charge falls by 0, 256, 320 or 512 MiB depending on what else it holds. A separate input check still demands 506 MiB contiguous with a 3D view, so 4K with 3D does not fit a 256 MiB limit. | reasoning | docs/doperpowers/specs/2026-12-11-below-package-design.md section 14, N4 'First part': listed as an untimed candidate (mixed layout for stored rows) | `604e3d8fbc:2026-12-17-composite-slots.md` |
| Can looking up a few picked pixels avoid downloading the whole object-ID plane? | In the legacy renderer, yes: nine adjacent points need 36 bytes instead of 8.3 MB. Copy one enclosing range when points cluster; consider a GPU gather when scattered; keep the full copy for large requests. Retained buffers can erase the gain. The new renderer already has IDs in CPU-readable memory, so it gains nothing there. | CPU model | not traced | `7f44deab44:2026-12-17-pick-readback.md` |
| Can shutter accumulation use 16 bytes per pixel where an opaque 3D surface hides all display-colour content? | Exact where proved, but memory falls only with a tight bound on the display card: W-3d at 4K then drops 64 to 128 MiB in three of four placements. Treating the card as infinite saves nothing at frame 17. The proof is specific to this scene's floor and unproved for real GPU rasterisation. | CPU model | not traced | `adf9cc7cce:2026-12-17-zero-display/PROXIES.md` |

## Reference

| Question | What came out | Evidence | Taken | Note |
|---|---|---|---|---|
| Which performance and quality experiments should come after the first streamed-renderer comparison, and which pilot results advance? | A 2026-12-16 backlog added to the ledger already on main. Skipping unchanged tiles still built 99.8% of tile headers in a CPU replay of 16 timelines, so attack preparation first. An exact still-picture proof made no false acceptance in 284 transitions. Reusing visibility across an orbit saved only 2-3% in a CPU model. | CPU model | not traced | `26d19fc211:2026-12-14-c12-execution-ceiling.md` |
| How can finished pixels be held for the encoder when an overflowing frame retries and may rewrite them? | The device refuses to hold an output that the graph keeps for retries, so no delivery hold was possible in eight traced cases. A carried output can also be rewritten on a later retry. Not keeping the output let the hold succeed in four tested cases. CPU traces only, no hardware. | CPU model | The blocker is fixed on main by #633: a readback output is never kept, so a retry writes fresh storage. That PR does not cite this note; the note's own per-piece reconciliation was not adopted | `a787ecd287:2026-12-17-c12-root-hold.md` |
| How fast does today's renderer make whole 2D videos, and what limits it? | At 1080p on the L4, finished files run at 429, 260 and 309 frames a second for three maths videos and 37 for heavy illustration. One CPU thread is 94-99% busy while the GPU is mostly idle. The new core and 4K were not yet measured in this note. | timed GPU | #646 (today's renderer) and #689 (new core beside it), both open | `5605df7aa8:2026-12-22-whole-2d-video-plan.md` |

## Drop

| Question | What came out | Evidence | Taken | Note |
|---|---|---|---|---|
| Does knowing that a 3D view contributes no display colour let us store or read less of that view? | No storage or write saving: later passes still need the full view. The only read worth testing is one 8-byte texture fetch per non-edge pixel, at most 118 MB over eight steps in the tested 4K strip, and it also needs every sample's scene weight to be exactly one. | reasoning | not traced | `b481bc4f8b:2026-12-17-zero-display/Y10.md` |

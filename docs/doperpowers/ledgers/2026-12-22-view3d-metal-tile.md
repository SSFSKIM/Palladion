# N2 M5 request: keep Metal transparency in one render encoder

## First decide on the mini, before porting (proposal, source 54cfa530d)

**Both [70.35 ms tile and 117.83 ms lists](2026-12-05-p1-c1-k6-report.md#L605)
are old-renderer whole frames**, 1080p ×8. Neither times today's shallow
+ tail lists. Don't compare a new whole frame with those numbers.

* Extend the test-only [W-3d bridge](../../../cpp/render/view3d/tests/compare.cpp#L29)
  from preparation to recording. Same snapshots (frames 16–19, cards,
  no overlay), 1080p, four samples, eight full views, one frame in flight.
  A: RHI `Tier1Pass::record(tile)`, including tile depth. B: graph roots
  for just the eight current `engine.view3d` lists, including heads,
  arguments, tails and reports. Both from identical resident geometry to
  device Y10, same ID demand; no composition, export or regional reuse.
* Validate first: compare each step like [pld-w3d --hash](../../../perf/tools/w3d/tools/pld_w3d.cpp#L24)
  (OW, S, sample-zero depth, IDs, edge flags and dereferenced words in pixel
  order, not allocation indices). Then warm both to fit, rotate ABBA with
  validation and capture off. Use one outer GPU interval per submission
  (RHI timestamps / GPU completion feedback), sum submissions and retries;
  report elapsed through completion, residency and refusal too. No pass timers.
  A repeatable tile advantage beyond paired spread or list admission loss
  warrants the port. If close, repeat at 4K before deferring it: pressure
  changes with resolution. Mismatch means investigate or separate identity,
  not evidence of a drop-in win. M6 still owns the full identity/timing rows.

## Can Render express it? Yes, with these additions

[M5](../plans/2026-12-11-p1-c12-n2-gpu-layer.md#L729) plans a memoryless
4× imageblock → tile resolve and Derived/Oracle dependency control, **not**
ordered fragment updates or spill. Keep that control and extend Render:

* Declare [two 4× RGBA32Uint targets](../../../cpp/render/tier1/src/tile_mtl.mm#L541)
  (add format and capability), transient, zero header + discard slot, no store.
  Their **implicit** imageblock is 32 B/sample. Fetch both in raster order
  group 0 in the fragment shader. Existing masks and GreaterEqual suffice:
  opaque writes depth, meshes/cards then update lists without depth writes.
  Extend Attachment for transient 4× Depth32Float clear 0 → declared 1×
  sample-zero resolve target; retain conversion to R32Float for Y10.
* State tile dimensions before encoder open. Add a cached tile pipeline
  (`MTL4TileRenderPipelineDescriptor`, matching samples, formats and group),
  Metal shader entry support for fetch/ROG/imageblock, tile argument-table
  binding and `dispatchThreadsPerTile` after draws, 32×16 if 512 threads
  fit else 16×16. Refuse unsupported layouts. Allow `kStageTile` on Render;
  derive dependencies on tile reads/writes, protect fragment → tile spill
  visibility within this encoder, never split or fuse through its resolve.
  No foreign encoder required. Today's `List::native` has no attachments
  and lends an **already open** encoder: it cannot retroactively set tile
  size or resolve actions. No reason to expose a command buffer.

## Spill is ordinary declared storage, never a colour approximation

Keep one local fragment/sample; overflow to private five-word nodes
(fragment writes, tile reads and relinks), 64 striped guarded bump pools
and a separate guarded 16-word edge store. Initialize headers before raster;
report refusals by stripe/edge for judged growth and full replay before
publication. Late depth failure can leave unreachable writes: follow only
committed heads, charge all requests; don't learn edge capacity from a
failed node pass. Bound walks; name terminal layer/budget failures. Old
tile counts 4096 **per sample**, lists **per pixel**: preserve list refusal
semantics or use a distinct form with explicit limits. Require exact ties,
picks and Y10 for group membership. Exercise ROG collisions, forced stripe
and edge misses against full fit. GPU-written link walks are **not**
mutation-safe; use the simple M5 kernel for dropped-dependency tests.

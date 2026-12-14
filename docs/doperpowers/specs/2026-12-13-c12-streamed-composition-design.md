# C12 amendment: streamed composition and shutter storage

## Purpose

Let a 2D frame reach its sink without a redundant full-screen intermediate, and let a moving 3D frame use scratch proportional to the views in progress, not all the views in its shutter. The picture, cache keys, picking and fault behaviour must not depend on which route ran. This refines the [below-package design](2026-12-11-below-package-design.md) §4.12, B10 and NX6. It does not change I4, the 2D coverage ruling, or N2's ownership model.

## Progress

- [x] Direction approved by the owner on 2026-12-13; implementation authorized, including the comparison on both native devices.
- [x] Independent architectural read of `b56d5cb2f`: distinguish broadcast multiplicity, separate reduction from chain elision, isolate legacy arithmetic differences.
- [ ] Graph support, trace evidence and native kernel comparison.
- [ ] Production comparison at the renderer port (N4/N5); requires the real passes and sinks, not just graph-check.

## Contract

**One-step fusion.** Both inputs to today's composite are ordered lists even for one step. A registered chain may cross such a same-frame port when it has exactly one present element in a list of length one and the consumer has only one effective step. The frame composite broadcasts a held singleton over every step of the preset: its accumulator must still add and divide in order even if all inputs are constant (the last bits can differ). All B10 conditions still apply. Other inputs remain explicit, including absence. A list of several elements is not a chain, even when only one is present or all have the same hash. Never collapse multiplicity or change the list's key encoding to obtain a match.

**Many steps.** Stream an ordered reduction where its inputs permit it. Each step contributes in the original order, with the unfused rounding, per-sample overlay weighting and per-pixel shutter run boundaries. Storage is independent of this logical list: a product needed outside the reduction (published, read back, carried, requested separately or used by a spatial filter) must still be available to its readers. One-step fusion does not authorize fusing across a list of steps. For now N3 schedules a stored step followed by its consumer, without eliding the step's product. If N4 combines a step's resolve and accumulation, it must register a distinct reduction form under NX6, with B10 on each elided edge and the stored sequence as oracle. A step whose product is read, published, carried or otherwise ineligible stays materialized; fall back for the entire reduction if the combination is unsupported. On retry, recompute any discarded contribution from a valid starting state; never add an earlier step twice.

**Scratch.** Within a recording the lowering may assign nonoverlapping private GPU temporaries to one physical slot. The slot must be compatible, each lifetime must initialize independently, and the layer must see every use of that same slot, so it derives the order from the last reader through the next write even across lists. Mere CPU recording order proves nothing. No two slots secretly overlap. Exclude products, upload streams, readbacks, external surfaces, transient attachments, pins and retry state from this optimization. Preserve logical validation: an earlier lifetime cannot give a later malformed read a writer. The control with distinct storage remains available.

## Acceptance

- On today's actual graph kinds, demonstrate the chain to the sink without the intermediate, and refusal to elide when the list or a competing reader prevents it. Exercise kept, read and published products. The ordered multi-step path consumes every step, including repeated inputs.
- Compare reservations and uses with reuse off and on for the eight-view 4K graph on both device classes. Show scratch sharing for serial views, separation for overlapping uses, intact readback and retry semantics, and valid derived dependencies. Check a real kernel on Metal and Vulkan against its separate-storage/unfused equivalent byte for byte; distinguish analytical kernels and trace reservations from renderer measurements.
- N4/N5: measure the current production path, a straightforward port, and the streamed port in comparable runs on each native device. Compare both ports byte for byte at identical pinned arithmetic. Separate any changes from legacy rounding, contraction or coverage under B16; they give streaming no tolerance. Include a single held input across a multi-step exposure. Include one-step math, moving overlay over static 3D and moving translucent 3D with eight steps. Record actual pass/storage differences, peak memory, throughput through the sink, warm and cold contact-sheet latency with ids, and latency under a concurrent master. Add a many-instance textured shot with camera and light edits when C5 supplies it. No prototype rate substitutes for these rows. Keep the faster correct route per workload/device; report costs even where streaming loses.
- One independent architectural read and high whole-branch correctness review. No change to the production default until its parity and failure gates pass.

## Advisory direction

At 3840×2160 the current 4× colour, draw and depth scratch is 506 MiB per view, before transparency. Reuse the same descriptors first, without a general heap aliaser. Prefer consuming a ready step to accumulating a backlog of full views. Preserve the stored path for static views under changing overlays. On Apple compare a tile-local resolve; on Vulkan compare feeding the compute resolve straight into the accumulator. A fused result must still pass the oracle with a moving label over a moving bright edge.

Use bounded look-ahead in N4. A second use alone does not justify publishing: count the work saved against storage, extra traffic, lost fusion and displacement. Keep the 3D camera separate from stable instance groups where precision permits; give shadow, environment and card work keys over the values actually consumed. Test these decisions on camera and light edits, not just the current 22-draw replay. The renderer port should exercise indexed geometry, mirrored culling, band scissors and a real encoder hand-off before claiming parity. Preserve the explicit material footprint and require scattering/emission rather than already-lit RGB before C5 ships package materials. A wider cinematic film and mixed-edge sampling are candidates to test, not permission to relax overlay correlation.

## Outcomes & Retrospective

Pending the graph and renderer evidence separately.

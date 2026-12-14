# C12 amendment: streamed composition and shutter storage

## Purpose

Let a 2D frame reach its sink without a redundant full-screen intermediate, and let a moving 3D frame use scratch proportional to the views in progress, not all the views in its shutter. The picture, cache keys, picking and fault behaviour must not depend on which route ran. This refines the [below-package design](2026-12-11-below-package-design.md) §4.12, B10 and NX6. It does not change I4, the 2D coverage ruling, or N2's ownership model.

## Progress

- [x] Direction approved by the owner on 2026-12-13; implementation authorized, including the comparison on both native devices.
- [x] Independent architectural read of `b56d5cb2f`: distinguish broadcast multiplicity, separate reduction from chain elision, isolate legacy arithmetic differences.
- [x] Singleton fusion, scratch reuse and initial native kernel comparison at `57a97d86a`.
- [x] Registered reductions and opt-in step order at `6fa05d304`. High review passed after the two initial fixes; ten graph suites passed in release and sanitize. In run `20261214-004347-c12-advisor-stream-6fa05d3-51794` all 13 graph checks passed on each of Metal, Vulkan and KosmicKrisp, including the stored, scratch-reusing, reordered and fused analytic shutter against an integer CPU reference, with the whole job repeated under the synchronization oracle and poison controls.
- [ ] Production comparison at the renderer port (N4/N5); requires the real passes and sinks, not just graph-check.

## Contract

**One-step fusion.** Both inputs to today's composite are ordered lists even for one step. A registered chain may cross such a same-frame port when it has exactly one present element in a list of length one and the consumer has only one effective step. The frame composite broadcasts a held singleton over every step of the preset: its accumulator must still add and divide in order even if all inputs are constant (the last bits can differ). All B10 conditions still apply. Other inputs remain explicit, including absence. A list of several elements is not a chain, even when only one is present or all have the same hash. Never collapse multiplicity or change the list's key encoding to obtain a match.

**Many steps.** Stream an ordered reduction where its inputs permit it. Each step contributes in the original order, with the unfused rounding, per-sample overlay weighting and per-pixel shutter run boundaries. Storage is independent of this logical list: a product needed outside the reduction (published, read back, carried, requested separately or used by a spatial filter) must still be available to its readers. One-step fusion does not authorize fusing across a list of steps. An ordered reduction under NX6 is its own registered form, never an inferred chain. It replaces a specified number of producers of one kind and identity group feeding one entire same-frame list of one consumer. The callback receives producers in list order followed by the consumer. The list must have one producer per effective step, B10 must hold separately on every elided edge, and the stored sequence is the byte oracle. Fall back for the entire reduction on absence, broadcast, duplicate readers, a published, read or carried input, or any other ineligible edge. Multi-step reduction is opt-in per implementation and arity. So is prioritizing a ready accumulation over later producers when writing separate steps: it can cost time without removing any storage. On retry, recompute any discarded contribution from a valid starting state; never add an earlier step twice.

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

At `57a97d86a` the eight-view 3840×2160 all-kept graph (trace stand-ins, not a live renderer) reserved 2,289,254,400 bytes of textures and 664,074,496 of scratch vs 6,005,145,600 and 1,593,047,296 originally. Its step attachments share a slot set; the view products have not disappeared. The graph tests include the two failures found by review: overlapping judged readbacks and recording-wide pool identities. Both now pass. Byte buffers with any ReadWrite use are isolated, since the layer tracks a bump header by slot and offset for the whole recording. A judged accumulator gets no early promotion. The ten CPU graph suites passed in release and sanitize; graph-check passed on Metal, Vulkan and KosmicKrisp (run `20261214-002821-c12-advisor-stream-57a97d8-44378`).

### Native cost experiment (advisory; 2026-12-14 UTC)

Local spike `spike/c12-shutter-cost`, `c7e84b04d`, from that head. Two moving analytic layers with exactly representable arithmetic, increasing step weights and a common final RGBA32F readback. Median GPU interval in ms for one submission (not wall time or an encoded file), ten alternating runs after one warm-up per arm, device-reported validation off, single list, under tools/measure in a timed gate hold. Every output byte compared equal at each size and step count. Columns: one step stored and fused; eight steps stored first, consumed as ready, scratch reuse alone, ready plus reuse, and all eight computed in one pixel-local dispatch.

| Device, width | 1 stored | 1 fused | 8 stored | ready | reuse | both | local |
|---|---:|---:|---:|---:|---:|---:|---:|
| mini 1920 | 1.683 | 0.810 | 9.131 | 9.200 | 9.373 | 9.187 | 0.781 |
| mini 3840 | 5.069 | 2.195 | 36.876 | 36.794 | 37.440 | 37.200 | 3.074 |
| L4 1920 | 2.765 | 2.644 | 4.045 | 4.301 | 3.946 | 4.288 | 2.649 |
| L4 3840 | 12.673 | 11.461 | 18.443 | 18.393 | 19.098 | 18.074 | 11.234 |

Holds: mini `20261214-003540-hold-c12-advisor-stream-48014`, load 3.67; L4 `20261214-003455-hold-c12-advisor-stream-47632`, load 0.74, uptime token `5607c7d4-2e28-4e98-9293-7fc9393da689`. L4 4K spread is wide (stored 17.82–24.16 vs both 17.85–24.08 ms): do not rank those arms. At 1080p on L4, ready alone was slower (4.294–4.304 vs 4.036–4.054). Reuse saves memory even where it saves no time. The local arm is a bespoke shader with no need to store or load per-step products, not a claim about raster geometry. This is why the graph supplies a separate reduction form and does not prioritize ready steps by default. The real port comparison remains open.

### Registered implementation

Local timing harness `spike/c12-shutter-registered` at `3c3e96923` on `6fa05d304`, same protocol and sink. This time all variants execute the same logical graph. Producer phases are permuted, the reduction consumes the actual values in list order, and the harness checks that it was selected and no step-resolve pass remains. Every output byte matched at both sizes in every arm. One hold per device; these are within-run comparisons. No claim about the relative speed of the two different experiments.

| Device, width | 1 stored | 1 fused | 8 stored | ready | reuse | both | registered reduction |
|---|---:|---:|---:|---:|---:|---:|---:|
| mini 1920 | 1.701 | 0.817 | 9.123 | 9.149 | 9.366 | 9.108 | 0.588 |
| mini 3840 | 5.066 | 2.210 | 37.242 | 37.261 | 37.245 | 37.251 | 2.372 |
| L4 1920 | 2.761 | 2.638 | 4.049 | 4.295 | 3.944 | 4.291 | 2.640 |
| L4 3840 | 12.146 | 11.291 | 18.303 | 18.379 | 18.690 | 18.136 | 11.296 |

At 4K the eight-step device reservation (bytes, stored → scratch reuse → registered reduction) was 2,405,498,880 → 1,469,644,800 → 266,403,840 on the mini and 2,538,222,336 → 1,602,362,880 → 399,115,008 on the L4. These are the two-layer fixture's reservations, not the 3D trace figures above, and include the readback. Eight-step 4K GPU interval ranges (ms): mini 36.49–40.24 stored vs 2.28–2.47 reduced; L4 17.75–26.82 vs 11.14–12.41. The analytic source can be computed from a few coefficients without any geometry work. The corresponding test on the real path must include the cost of making a step, not assume its inputs are free.

Holds: mini `20261214-004842-hold-c12-advisor-stream-55113`, load 3.10; L4 `20261214-004742-hold-c12-advisor-stream-54500`, load 0.87, same uptime token as above. Build the spike's `graph-check` on each gate host; within its timed hold run `tools/measure env PALLADION_REQUIRE_GPU=1 PALLADION_GPU_NO_VALIDATION=1 build/release/bin/graph-check --gtest_filter=StreamCost.Compare`. Neither spike is linked into production.

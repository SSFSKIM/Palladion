# N5: the 2D function on the new foundation (2026-12-22)

> **Parent:** `docs/doperpowers/specs/2026-12-11-below-package-design.md`, child `N5` (sections 4.7, 9 item 5, 13 and 14).
> **Consumes:** spike A's findings (`docs/doperpowers/ledgers/2026-12-10-archrev-tier0-native-findings.md`; its section 21 lists the code to port) and the four design ledgers under `docs/doperpowers/ledgers/2026-12-22-n5/`.
> Each child's PR cites this document and its child id. The writer records this document's commit in the Tracking Map when a child is dispatched.

**Status:** draft, not yet approved. The owner gave N5 to the advisor team on 2026-12-22 ("Advisor team, start now (Recommended)"): the design comes back for approval, the CPU version and its tests are built while the frame loop is finished, and GPU integration follows.

## Purpose

Replace today's 2D drawing with the integer function the owner chose on 2026-12-11 ("Replace it (Recommended)"), at its speed ceiling on both machines. When it closes, a 2D frame is drawn straight into its output, an edit redraws only what it touched, the Mac and Linux produce the same pixels, and `N7` can delete the old renderer.

## Parent-Level Acceptance

Shown on the L4 (Vulkan) and the mini (Metal), through the frame loop with real sinks.

1. **One function.** Every supported scene's 2D is drawn by the new function: 2D-only frames, overlays over 3D, and render-to-texture. No scene changes function when 3D appears.
2. **Same bytes everywhere.** The oracle, the CPU executor and the GPU executor give identical tile records and identical `Y5`, on both backends. The bytes do not change with worker count, frames in flight, retry, dispatch cuts, step splits, or reuse on or off.
3. **Fused equals stored.** Each fused output equals `Y5`, then the real composite, then the output kind, bit for bit on each device.
4. **Quality.** `FD15`'s rows pass, no seam shows where edges abut, and every output pixel is written over a poisoned target. The difference from today's renderer lies within a tolerance registered before the first comparison. The clips `G7` accepted are compared again, and the owner sees what that comparison flags.
5. **Entity ids** are the same across executors and backends. Pixels whose id differs from today's are counted and lie among the pixels the tolerance covers.
6. **Speed, reported and not gated (`P1-D8`).** The 2D rows of the parent's section 5, and 4.5's two rows with the fused output, are retaken on this implementation against today's renderer and spike A's figures. A row below its spike figure is explained.

## Grounding Baseline

Spike A, GPU ms a frame on the L4, timed 2026-12-11, 1080p / 4K:

| Workload | Today as built | New function, full frame | Paint-only frame from kept coverage |
|---|---|---|---|
| `W-math` | 0.69 / 1.03 | 0.334 / 0.677 | 0.054 / 0.174 |
| Heavy illustration | 16.2 / 26.2 | 3.87 / 7.51 | 0.78 / 1.71 (its paint-only file) |
| 60,000 small shapes | 31.3 / not recorded here | 8.11 / 15.68 | 0.72 / 1.39 |

On the mini, the whole render of the heavy illustration ran at 58–62 / 34–37 fps with CPU coverage and GPU composite, against 46 / 22 as built. The new figure is untimed and the old one timed, so this is an indication. On the small shapes the CPU executor costs 16% / 3% more per core than the best builder that keeps today's bytes.

These come from a prototype with its own GPU driver. Nothing here has been measured on `cpp/gpu`.

## Design

### The function **[binding — every executor, the cache and `C2` depend on one definition]**

The function is spike A's `G2` as ruled: a 2⁻¹⁰ px grid with an exact integer edge test, 16-pixel tiles, exact area in a pixel that one edged draw touches, 64 samples in a pixel that two or more touch, and the two rules on tiny floats. Its CPU model is the oracle. The definition moves from the spike's notes into the oracle's header, and that text is the reference from then on.

Three things change from the prototype:

- **The result is `Y5`, not RGBA8.** The prototype quantized straight to 8 bits over the background. That is not what the stored chain computes. The function ends at `Y5`'s half-float words, rounded by `N3`'s integer rule, and the composite and #625's encode follow. A fused kernel performs the same rounding and skips only the store. `N3` measured that rounding at under 1% in a bandwidth-bound kernel, not on this function; if a matched run here shows a material cost, or a clip shows banding, the stored and fused definitions change together.
- **No limit on draws per tile.** The prototype fails a frame when more than 512 draws reach one tile. Here 512 is only a staging size: a deeper tile is ordered by draw and paged. The opaque cut and per-pixel complexity are decided over the whole list before paging, and the compositing state is carried between pages unrounded.
- **No contraction,** in every kernel, because fusion requires it.

### The tile record **[binding — it joins the two executors, carries reuse, and is what `C2` extends]**

Version 2, in 32-bit words: the entry count (full width); a flags word; the complex-pixel block when two or more entries are edged; the entries in paint order; one extension word per entry when the flag says so; then the prototype's chunks. Offsets are local to the record.

- It holds no colour. Paint always comes from the frame being drawn. The one fact about paint it keeps is which solids were opaque, because that decides the cut.
- Two executors are compared by the canonical form of a tile's record. Storage layout is private and is never compared, hashed or written to disk.
- The 128-bit key covers values only, at one tile position.
- The extension words are reserved for clips and groups. A plain tile pays one flags word for that.
- **Group masks live in a separate store.** A child pixel that one edged draw touches holds an area, but needs a 64-sample mask if a parent edge or clip meets it. Those masks are keyed by the child tile's own coverage, never by what the parent asks for, so an edit to the parent does not invalidate the child. They are built only for tiles that need one.

### Which executor runs

- **L4:** the GPU executor draws the whole frame. The CPU executor may also take frames where that raises throughput. The prototype gained 13–27% on three of four heavy rows and about 1% on the fourth.
- **Mac:** the CPU executor computes coverage and the GPU composites. The GPU executor in full is 2.4–3.6 times slower there even without exact arithmetic.
- **Any device:** a frame whose work cannot meet the GPU's dispatch bounds is given to the CPU executor before recording. The bytes are the same, so this changes speed only.
- **No second function on the Mac.** The parent allowed a fallback to today's builder on the Mac if the CPU form proved too slow. This design drops it: it would keep two 2D functions alive, break equality between the backends and leave `N7` unable to remove the old one. The known cost is the small-shapes row above, which `P` works on and reports.

### Reuse **[binding: the first three rules — a wrong tile under a correct frame key would be cached for good]**

One thing is kept: the coverage records of a completed frame that the plan names and pins. There is no second cache of finished tiles.

1. Reuse never changes bytes. A mode that recomputes every reused tile and compares runs as a standing check.
2. A pinned frame is self-contained. It copies the records it reuses, with their draw indices rebased, so pins never chain.
3. Any doubt means redraw: a missing record, an unproven match, a moved opaque cut, or a broad camera move.

Advisory, from the reuse ledger:

- Routes in order: geometry equal in full, so composite only; else match tile by tile by key; else a fresh fused frame.
- On the CPU executor an earlier step can skip unchanged draws before flattening, using a map from the reference's draws to this frame's. On the GPU those front passes are too small a share to be worth it. It is built only if one paired run on the Mac shows a net gain.
- Within a frame, step 0 may serve the other shutter steps when it is already finished. No step waits for it.
- One pin costs about 18 MB at 4K on the heavy illustration and 32 MB on the small shapes. Few frames are pinned.
- A growing stroke could keep its finished part. That needs `N1` to carry the range, which it does not yet, so it is deferred.

### The GPU executor on the layer (advisory)

The prototype's seven passes map onto ordered pass templates in `cpp/graph`. The prototype relied on state zeroed by whoever read it last, which is unsafe under a retry. Here the first writer clears, in every attempt and step, and sizes come from counting and checked sums, not from bumping a pool. On an ordinary 1080p math frame that adds no pass, about 44 KB of clears and about 43 KB of reads and writes. A fresh frame needs no private store, so it does not wait for reuse.

### Outputs

`engine.overlay2d` keeps its kind and both ports. The new function registers as its own identity group beside today's.

- **With 3D, or for a second reader:** `Y5` stored as today. Colour per 3D sample is not added. It would replace full-area colour with four points, change 2D edges on the frame where 3D appears, and double the bytes.
- **Fused:** RGBA8, NV12 planes and the encoder surface, with ids on request. Tightly packed NV12 fuses where the padded width divides by 4. Other widths use the stored path.
- **Two requests to `cpp/graph`.** *A:* let a fused form apply only when a given input is absent, here the 3D view. Single-step 2D frames need only this one. *B:* let a chain over shutter steps end in an output. Without it, multi-step frames keep a stored picture. The third request is a hook in the frame loop to choose an executor per frame.

### Groups and clips: what `C2` can build on

Measured on the CPU model with `W-illus`'s real layers, one frame, against the exact result with no fragment limit, 1080p / 4K:

| How a group enters its parent | Packed MB | Pixels wrong | Worst, in codes |
|---|---|---|---|
| Fragments at every complex pixel | 190.6 / 744.8 | 109 / 74 | 7 / 8 |
| Fragments only where they can matter | 185.5 / 733.8 | 109 / 75 | 7 / 8 |
| One colour per pixel | 183.1 / 731.2 | 2,665 / 2,576 | 35 / 36 |

On a fixture of abutting shapes, the third form gets 94,644 pixels wrong by up to 83 codes; the first two are exact.

**The first is chosen.** The second saves under 3% and makes a child's pass depend on its parent. The third saves 2 to 4% on the illustration and brings back seams at shared edges. So the parent's question, whether a group's edge must stay free of seams, has a cheap answer in storage: yes. No GPU time has been measured for any of the three. `C2` builds the compositor. N5 supplies the function, the record and these costs.

## Children

### F: the function, its oracle and its checks — direct

- **Purpose:** one production definition that everything else is compared with.
- **Acceptance:** the oracle builds in the production tree with no dependency on `spikes/` or `cpp/rhi`. At the prototype's inputs it reproduces the prototype's recorded frame hashes before the changes above are applied. It then emits record version 2 and `Y5`, and `Y5` through the CPU form of the composite and #625's encode matches the stored chain's arithmetic. A tile reached by more than 512 draws renders correctly. The `FD15` fixtures, the seam fixture, deep zoom, tiny floats and the key's altered-frame tests run in the gate, and each is shown to fail when the rule it covers is broken.
- **Edges:** blocked-by: — ; blocks: P, G, R.
- **Contracts:** X1, X2. **Required:** yes. **Status:** not-dispatched (waits for approval).

### P: the CPU executor — direct

- **Purpose:** the Mac's coverage builder, and the member that can run any frame.
- **Acceptance:** equals the oracle on every frame of the corpus, at one thread and many, on ARM and x86. It reads `N1`'s frame description, not a display list. Cost per core and at full width is reported against the prototype on all three workloads, with the small-shapes gap on ARM worked on and explained.
- **Edges:** blocked-by: F; blocks: G.1.
- **Contracts:** X1, X2. **Required:** yes. **Status:** not-dispatched.

### G: the GPU executor and the node — direct

- **Purpose:** the function on both GPUs, behind `engine.overlay2d`.
- **Acceptance:** *G.1:* the GPU composites the CPU executor's records into `Y5` on both backends, equal to the oracle. *G.2:* the full GPU executor equals the oracle on both. Both hold under forced retries, the finest dispatch cuts and stepped recording. The standing compare arm runs every member of the group.
- **Edges:** blocked-by: F, P (G.1); external: `N4`'s overlay node on main; the per-frame choice also needs the loop's hook. Blocks: O, R, S.
- **Contracts:** X1, X2, X3. **Required:** yes. **Status:** not-dispatched.

### O: fused outputs — direct

- **Purpose:** draw a 2D frame straight into what the encoder or file takes.
- **Acceptance:** Parent-Level Acceptance 3 and 4's poison check, for RGBA8, NV12 and the surface, with and without ids, odd sizes included, and with fusion forced off as the comparison. The multi-step form is a second gate, required only once request B exists.
- **Edges:** blocked-by: G.1; external: request A, #625 on main. Blocks: S.
- **Contracts:** X3. **Required:** yes; the multi-step gate is conditional. **Status:** not-dispatched.

### R: reuse across frames — direct

- **Purpose:** an edit costs what it changed.
- **Acceptance:** Parent-Level Acceptance 2 with reuse on, off and evicted by force, each arm showing nonzero hits where it claims them. Inserted, removed, reordered, faded-to-zero and newly opaque draws are covered by altered-frame tests that fail when the guard is bypassed. The early skip on the CPU is a conditional gate, decided by one paired run on the Mac.
- **Edges:** blocked-by: G; external: a private derived store in the layer. Blocks: S.
- **Contracts:** X1, X2. **Required:** yes; the early skip is conditional. **Status:** not-dispatched.

### S: the switch and the rows — direct

- **Purpose:** make the new function the default on the new path, with evidence.
- **Acceptance:** Parent-Level Acceptance 1 and 4 to 6, through the frame loop with real sinks.
- **Edges:** blocked-by: G, O, R; external: `N4` closed. Blocks: `N7`, and `C2`'s compositor.
- **Contracts:** X3. **Required:** yes. **Status:** not-dispatched.

## Cross-Child Contracts

- **X1, the function.** Owner F. Binds P, G, O, R and `C2`. A change to it changes the oracle first.
- **X2, the tile record, its canonical form and its key.** Owner F. Binds P, G, R and `C2`.
- **X3, the node's registration, fused forms and requests to `cpp/graph`.** Owner G, through `N3`'s registry (`NX6`). Binds O and S.

**Paths,** requested from the Phase 1 writer: `cpp/render/coverage2d/` and `shaders/coverage2d/` for F, P, G, O and R, with their tests, and `ci/jobs.d/n5.toml`. `cpp/render/overlay2d/` changes only to register the new group. `cpp/render/tier0/` stays untouched as the old path until `N7`.

## Ordering & Dependency Map

F, then P, can start on approval and need no GPU. G.1 follows once the overlay node is on main, and gives the Mac its working form first. G.2 and O then run side by side, R follows G, and S closes the unit after the frame loop. The two `cpp/graph` requests go to `N3` at approval, so they are ready by the time O starts.

## Verification

One architectural read of this document. Each child's PR gets `doperpowers:review-code` at medium, and G and R at high, since a wrong record or key gives a wrong frame with no error. The whole unit is reviewed once at closing. GPU checks run with validation on and print its state.

## Risks & Mitigations

- **Production is slower than the prototype.** Clearing, checked sizes and dispatch cuts all cost something. G.2 is timed on `W-math` first, where fixed costs dominate.
- **Two devices round the composite's `pow` differently.** The encode's thresholds are exact, but the composite still uses the driver's `pow`. If final bytes differ, find the first stage that differs and pin it in the stored and fused paths together.
- **A still edge can jump slightly when another edge enters its pixel,** because the pixel goes from exact area to 64 samples. In a stress case (a black parent edge sliding over still white edges at 1/32 px a frame, 16,512 pixels) the jump was at most 11 codes, once on entry and once on exit. Groups add nothing to it: the same shapes drawn flat give identical output. It belongs to the function as ruled. Today's renderer switches to samples too, for a whole 4 by 4 pixel tile at a time. S checks it in moving clips, and a visible case comes back to this document's writer.

## Deferred / Out of Scope

- **Deferred:** colour per 3D sample, as a separate selectable experiment, if a real frame shows a visible error at a moving 3D edge; growing strokes by range; matching tiles across positions, for pans; float-filtered exact edge tests on Metal.
- **Out of scope:** the compositor itself, gradients, images and filters (`C2`); encoder sessions (`C7`); the scope of the inside-pixel correlation (section 9 item 6a, the owner's, before Phase 2).

## Tracking Map

> **Approved baseline commit:** pending

| Child | Grain | Base SHA | Artifact / PR | Status | Notes |
|---|---|---|---|---|---|
| F | direct | — | — | not-dispatched | |
| P | direct | — | — | not-dispatched | |
| G | direct | — | — | not-dispatched | gates G.1, G.2 |
| O | direct | — | — | not-dispatched | needs request A |
| R | direct | — | — | not-dispatched | |
| S | direct | — | — | not-dispatched | |

## Outcomes & Retrospective

Pending — written after Recomposition verifies Parent-Level Acceptance.

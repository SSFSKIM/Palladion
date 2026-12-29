# N5: the 2D function on the new foundation (2026-12-22)

> **Parent:** `docs/doperpowers/specs/2026-12-11-below-package-design.md`, child `N5` (sections 4.7, 9 item 5, 13 and 14).
> **Consumes:** spike A's findings (`docs/doperpowers/ledgers/2026-12-10-archrev-tier0-native-findings.md`; its section 21 lists the code to port) and the five design ledgers under `docs/doperpowers/ledgers/2026-12-22-n5/`.
> Each child's PR cites this document and its child id. The writer records this document's commit in the Tracking Map when a child is dispatched.

**Status:** approved by the owner on 2026-12-22 at `79a1afc04` ("Approve (Recommended)"), after one independent architectural read whose nine findings are folded in. The question named the dropped Mac fallback and its cost. The owner also moved one earlier limit: GPU work may start before the frame loop is finished, isolated, with nothing user-facing on it ("Start early, isolated (Recommended)"). That option had GPU work begin once the overlay node was on main; later the same day the owner lifted that condition ("Start now on the branch (Recommended)").

## Purpose

Replace today's 2D drawing with the integer function the owner chose on 2026-12-11 ("Replace it (Recommended)"), at its speed ceiling on both machines. When it closes, a 2D frame is drawn straight into its output, an edit redraws only what it touched, the Mac and Linux produce the same pixels, and `N7` can delete the old renderer.

## Parent-Level Acceptance

Shown on the L4 (Vulkan) and the mini (Metal), through the frame loop with real sinks.

1. **One function.** Every supported scene's 2D is drawn by the new function: 2D-only frames and overlays over 3D. No scene changes function when 3D appears. Render-to-texture has no production path yet, so it is shown by a fixture: the same 2D drawn to a texture and read by a resampling test kernel on both devices. The first real use closes with whichever child builds that conversion.
2. **Same bytes everywhere.** The oracle, the CPU executor and the GPU executor give identical tile records and identical `Y5` on both backends. For a 2D-only frame the final output is also identical to the oracle and between the two devices, in each layout, stored and fused, including translucent backgrounds and several shutter steps. For a frame with 3D the comparison between devices ends at `Y5`. The bytes do not change with worker count, frames in flight, retry, dispatch cuts, step splits, or reuse on or off.
3. **Fused equals stored, and fusion really runs.** Each fused output equals `Y5`, then the real composite, then the output kind, bit for bit. On a default job, an eligible frame is shown to have run the whole fused chain: neither intermediate was stored, and the sink received its bytes.
4. **Quality.** `FD15`'s rows pass, no seam shows where edges abut, and every output pixel is written over a poisoned target. Nothing is compared with today's renderer (the owner, 2026-12-24; the parent's 4.1, principle 5).
5. **Entity ids** are the same across executors and backends. Pixels whose id differs from today's are counted and lie among the pixels the tolerance covers.
6. **Speed, reported and not gated (`P1-D8`).** The 2D rows of the parent's section 5, and 4.5's two rows with the fused output, are retaken on this implementation, each with what bounds it, beside spike A's figures. A row below its spike figure is explained.

## Grounding Baseline

Spike A, GPU ms a frame on the L4, timed 2026-12-11, 1080p / 4K:

| Workload | Today as built | New function, full frame | Paint-only frame from kept coverage |
|---|---|---|---|
| `W-math` | 0.69 / 1.03 | 0.334 / 0.677 | 0.054 / 0.174 |
| Heavy illustration | 16.2 / 26.2 | 3.87 / 7.51 | 0.78 / 1.71 (its paint-only file) |
| 60,000 small shapes | 31.3 / not recorded here | 8.11 / 15.68 | 0.72 / 1.39 |

On the mini, the whole render of the heavy illustration ran at 58–62 / 34–37 fps with CPU coverage and GPU composite, against 46 / 22 as built. The new figure is untimed and the old one timed, so this is an indication. On the small shapes the CPU executor costs 16% / 3% more per core than the best builder that keeps today's bytes.

These come from a prototype with its own GPU driver. Nothing here has been measured on `cpp/gpu`. The prototype's files hold strokes already expanded to outlines, so its times leave that work out. Today it is most of the 10 ms a frame that `illustration` spends on one thread listing draws and flattening curves on the L4; see *Strokes* below.

## Design

### The function **[binding — every executor, the cache and `C2` depend on one definition]**

The function is spike A's `G2` as ruled: a 2⁻¹⁰ px grid with an exact integer edge test, 16-pixel tiles, exact area where the prototype's test allows it, 64 samples otherwise, and the two rules on tiny floats. Area needs more than a single edged draw in the pixel: that draw's segments there must also form one open chain, at most eight long and monotone in x or y. A small closed shape or a fine glyph therefore takes samples even when it is alone in the pixel. Its CPU model is the oracle. The definition moves from the spike's notes into the oracle's header, and that text is the reference from then on.

Four things change from the prototype:

- **The result is `Y5`, not RGBA8.** The prototype quantized straight to 8 bits over the background. That is not what the stored chain computes. The function ends at `Y5`'s half-float words, rounded by `N3`'s integer rule, and the composite and #625's encode follow. A fused kernel performs the same rounding and skips only the store. `N3` measured that rounding at under 1% in a bandwidth-bound kernel, not on this function; if a matched run here shows a material cost, or a clip shows banding, the stored and fused definitions change together.
- **No limit on draws per tile.** The prototype fails a frame when more than 512 draws reach one tile. Here such a tile is drawn like any other. The first version gives a frame with a tile that deep to the CPU executor, and its composite must be cut into bounded dispatches too, or be finished on the CPU. A paged GPU route is a later improvement.
- **One transfer function.** The composite calls the driver's `pow` to decode sRGB, and to encode the background under translucent 2D, so Metal and Vulkan could end one code apart. The composite also divides when it closes a run of equal shutter steps, and Vulkan lets a divide be slightly off. N5 pins the transfer in both directions and those quotients in its own arithmetic, in the stored and fused paths together, and reports what it costs. Vulkan does not promise round-to-nearest even for add and multiply unless a shader declares it, which ours do not, so equality is held by a check on each device against the CPU, in the gate. `engine.composite` is this team's code; for frames with 3D the change is a small row of its own, with a count of changed pixels.
- **No contraction,** in every kernel, because fusion requires it.

**The last map.** A draw's last map, for a fill's path and a stroke's finished outline alike, is `M·(p − a) + b` in binary32, the subtraction first. `a` is a point of the path's own space near the middle of the view; `b` is `a`'s image, computed in binary64 and narrowed once. Where neither coordinate of the plain translation is beyond 4,096 px, or the map is too nearly flat or its scale too extreme for such a point to help, `a` is 0 and `b` is the plain translation, so the bytes there are those of the plain map. `a` and `b` depend on the draw's map and the view's size only, so two draws under one map still share edges exactly. This is rule 5a of the below-package design (section 4.3), and it is for deep zooms: by calculation, not yet with the engine, a point there can jump by up to 0.03 px at 1080p and 0.07 px at 4K between two frames of a slow zoom with the plain map, today's renderer included, and by at most 0.0004 and 0.001 px with this one. `coverage2d/last_map.h` is the one definition.

**Transparent draws.** A draw whose alpha times opacity (in binary32) is 0 keeps its draw index and its paint slot. Its path is never read, looked up or checked, so a missing or malformed path there is not an error. Its colour and opacity are still checked.

**Strokes.** A stroke enters the function as the non-zero fill of its outline, and the outline does not depend on where the draw is. It is built from the path under the linear part of the draw's map, at the output scale, with the stroke's width, style and the flattening tolerance; the translation is applied to the finished outline, as a fill's transform is. Where the path curves, the outline keeps what each side is: the line at half the width beside a cubic of the path. The front passes cut a side into chords after the last map, from the cubic's control points, half the width and the number of chords (`coverage2d/stroke_sides.h`, one text for the kernels and the processor). A cubic is halved until equal steps of its parameter serve: in n steps a chord lies off by at most (0.75 D + r D² / (2 h²)) / n², where D is the largest second difference of the control points, r half the width and h the least way that one of their three legs goes from end to end, and n is the least that keeps this within the tolerance. Inner ends move out as a curve's do (below). A side that lies beyond one edge of the view is one chord. Joins, caps and cusps are lines, and so is a bend that turns within about 0.9 of half the width, and all of a stroke whose width varies. Soft pictures and drawings on planes, which are not drawn by a step, take the outline with quadratics fitted within a fifth of the tolerance. Which subpaths close is decided per frame by the pinned Manim's test on their end points in scene units, and is an input of the outline. A closing subpath's last point, and any control point of its last curve as near, moves onto its first when they are at most 1/256 px apart in each axis under that linear part.

**Curves.** A curve is drawn as equal steps of its parameter, as many as its second difference needs for 0.025 px (`kCurveTolerance`; Tier 0 and the cells of kept layers and soft pictures take 0.05). A chord between two points of a curve lies on its inner side, so at 0.05 px chords between points of it put an edge up to 0.03 px too far in along all its length: 4 to 7 codes where the contrast is full. The inner ends are therefore moved out against the second difference, by what makes the area between the curve and its chords nothing; the first and the last point stay. An edge then wavers about its curve by 0.012 px at a tolerance of 0.05, and its mean place is right within 0.0002 px. This costs no chord and keeps the bounds: an end stays in the hull of the control points, and a chord is a sum of their differences with weights that are not negative. Tier 0 keeps its chords, and so its bytes. Twice the tolerance doubles a frame's error for a quarter fewer chords; half of it, as now, leaves only the error of the samples, for 1.2 to 1.4 times the chords and at most 0.09 ms of a 4K frame on an L4 ([measured](../ledgers/2026-12-24-speed-kept-back-for-old-pictures.md), section 6).

For a draw in view, the 2D camera's map is left out in the same way when it is a uniform scale k, with or without rotation, and the stroke scale equals k. The flattening tolerance and the 1/256 px closing distance are then both divided by the smallest power of √2 not below k.

The outline is always built this way, kept or not, so reuse cannot change a picture.

The reason is a count over every changed frame at 1080p, weighted by outline points. Between one changed frame and the next, 98.6% of `illustration`'s outlines repeat under this rule, 55%, 48% and 36% of those in `linearity`, `projectile` and `recap`, and 96% (against 46% with only the position left out) in a small example whose camera zooms. An earlier count of `illustration`, weighted by path size, found 16% repeating when every input, position included, had to match. Without a zoom the camera rule adds no points; an artificial zoom of a dense frame added 8%. Leaving out an object's own whole transform as well gained at most 4 points of reuse for 3 to 16% more points, so it stays in.

### The tile record **[binding — it joins the two executors, carries reuse, and is what `C2` extends]**

Version 2, in 32-bit words: the entry count (full width); a flags word; the complex-pixel block when two or more entries are edged; the entries in paint order; one extension word per entry when the flag says so; then the prototype's chunks. Offsets are local to the record.

- It holds no colour. Paint always comes from the frame being drawn. The one fact about paint it keeps is which solids were opaque, because that decides the cut.
- Two executors are compared by the canonical form of a tile's record. Storage layout is private and is never compared, hashed or written to disk.
- The 128-bit key covers values only, at one tile position.
- The extension words are reserved for clips and groups. A plain tile pays one flags word for that.
- **Group masks live in a separate store.** A child pixel that one edged draw touches holds an area, but needs a 64-sample mask if a parent edge or clip meets it. Those masks are keyed by the child tile's own geometry (its 128-bit key), never by what the parent asks for, so an edit to the parent does not invalidate the child. Equal records are not enough for a match: a strip on the left of a pixel and one on the right can have equal area and different samples. The store is built only for tiles that need it, and then holds a mask for every simple touched pixel in the tile.

### Which executor runs

- **L4:** the GPU executor draws the whole frame. The CPU executor may also take frames where that raises throughput. The prototype gained 13–27% on three of four heavy rows and about 1% on the fourth.
- **Mac:** the CPU executor computes coverage and the GPU composites. The GPU executor in full is 2.4–3.6 times slower there even without exact arithmetic.
- **Any device:** a frame that cannot meet the GPU's dispatch bounds is given to the CPU executor before it is recorded. The choice covers the whole route: it turns off any fused form that would bypass it, and the GPU composite that follows must also fit its bounds. The bytes are the same, so this changes speed only. Today a dispatch over the hard bound fails the job, so the check has to come first.
- **No second function on the Mac.** The parent allowed a fallback to today's builder on the Mac if the CPU form proved too slow. This design drops it: it would keep two 2D functions alive, break equality between the backends and leave `N7` unable to remove the old one. The known cost is the small-shapes row above, which `P` works on and reports.

### Reuse **[binding: the first three rules — a wrong tile under a correct frame key would be cached for good]**

Of finished coverage, one thing is kept: the records of a completed frame that the plan names and pins. There is no second cache of finished tiles. Stroke outlines are kept apart from this, by the CPU executor, because they are an input to coverage and depend on neither the frame nor the tile.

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

- 90 to 95% of 16-pixel tiles are empty in the three animated videos of the count under Ordering, and 44% in `illustration`. What an empty tile costs, in the composite and in the output write, may therefore decide the time of an ordinary frame, so G and O time it as a row of its own.

### Outputs

`engine.overlay2d` keeps its kind and both ports. The new function registers as its own identity group beside today's.

- **With 3D, or for a second reader:** `Y5` stored as today. Colour per 3D sample is not added. It would replace full-area colour with four points, change 2D edges on the frame where 3D appears, and double the bytes.
- **Fused:** RGBA8, NV12 planes and tightly packed NV12, with ids on request. Packed NV12 fuses where the padded width divides by 4; other widths use the stored path.
- **The L4's hardware encoder takes a third layout,** a pitched buffer that #625's surface does not cover and whose chroma sum can differ by one code. Its fused form waits for `N4`'s fourth milestone and is checked against its own stored path.
- **A fused chain runs only where the overlay is not being saved.** The loop today publishes a reusable overlay on a miss, which keeps the chain from running at all. The loop's rule for when to publish and when to keep is therefore a dependency of O.

**Requests to `N3` and `N4`,** answered by both on 2026-12-22:

| Request | Answer | Until then |
|---|---|---|
| A. A fused form that applies only when a given input is absent (the 3D view) | `N3` builds it after its view-region change. A fused form that never reads an input that is present is also refused by name | single-step 2D frames use the stored path |
| B. A chain over shutter steps that ends in an output | accepted, measured first: composite to output, fused over stored `Y5`, needs no request, and B holds every step's coverage at once | multi-step frames store the picture |
| C. A choice of executor per frame, made before sizing | `N3` builds one callback, "do you fit this frame?", on implementations and fused forms. Members that don't fit are dropped, and a frame nothing fits is refused by name | a conservative choice for the whole job |
| D. A private store for kept coverage | needed, form open; `N3` designs it with G before R's GPU half | on the Mac R keeps the CPU executor's records in host memory, with no graph change; elsewhere frames are drawn fresh |
| E. Exact stream sizes from a worker's prepared result | already possible: build the coverage in `sizes`, keep it in the frame's data, copy it out once | nothing to wait for |
| F. The loop's publish-or-keep rule | the loop builds it: an overlay a fused form could skip is kept, unless another frame already described wants it. An edit that repeats an unchanged 2D-only frame then redraws it, a case R covers | fusion rarely runs |

For C, this unit supplies an answer conservative enough that the GPU never discovers a tile too deep, and three members in order: the GPU executor, CPU coverage with GPU composite, and all CPU. Giving frames to the CPU for throughput on the L4 is not part of C; it waits for a measurement.

### Groups and clips: what `C2` can build on

Measured on the CPU model with `W-illus`'s real layers, one frame, against the exact result with no fragment limit, 1080p / 4K:

| How a group enters its parent | Packed MB, index included | Pixels wrong | Worst, in codes |
|---|---|---|---|
| Fragments at every complex pixel | 192.3 / 749.2 | 109 / 74 | 7 / 8 |
| Fragments only where they can matter | 186.7 / 736.7 | 109 / 75 | 7 / 8 |
| One colour per pixel | 183.3 / 732.0 | 2,665 / 2,576 | 35 / 36 |

On a fixture of abutting shapes, the third form gets 94,644 pixels wrong by up to 83 codes; the first two give the exact output.

**The first is chosen.** The second saves under 3% and makes a child's pass depend on its parent. The third saves 2 to 5% on the illustration and brings back seams at shared edges. So the parent's question, whether a group's edge must stay free of seams, has a cheap answer in storage: yes. No GPU time has been measured for any of the three. `C2` builds the compositor. N5 supplies the function, the record and these costs.

## Children

### F: the function, its oracle and its checks — direct

- **Purpose:** one production definition that everything else is compared with.
- **Acceptance:** the oracle builds in the production tree with no dependency on `spikes/` or `cpp/rhi`. At the prototype's inputs it reproduces the prototype's recorded frame hashes before the changes above are applied. It then emits record version 2 and `Y5`, and carries it through the pinned transfer and #625's encode arithmetic on the CPU (taken from its frozen head; O checks it against the landed chain). A tile reached by more than 512 draws renders correctly. A pixel touched by one draw that fails the area test still takes samples after the change to `Y5`. Two tiles with equal records and different masks get different keys. The `FD15` fixtures, the seam fixture, deep zoom, tiny floats and the key's altered-frame tests run in the gate, and each is shown to fail when the rule it covers is broken.
- **Edges:** blocked-by: — ; blocks: P, G, R.
- **Contracts:** X1, X2. **Required:** yes. **Status:** landed.

### P: the CPU executor — direct

- **Purpose:** the Mac's coverage builder, and the member that can run any frame.
- **Acceptance:** equals the oracle on every frame of the corpus, at one thread and many, on ARM and x86. It also finishes a frame to `Y5` without the GPU, as the last member that always fits. It reads `N1`'s frame description, not a display list. Cost per core and at full width is reported against the prototype on all three workloads, with the small-shapes gap on ARM worked on and explained. The longest uninterrupted stretch of a heavy frame's coverage build is measured, because an edit waits behind it in the worker pool, and is cut if it could be felt.
- **Stroke outlines** follow as a second change after the executor. They sit in one bounded store that all workers share, named by content alone (path, style, width, tolerance, linear part, closed subpaths) and never by worker or frame, and lookups take no lock. A kept outline equals a fresh one byte for byte, the largest pixel difference from today's renderer is reported over the 18 example scenes and the four videos, and the time saved is shown on `illustration`. G.2 takes the same outlines, each as a path of its own, so they can stay in GPU memory while a frame sends only a map per draw.
- **Edges:** blocked-by: F; blocks: G.1.
- **Contracts:** X1, X2. **Required:** yes. **Status:** landed.

### G: the GPU executor and the node — direct

- **Purpose:** the function on both GPUs, behind `engine.overlay2d`.
- **Acceptance:** *G.1:* the GPU composites the CPU executor's records into `Y5` on both backends, equal to the oracle. *G.2:* the full GPU executor equals the oracle on both. Both hold under forced retries, the finest dispatch cuts and stepped recording. A frame with one very deep tile, run through the loop, is shown to take the CPU route, to stay within the dispatch bounds and to equal the oracle. Every pass declares a cost that `N3`'s rules accept, and its kernel writes the figure it promised beside the one it found, so a promise that was too low is seen. Vulkan has no dispatch limit today, so G measures one on the L4 and gives it to `N3` before it relies on the deep-tile route. The standing compare arm runs every member of the group.
- **Edges:** blocked-by: F, P (G.1); external: `N4`'s overlay node (#535), in G's branch to start and on main for G's own PR. The owner allows G to be built and tested alone, on its branch, before the loop is finished. Until then no preset selects the new group and no user render reaches it. G closes only after `N2`, `N3` and `N4`'s loop, and request C, because its deep-tile check runs through the loop. Blocks: O, R, S.
- **Contracts:** X1, X2, X3. **Required:** yes. **Status:** in-flight.

### O: fused outputs — direct

- **Purpose:** draw a 2D frame straight into what the encoder or file takes.
- **Acceptance:** Parent-Level Acceptance 3, and the poison check in 4, for RGBA8 and both NV12 layouts through their real sinks, with and without ids, odd sizes included. Controls cover an overlay that is saved, one that is read from the store, and one with a second reader. Three more gates close separately: *O.steps*, multi-step frames, once request B exists; *O.nvenc*, the pitched layout, once `N4`'s fourth milestone defines it; *O.kernel*, a pointwise package kernel inside the fused output giving the same bytes as its separate form on both backends, once `N6` has a loadable test kernel. S needs O.nvenc and O.kernel.
- **Edges:** blocked-by: G.1; external: requests A and F, #625 on main, `N4`'s fourth milestone (O.nvenc), `N6`'s test kernel (O.kernel). Blocks: S.
- **Contracts:** X3. **Required:** yes; O.steps is conditional on request B. **Status:** in-flight.

### R: reuse across frames — direct

- **Purpose:** an edit costs what it changed.
- **Acceptance:** Parent-Level Acceptance 2 with reuse on, off and evicted by force, each arm showing nonzero hits where it claims them. Inserted, removed, reordered, faded-to-zero and newly opaque draws are covered by altered-frame tests that fail when the guard is bypassed. The early skip on the CPU is a conditional gate, decided by one paired run on the Mac.
- **Edges:** blocked-by: G.1 for the Mac's half, which keeps records in host memory; G.2 and request D for the GPU half. Blocks: S.
- **Contracts:** X1, X2. **Required:** yes; the early skip is conditional. **Status:** in-flight.

### S: the switch and the rows — direct

- **Purpose:** make the new function the default on the new path, with evidence.
- **Acceptance:** Parent-Level Acceptance 1 and 4 to 6, through the frame loop with real sinks.
- **Edges:** blocked-by: G, O, R; external: `N4` closed. Blocks: `N7`, and `C2`'s compositor.
- **Contracts:** X3. **Required:** yes. **Status:** in-flight.

## Cross-Child Contracts

- **X1, the function.** Owner F. Binds P, G, O, R and `C2`. A change to it changes the oracle first.
- **X2, the tile record, its canonical form and its key.** Owner F. Binds P, G, R and `C2`.
- **X3, the node's registration, fused forms and requests to `cpp/graph`.** Owner G, through `N3`'s registry (`NX6`). Binds O and S.

**Paths,** requested from the Phase 1 writer: `cpp/render/coverage2d/` and `shaders/coverage2d/` for F, P, G, O and R, with their tests, and `ci/jobs.d/n5.toml`. `cpp/render/overlay2d/` changes only to register the new group, and `cpp/render/regions/` for the pinned transfer. `cpp/render/tier0/` stays untouched as the old path until `N7`.

## Ordering & Dependency Map

F, then P, start on approval. They need no GPU and nothing unfinished: P reads `N1`'s frame description, which is on main. G starts on its branch, which carries `N4`'s overlay node ahead of main, isolated until the loop is finished. G.1 comes first, because it gives the Mac its working form. G.2, O and R's CPU half then run side by side, R's GPU half is decided from G.2's timings, and S closes the unit.

R's CPU half goes this early because of a count over four videos (1080p, 16-pixel tiles, one step, the 4,475 frames that differ from the one before). Tiles whose geometry already existed one frame back hold 78%, 84% and 96% of the `segments × tiles` work on `linearity`, `recap` and `projectile`, and 14% on `illustration`. Looking four frames back costs at most 2.3 points against one frame back, so frames can still be drawn in parallel. These are shares of counted work, not times. On the L4 the same three videos are small frames whose coverage may already be cheap, so the GPU half is built only if G.2's timings on them show a gain after the cost of the lookup. `illustration` needs a fast fresh path whatever R does. The requests to `N3` and `N4` are answered; none blocks G from starting.

## Verification

One architectural read of this document. Each child's PR gets `doperpowers:review-code` at medium, and G and R at high, since a wrong record or key gives a wrong frame with no error. The whole unit is reviewed once at closing. GPU checks run with validation on and print its state.

## Risks & Mitigations

- **Production is slower than the prototype.** Clearing, checked sizes and dispatch cuts all cost something. G.2 is timed on `W-math` first, where fixed costs dominate.
- **The pinned transfer could cost speed** on the composite, which every 3D frame also uses. It is timed there before it replaces the driver's `pow` for frames with 3D.
- **A still edge can jump slightly when another edge enters its pixel,** because the pixel goes from exact area to 64 samples. In a stress case (a black parent edge sliding over still white edges at 1/32 px a frame, 16,512 pixels) the jump was at most 11 codes, once on entry and once on exit. Groups add nothing to it: the same shapes drawn flat give identical output. It belongs to the function as ruled. Today's renderer switches to samples too, for a whole 4 by 4 pixel tile at a time. S checks it in moving clips, and a visible case comes back to this document's writer.

## Deferred / Out of Scope

- **Deferred:** colour per 3D sample, as a separate selectable experiment, if a real frame shows a visible error at a moving 3D edge; growing strokes by range; matching tiles across positions, for pans; float-filtered exact edge tests on Metal; a paged GPU route for very deep tiles.
- **Out of scope:** the compositor itself, gradients, images and filters (`C2`); encoder sessions (`C7`); the scope of the inside-pixel correlation (section 9 item 6a, the owner's, before Phase 2).

## Next Steps, Not Started

Written on 2026-12-28, when the owner paused new work for a review of the roadmap. Nothing here is begun; each item names what is known and the first step.

- **Reuse between frames on the GPU (R's second half).** First ask which films would gain: a moving camera, or grain drawn anew in every frame, leaves nothing to copy.
  - *Known:* the shares of repeated work under Ordering above. On the CPU today, reuse makes the coverage of single frames about 5 times cheaper on `linearity`, 16 on `projectile` and 13 on `recap`, and saves nothing on `illustration`.
  - *Known of `orbits`,* a film with kept layers, on an L4: two of its three overlay steps are laid out anew on the processor in every frame, 1.06 ms a frame at 1080p and 2.77 at 4K, of 4.5 and 6.4 ms for putting the whole frame together. The work is in `FrameData::lay_out`; `fits` of the front passes is only the first to ask for it. Whether it holds the film's rate was not known when this was written.
  - *First step:* time these five films with kept layers on, the overlay's passes on the GPU and the layout on the processor side by side. Build only for the part that a film waits for.
- **Opaque tiles in steps of solid colours only.** A tile whose pixels are all opaque is stored at 8 bytes a pixel, else at 16. A step without paints or groups never names one, so all its tiles with edges take 16 (`opaqueTile` in `coverage2d_fine_common.slang` and `coverage2d_compose.slang`, `C_UNNAMED` in `src/bin.cpp`).
  - *Known:* `raindrop` stores about 61 MB a new 4K frame, all of it at 16 bytes, so at most about 30 MB less would be written and as much less read back.
  - *Measured:* leaving out all storing and reading back takes `raindrop` from 2.64 to 2.38 ms a new 4K frame on an L4, about 10% (child O's trial, one quiet lap). By the bytes about half of that is the gain here; that half is reckoned, not measured.
  - *First step:* build it after `c2/levels-54` and time `raindrop` before and after. Both executors change together, because the record is one.
- **A very deep tile on Metal, cut along its depth.** Needed only if the timing of real deep tiles on a Mac comes near the ceiling for one dispatch.
  - *Form agreed with N3:* a pass of its own whose axis is the depth. Its state is 36 bytes a simple and 164 a complex pixel for each open level, and 8 more; a read-and-write slot for that state orders the chunks. N3 adds units at which a chunk must end.

- **The front passes' prices on a Mac.** They lie about a fifth above each kernel's least time, where the graph's other careful prices are twice the median. So these passes are refused above 25 ms a dispatch (`too_long`, and the `fits` of steps, pictures and cards), also once the ceiling for prices that claim that margin is 150 ms (`c12/n3-mac-prices`).
  - *First step:* read which frames `front_too_long` names in the results of #1200, and whether the GPU would draw them sooner than the processor. Only if so, fit the table in `front_cost.cpp` again at twice the median and let it make the claim.

## Tracking Map

> **Approved baseline commit:** `79a1afc04`

| Child | Grain | Base SHA | Artifact / PR | Status | What is on `main`, and what is left (2026-12-28) |
|---|---|---|---|---|---|
| F | direct | `79a1afc04` | #642, #669, #811, #814 | landed | The function, its oracle and checks; paints, groups, clips and masks came with `C2`. |
| P | direct | `79a1afc04` | #645, #660, #675, #683, #690, #691, #786, #927 | landed | Records on the CPU, with outlines and path preparation shared between frames. *Left:* only the oracle finishes a frame to `Y5` without the GPU, so the member that always fits is not there; the smooth sides of strokes are cut on the GPU in #1104 (open). |
| G | direct | `373deabaa` | #650, #692, #774, #764, #824, #839, #845, #904, #930 | in-flight | *G.1* on both devices. *G.2* on Vulkan, where it draws every 2D step. *Left:* a Mac's whole frames (the timing program is #1200, not run yet), which the CPU still covers (the front passes run on Metal for cards and layers from the 54th landing on); a very deep tile's bound on Metal. |
| O | direct | — | #704, #709 (the loop's) | in-flight | The composite and the output are one pass for a sharp frame, on both devices and in every layout, the L4 encoder's included. The overlay stores pixels only in tiles with edges, and that pass reads them back; an empty or flat tile is one value. Laying tiles straight into the output is not built: at 4K on an L4 it could win at most about 6% of a new frame's GPU time on `painted` and `illustration`, nothing on `linearity`, and about 10% on `raindrop`, half of which the opaque form below would bring alone (one lap of 60 frames on a shared card; `trial/n5-output-tiles`, page `cpp/render/source/tests/trial/README.md`). *Left:* blurred frames; `O.kernel`. |
| R | direct | — | #683, #690, #780; kept layers: #907, #933, #954, #975, #978, #1041, #1064 | in-flight | On the CPU, tiles and segments are copied from a recent frame; the encoder's strips are named by changed rows. [Kept layers](2026-12-23-n5-kept-layers-design.md), a product of their own, serve what slides or grows in 1080p masters on Vulkan (4K: #1101, open). *Left:* the GPU half, not started (Next Steps). |
| S | direct | — | #764, #794 | in-flight | The function draws the 2D of all that the frame loop draws, on both devices, unless the old one is asked for. *Left:* the parent's 2D rows and 4.5's two rows with the fused output, retaken here; Parent-Level Acceptance shown as a whole. Closes after G and O. |

## Outcomes & Retrospective

Pending — written after Recomposition verifies Parent-Level Acceptance.

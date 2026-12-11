# G2 — Tier 0 (2D rasteriser) as built: ground map for the clean-sheet redesign

Repository the repository root, `main` at 22eb45f9 (2026-12-10). Read-only survey.
Paths are repo-relative unless absolute. **[inferred]** marks what I concluded rather than read;
everything else is read from the cited line. Where code and a document disagree, the code is stated
and the disagreement flagged.

---

## 0. One-paragraph picture

Per frame, on the CPU: the snapshot's overlay section becomes one display list per overlay step
(PathData parsed, strokes expanded to fills); each list is flattened to line segments at 0.05 px,
bucketed into 4-px strip rows, and each row is swept in 4x4 tiles that emit 2-word commands
(`FILL`, `MASK` = 64-sample mask per pixel, `ALPHA` = analytic byte + 4 point bits per pixel) into
wide tiles of 64x4 px. The buffers are packed into one word array, memcpy'd to a staging buffer and
copied to the GPU, where one compute pass (two dispatches per step: "simple" and "complex" wide tiles,
one thread per pixel) composites every command of the pixel's wide tile in paint order and writes Y5:
16 bytes per pixel per step (colour+alpha as 4 halves, `b_s` at the 4 standard MSAA positions as 4
halves), plus an optional entity buffer. Nothing in this chain is cached across frames except
allocations. Solid paints, one isolation group, source-over only: no layers, clips, gradients, images,
filters or blend modes exist in production.

---

## 1. The pipeline as built, stage by stage

### 1.0 Driver: `FrameRenderer::submit` — `cpp/render/frame/src/frame.cpp:600-697`

- Runs on the caller's thread (the daemon's recording thread **[inferred from frame.h usage]**),
  synchronously, before the frame takes its slot: `validate_snapshot` (`:608`), Tier-1 `prepare`
  (`:629`), then `overlay_lists` (`:640`), then `builder.build` once per overlay step **in a serial
  loop** (`:648-652`; each build is itself parallel on the pool), then `overlay.check` (`:662`).
- Only after that it acquires the slot (`:671`), opens the encoder, and `overlay.record` uploads and
  records the resolve (`:678`), then records Tier 1 + composite (`:693`).
- `tier0::Config` is filled with `mode` only (`:645-646`); **`wide_w` is never set, so production
  always uses the default 64** (`cpp/render/tier0/include/palladion/render/tier0/strips.h:107`) on
  every backend. S1/C2's advice of 8 px on Apple (S1 findings `:15-16`, phase-1 spec C2 design
  inheritance) is not applied in the frame pipeline. Thread count is the preset's
  `Tuning.worker_threads` (`frame.cpp:282-291`, `cpp/ir/schema/preset.fbs:38`); `tier0_mode` is an
  output-affecting preset setting (`preset.fbs:25`).
- Overlap: build of frame f+1 can overlap GPU work of frame f, because the build precedes
  `frame_slots.acquire()` **[inferred]**; S1 measured "pipelined" rates on that basis.

### 1.1 Snapshot overlay section -> display lists — `cpp/render/tier0/src/overlay.cpp:80-166`

Input (contract Y3, `cpp/ir/schema/snapshot.fbs:164-239`): `OverlaySection.steps[]` (1 step when every
shutter step is equal, FD6; else the preset's n steps), each `OverlayStep.draws[]` of `Draw2D`:
geometry = `PathGeometry{hash}` (a PathData resource of the package) or `InlinePath{verbs, Vec2f
points}` (evaluated for the frame: plots, trimmed/dashed paths); `transform` (Affine2f, path-local ->
frame units, origin centre, +Y up); `fill_rule`; optional `Stroke{width, join, cap, miter_limit}`;
`paint` union with only `SolidPaint{color}` (`:179`); `opacity`; `entity`; optional `scene_map`.

Work, single-threaded:
- View map `x_px = s x + W/2, y_px = H/2 - s y` with `s = width / frame_size.x` (`:92-93`).
- PathData: FlatBuffer **verified and parsed into `curve::Path` (float64 -> float32) every frame**;
  deduplicated by hash only within the frame (`:94`, `:115-124`, `path_data` `:34-47`).
- Colour: premultiplied, opacity folded: `(r a', g a', b a', a')`, `a' = alpha * opacity` (`:139-140`).
- Stroke: the local path is transformed to pixels, then `curve::stroke_draw` expands it to a NonZero
  fill outline at `tolerance` = `kFlattenTolerance` (0.05 px) (`:142-156`; `cpp/curve/include/palladion/curve/stroke.h:1-75`).
  The coincident-ends test (K5.c) reads scene units via `curve::scene_map` (`cpp/curve/include/palladion/curve/scene_map.h:20-23`).
- Output: `OverlayLists{deque<curve::Path> paths, vector<DisplayList> steps}` (`overlay.h:36-45`);
  `DisplayList{width, height, draws[]}`, `Draw{const Path*, Affine to_px, float color[4] premult sRGB,
  FillRule, entity}` (`display_list.h:17-29`).
- Cost reported: overlay build 1.19 ms (600 stroke draws, 2,370 verbs) and 3.0 ms (3,600 verbs; strokes
  2.26 ms of it) at 1080p on palladion-cpu (K5 report `ledgers/2026-12-05-p1-c1-k5-report.md:180`).

### 1.2 Strip build — `cpp/render/tier0/src/strips.cpp` (format in `strips.h:1-130`)

`StripBuilder::build` (`strips.cpp:599-677`), phases:

| Phase | Where | Lines | What |
|---|---|---|---|
| prepare | calling thread | `:563-597` | validate draws; drop alpha-0 or empty; one `Paint` per visible draw (`flags` opaque iff `a == 1`; colour with -0 -> +0; `fixed[4] = to_fixed(color)` 2^-24); refuse > 65,536 visible draws (`:581-582`) |
| A flatten | pool, parallel over draws | `:162-171` | `curve::flatten(path, transform, 0.05, segs, {bbox, view=[-1, WA+1]x[-1, HA+1], contours})` |
| bucket | pool over draws, then serial | `:173-211` | per draw a CSR of segment indices per 4-px strip row (counting pass + fill pass); then **serial** `row_items[R]` lists (`:207-210`) |
| B rows | pool, parallel over strip rows (`HA/4` items) | `:517-560`, `:631` | per row: pass 1 `make_pieces` for each draw crossing the row (cut each segment into per-pixel-row pieces) and count, per 4x4 tile, how many draws have edges there (`counts`, saturating u8); pass 2, in paint order, `sweep<4>` or `sweep<32>` per draw and `emit_spans` into per-wide-tile command vectors; then per wide tile an entry with its complex bitmask |
| C assemble | serial prefix sums, pool copy, serial list build | `:633-671` | concatenate rows into `commands`/`data`; tile table; `simple`/`complex` wide-tile index lists |

Timing fields `StripStats{flatten_ms, rows_ms, assemble_ms, total_ms}` (`strips.h:78-85`); note
`flatten_ms` includes `prepare`, and `rows_ms` includes bucketing (`strips.cpp:608-676`).

**Sweep (`sweep<P>`, `strips.cpp:319-499`).** Per draw per row: winding deltas (one per non-horizontal
piece, at column `j1+1`, stable-sorted by column `:334`) and a sorted (tile, piece) list. Left to right
over touched 4x4 tiles: gaps between touched tiles become `FILL` spans if the winding there is
uniformly inside (`gap_filled` `:349-361`; non-uniform counted as `gap_violations`). In a touched tile:
- masked tile (`tmask`, `:386-387`) — 4x4 grid of bit-sliced counters seeded from the running counters,
  each piece adds `lt_bits(t, j) & range_mask(k0,k1)` per pixel column (`:394-405`); all-full tile ->
  `FILL`; non-empty -> `MASK` (16 px x 2 words);
- analytic tile (`:428-490`) — float exact area per pixel (`area_right`) plus 4-position counters
  (`W4`), packed into per-column words; full -> `FILL`, non-empty -> `ALPHA`.
Adjacent compatible spans merge (`push_span` `:362-372`); `emit_spans` splits spans at wide-tile
boundaries and writes 2-word commands (`:501-515`).

**Strip buffer format (internal to Tier 0; `strips.h:16-35`, `:87-99`):**
- `tiles`: 4 u32 per wide tile (`wide_w` x 4 px, row-major over all wide tiles, *every* wide tile
  present): first command index, command count, data base, complex-4x4 bitmask.
- `commands`: 2 u32 each, paint order. Word 0 = `op (0-3) | x0 (4-9) | x1 incl (10-15) | paint (16-31)`;
  word 1 = data offset (0 for FILL). Ops: `FILL 1`, `MASK 2`, `ALPHA 3`; ops >= 4 and non-solid
  paint kinds reserved for C2 (`strips.h:29-30`, `:62`).
- `data`: MASK = per column c, row r: 2 words at `off + (c*4+r)*2` (64-bit mask, bit k = pattern sample
  k); ALPHA = per column 2 words: 4 coverage bytes (row r in byte r, `round(cov*255)`), then 16 point
  bits (row r in bits 4r..4r+3, bit 4r+i = 3D position i).
- `paints`: 48 B each, std430: `flags` (kind 0-7, `kPaintOpaque` bit 8), `entity`, 2 reserved, `float
  color[4]`, `uint fixed[4]` (`strips.h:68-76`).
- `simple`, `complex`: ascending wide-tile indices; a wide tile is complex if any of its 4x4 tiles holds
  edges of >= 2 draws (`strips.cpp:551-558`, `:666-668`). Every wide tile is in exactly one list,
  including empty ones (`:668`).
- Bytes differ by `wide_w`; resolved output does not (`strips.h:103-107`).

### 1.3 Upload — `cpp/render/tier0/src/gpu_resolve.cpp:234-283`

On the recording thread: every step's `tiles, commands, data, simple, complex` are **copied** into
one `words_host` vector and paints into `paints_host` (`:244-272`), a 64-B uniform record per step
at a 256-B stride (`StepUniforms` `:90-95`); then `dev.writeBuffer` for words, paints, uniforms
(`:281-283`). Vulkan `writeBuffer` memcpys into a staging ring and queues a GPU copy
(`cpp/rhi/src/vulkan/device_vk.cpp:2171-2185`); Metal writes shared memory directly when nothing is in
flight, else stages and blits (`cpp/rhi/src/metal/device_mtl.mm:1750-1766`). So the CPU touches strip
bytes at least three times (row buffers -> assembled vectors -> `words_host` -> staging) **[inferred
count]**. Buffers per slot grow to powers of two and persist (`:189-197`). The copy queue is never
used by Tier 0 (K5 report `:135`). Uniform block per step: `tiles_x, wide_w, width, height, tile_base,
cmd_base, data_base, paint_base, simple_base, simple_n, complex_base, complex_n, sample_bits, out_base,
pad, pad` (`shaders/tier0/tier0_resolve_common.slang:43-50`).

### 1.4 GPU resolve — `shaders/tier0/tier0_resolve_common.slang`, `gpu_resolve.cpp:298-326`

- One compute pass; per step two dispatches (`resolve_simple` over `simple`, `resolve_complex` over
  `complex`), 256 threads/group, `256 / (wide_w*4)` wide tiles per group, one thread per pixel
  (`gpu_resolve.cpp:311-324`; `slang:212-225`). Entity variants from a second module, only at step 0
  when requested (`tier0_resolve_entity.slang`).
- Each thread walks **all commands of its wide tile** and skips those whose `[x0,x1]` misses its column
  (`slang:275-277`). At `wide_w == 64` commands + paints are staged in groupshared memory in chunks of
  64 (`:314-325`); otherwise read from global memory.
- Simple pixel (its 4x4 tile is not complex): float `fc = opaque && cov >= 1 ? c*cov : over(fc, c*cov)`
  (`:280-282`), `cov` = popc/64 for MASK, byte/255 for ALPHA, 1 for FILL.
- Complex pixel: up to `KF = 6` fragments (64-bit sample mask + fixed-point colour); a MASK splits
  fragments, an opaque MASK replaces covered samples (reusing an equal-colour fragment), overflow merges
  into the nearest colour (distance at 2^-14, lowest index on ties) (`:118-203`); result is the
  sample-weighted mean `(sum + 32) >> 6` (`:198-202`).
- Every pixel: transmittance at the 4 positions `t_k *= (1 - a)` for draws whose point bit is set
  (`a` = paint alpha, not coverage), entity = last draw with bit 0 and `a > 0` (`:84-93`).
- Store: `uint4` of halves via the device cast (`half.slang:10-18`, PackHalf2x16 on SPIR-V,
  `f32tof16` on Metal) (`:227-235`). Every pixel of every wide tile is written.

### 1.5 Output Y5 — `cpp/render/tier0/include/palladion/render/tier0/gpu_resolve.h:1-64`

- One storage buffer, `steps * W * H` records of 16 B, record `(s*H + y)*W + x`, row 0 at top:
  word0 `r | g<<16`, word1 `b | a<<16` (premultiplied, sRGB-encoded), word2 `b0 | b1<<16`, word3
  `b2 | b3<<16`, halves; `b_i` at standard 4x positions i = 0 (0.375, 0.125), 1 (0.875, 0.375),
  2 (0.125, 0.625), 3 (0.625, 0.875) (`:23-40`).
- Optional entity buffer `W*H` u32 from step 0 (`:41-46`). Empty overlay -> `steps = 0`, no buffer
  (`:8-12`). Strips for non-standard sample order refused (`:14-16`). Larger than one storage binding ->
  `Y5TooLarge` (`:18-21`).
- Size: 33 MB/step at 1080p, 133 MB/step at 4K (`:61-64`).
- Consumers: K6's composite `shaders/frame/composite_common.slang:111-120` (`overlayAt`), using `b_s`
  for the `q_s` weights (composite_3d) and the raw 16 B for run detection across shutter steps
  (`:153-155`); later C2 and C4 (interface ledger `plans/phase1-interface-ledger.md:38`).

---

## 2. Correctness rules, exactly

### 2.1 Sample pattern — `pattern.h:1-47`, `pattern.cpp`
- 64 samples per pixel, N-rooks (one per 64 rows and 64 columns) and multi-jittered (one per 8x8 cell);
  sample k lies in row k, so a y-span is a contiguous bit range (`pattern.h:4-9`, `:25`).
- Standard 4x positions -> S1's annealed table (`pattern.cpp:14-21`, worst single-edge error 0.0441);
  x = `kS1X[k]/128`, y = `(2k+1)/128`, except the 4x positions are samples 8, 24, 40, 56 whose y is
  overwritten with the exact 4x y (`:65-78`), and their x already equals the 4x x (48/128 = 0.375 etc.).
  So the 4 MSAA positions are pattern members at their exact coordinates, and `b_s` is an exact point test.
- Other positions -> deterministic threshold-accepting search with IEEE arithmetic only, fixed seed
  (`:93-201`); throws if two positions share a row, column or cell (`pattern.h:34-37`).
- The ALPHA path evaluates point bits at the pattern's own coordinates for those four samples, so an
  ALPHA bit equals the MASK bit a MASK tile would hold (`strips.cpp:149-158`).
- `GpuResolve` refuses anything but the standard 4x order (`gpu_resolve.cpp:207-210`).

### 2.2 Canonical edge, exact abutting — `strips.cpp:214-279`, `cpp/curve/include/palladion/curve/flatten.h:1-8`
- Curves are flattened in a canonical orientation (lexicographically smaller control-point order) so a
  shared curve yields identical segments from either side (`flatten.cpp:107-124`); shared points must be
  bit-identical float32 in the input (`path.h:4-5`).
- Each segment is taken as (top endpoint, bottom endpoint); slope `dx/dy` in double; per pixel row the
  piece spans half-open `[la, lb)`; x is evaluated in double from the endpoint nearer the row
  (`from_top = row_top <= ymid`), narrowed to float only after, or computed in float when `|x0| <= 8192`
  and `|slope| <= 1024` (`near`) — every choice depends only on the canonical edge, row and sample,
  never on direction (`:236-266`).
- A sample counts as right of the edge iff `(x0 + (sy - la)*slope) - sx < j` (strict) (`:398-404`,
  `coverage.cpp:13-17`); rows are half-open via `first_at_or_above` (`coverage.h:18-27`). Two paths
  sharing an edge with opposite direction therefore add +1/-1 on exactly the same sample set: every
  sample is covered exactly once.
- Horizontal segments add no winding but still mark tiles to sweep (`:220-231`).

### 2.3 Winding — `coverage.h:40-59`
- Bit-sliced two's-complement counters, one bit per sample, P planes. `cover(nonzero)` = OR of planes;
  `cover(evenodd)` = plane 0. P = 4 when every pixel row of the draw in this strip row has < 16 crossing
  edges, else P = 32 (`strips.cpp:540-545`); winding magnitude < 2^(P-1) is exact.
- Analytic winding: float accumulator; coverage `min(1, |a|)` (nonzero) or triangle wave (even-odd)
  (`strips.cpp:462-469`).

### 2.4 Hybrid-64 tile classification — `strips.h:4-14`, `strips.cpp:293-316`, `:384-387`, `coverage.cpp:76-108`
- MASK where edges of >= 2 draws meet in the 4x4 tile (`counts >= 2`).
- MASK also where one draw's own edges could make analytic area wrong: a pixel reached by > 1 of its
  segments that are not one simple arc (`single_arc`: one run of consecutive segments of one contour,
  interior vertices in the closed pixel, no fold-back, no other contacts; at most 8 segments). Cost:
  17-30% of W-math's mask pixels (K5 report `:115`); two contours of one glyph in a pixel take masks.
- Elsewhere ALPHA (exact analytic area + 4 point bits); interiors FILL.
- `mask64` mode: MASK in every edge tile; `analytic` mode: ALPHA everywhere (conflating preview).
- A complex wide tile is one with a complex 4x4 tile; the per-pixel arithmetic is chosen by the pixel's
  own 4x4 tile, so wide-tile width changes no output bit (`strips.h:31-35`).
- In a complex 4x4 tile every edge-bearing draw gets MASK, so the resolve's ALPHA-in-complex branch is
  unreachable from this builder **[inferred]** (`resolve.cpp:199-202`, slang `:285-286`).

### 2.5 `b_s` / `b4`
- `b_i = 1 - prod(1 - a)` over draws whose point bit at position i is set, `a` the draw's alpha with
  opacity folded (not coverage-weighted), float32, product form with no sum of products so every IEEE
  device agrees bit for bit (`resolve.cpp:132-140`, slang `:84-93`, `gpu_resolve.h:34-40`, `:50-54`).
- Shipped limit: product form loses alpha below half-subnormal resolution (K5 report `:141`).

### 2.6 Flattening tolerance
- `kFlattenTolerance = 0.05` px (`strips.h:56-60`); hard ceiling 0.1 px (`flatten.h:17-20`,
  `strips.cpp:604-605`). Uniform parameter steps from the second-derivative bound; split by de Casteljau
  above 4,096 steps; refuse > 2^22 segments (`flatten.cpp:19-35`, `:73-103`). Curve pieces wholly outside
  the view become their chord (`flatten.cpp:61-77`).
- Why 0.05: regenerated `F-coverage` reaches 0.1214 at 0.1 px against FD15's 0.12; 0.0787 at 0.05
  (K5 report `:30-32`, FD9 `plans/2026-12-05-p1-c1-foundation.md:217`). S1: flattening, not sampling,
  sets the error at 0.1 px (S1 findings `:152`).
- Strokes: centre line within half the tolerance, offsets within the other half (`stroke.h:4-7`).

### 2.7 Fixed point (complex tiles) — `fixed.h:1-47`
- Colour channels at 2^-24 in uint32; `mul_fixed` from 12-bit halves; `blend_fixed` source-over;
  `mean_fixed`; merge distance at 2^-14. Shader has the same functions (slang `:97-116`). Reason:
  float could not be made identical between shader and mirror (Vulkan 2.5-ulp division, contraction)
  (K5 report `:132`).

### 2.8 What must be identical vs within tolerance
| Pair | Rule | Where held |
|---|---|---|
| Strip buffers: AVX2 (L4) vs NEON (Mac) vs scalar; 1/8/28 threads | bit-identical | `-ffp-contract=off -fno-fast-math` globally (`cmake/Palladion.cmake:25`); `lt_bits` SIMD = scalar comparisons (`coverage.cpp:13-74`); jobs `tier0-strip-hashes` (mac, l4) + `tier0-strip-identity` (cross) (`ci/jobs.d/k5.toml:14-33`); `Determinism.AcrossThreadCounts` (`tests/determinism_test.cpp:24`) |
| Resolved output across `wide_w` 8/16/32/64 | bit-identical | `Determinism.AcrossWideTileWidths` (`determinism_test.cpp:58`), `tier0-gpu` |
| GPU resolve vs CPU mirror (`resolve.cpp`) | colour within 1 8-bit code (exact in complex tiles); `b_s` halves and entity identical | `MirrorDiff::within_fd15` (`gpu_resolve.h:86-94`); `tier0-gpu` on mac and l4 (`k5.toml:35-47`); FD15 row "Tier-0 GPU resolve against its CPU mirror" |
| Metal vs Vulkan Y5 | every frame within 1 code; `b_s` and entity hashes equal | `tier0-xbackend` (`k5.toml:49-57`); FD15 row 1 |
| Float -> half | IEEE binary16 RNE with subnormals; device cast must equal `to_half` | `gpu_resolve.cpp:23-41`; `HalfEncode` test over all floats |
| Tier 0 vs exact-area reference, S1 fixtures, 1080p + 4K, 4 frames | `F-abut-white`: zero bleed in eroded interior and PSNR >= 48 dB; `F-abut-color`, `F-axis`: PSNR >= 48 dB; `F-coverage`: per-pixel coverage error <= 0.12, RMS over edge px <= 0.025 | FD15 (`foundation.md:284-307`), A3 (`specs/2026-12-05-phase1-studio-visual-core.md:34`); job `reference` via `perf/tools/pdl/judge_fixtures.py`, `pld-exact`, `pld-compare` profiles `f-abut-white`, `psnr-48`, `f-coverage` (`tests/reference/README.md`) |

Reference: `pld-exact` (`tests/reference/src/exact.cpp`) is a sampling-free trapezoid renderer, a port
of S1's `exact_render`, linking nothing of `cpp/render` or `cpp/curve` (`tests/reference/README.md:3-10`);
fixtures from `tests/reference/fixtures/generate.py`. Measured at K5 (hybrid64): `F-abut-white` bleed 0,
62.93 dB; `F-abut-color` 56.91 dB; `F-axis` 66.78 dB; `F-coverage` 0.0787 / RMS 0.0112 (K5 report
`:51-59`). Known gap: every defect review found passed both the fixtures and the mirror (the mirror
shares the GPU's arithmetic); a property suite on generated geometry is assigned to C9 (K5 report `:146`,
plan `:89`).

Root I4 text that binds (vs advisory): the `b_s`-at-3D-positions contract is binding (FD9
`foundation.md:218`, root I4 `specs/2026-12-05-palladion-design.md:95`); the hybrid mechanism itself
is advisory (root I4 `:102`).

---

## 3. What is recomputed per frame (static path, nothing changes)

All of the following runs every frame and every non-collapsed shutter step, for every draw:
1. `validate_snapshot` of the whole snapshot (`frame.cpp:608`).
2. PathData FlatBuffer verify + parse to `curve::Path` (dedup only within the frame) (`overlay.cpp:94-124`).
3. Stroke expansion of every stroked draw (`overlay.cpp:150-151`) — the dominant overlay cost on
   stroke-heavy frames (2.26 of 3.0 ms, K5 report `:180`).
4. Flatten of every path (`strips.cpp:162-171`).
5. Bucketing, piece cutting, sweep, span emission, assembly (all of 1.2).
6. Packing into `words_host`, staging memcpy and GPU copy of all strip words and paints (`gpu_resolve.cpp:244-283`).
7. GPU resolve of every pixel, empty ones included, writing 16 B/px/step.

Cached across frames: only allocations — `StripBuilder` scratch/items/rows (`strips.h:112`,
`strips.cpp:590`), `I.strips` vectors (`frame.cpp:254`), per-slot GPU buffers and bind groups
(`gpu_resolve.cpp:116-123`). Nothing is cached across shutter steps either, except that a collapsed
overlay section (all steps equal, FD6) is built once and Y5 carries one step (`overlay.h:1-3`). There
is no glyph cache, no path/segment cache, no tile reuse. Above Tier 0, whole frames are cached by render
key (root I3) and `K1.e` evaluates constant nodes once (`perf/workloads/static_paths/README.md`), which
do not help a frame that must be rendered. Contrast: Tier 1 caches Slug band data per path hash across
frames (`cpp/render/tier1/src/slug.h:44-66`) but re-appends and re-uploads it per frame
(`cpp/render/tier1/src/tier1.cpp:879-917`) **[inferred: appended to `p.curves` every prepare]**.

---

## 4. Data volumes (what reports give)

**Production format, derived sizes [inferred arithmetic from the format]:** tile table 16 B per wide
tile, every wide tile present; at `wide_w = 64`: 1080p 30x270 = 8,100 tiles = 130 KB (+ 32 KB lists);
4K 60x540 = 32,400 tiles = 518 KB (+ 130 KB lists). Per masked 4x4 tile 128 B of data, per ALPHA 4x4
tile 32 B, per command 8 B, per paint 48 B. Y5 33 MB (1080p) / 133 MB (4K) per step regardless of content.

**Production, W-math (K5.b, 0.05 px, hybrid64) — K5 report `:104-117`:**
- Segments/frame: 5,118 (1080p), 6,486 (4K) (vs 4,148 / 5,118 at 0.1 px).
- Masked 4x4 tiles/frame: 333 where >= 2 draws meet + 282 self-overlap (1080p); 751 + 310 (4K).
- >= 97.6% (1080p) and 98.2% (4K) of 4x4 tiles untouched.
- CPU strip median / GPU sustained / pipelined fps, L4 wide 64: 0.79 ms / 0.133 ms / 1097 (1080p);
  1.16 / 0.541 / 742 (4K). Mini wide 64: 0.51 / 0.436 / 1753; 0.75 / 1.763 / 516; mini wide 8 at 4K
  1.29 / 1.747 / 545 (`:106-111`). Entity buffer +22-30% of resolve on L4.
- Byte counts of strip words/paints for production are not reported anywhere I found; `pld_tier0_gpu`
  prints segments, commands, mask/alpha/fill px, complex tiles per frame (`perf/tools/pdl/tools/pld_tier0_gpu.cpp:369-431`) but no committed output.

**S1 prototype (0.1 px, 64-px wide tiles, L4 28 threads), medians over frames, computed by me from
`spike/s1:spikes/s1/results/l4/fee1f2d/seq_*_t28.jsonl`** (`cmd_mb` = tile table + commands; `data_mb`
= masks/alphas; `tiles`/`complex_tiles` = wide tiles summed over layer targets; W-illus has 51 targets):

| Workload | res | mode | strip ms | upload ms | GPU ms | cmd MB | data MB | mask px | alpha px | wide tiles | complex wide tiles |
|---|---|---|---|---|---|---|---|---|---|---|---|
| W-math | 1080p | hybrid64 | 0.74 | 0.02 | 0.04 | 0.13 | 0.15 | 10,688 | 36,688 | 8,100 | 121 |
| W-math | 4K | hybrid64 | 1.00 | 0.06 | 0.28 | 0.52 | 0.34 | 23,888 | 84,728 | 32,400 | 240 |
| W-math-synthetic | 4K | hybrid64 | 4.46 | 0.62 | 0.63 | 1.10 | 7.00 | 571,544 | 1,374,664 | 34,511 | 6,903 |
| W-illus | 1080p | hybrid64 | 13.09 | 3.43 | 5.43 | 2.21 | 26.85 | 3.37 M | 0.61 M | 50,365 | 9,808 |
| W-illus | 4K | hybrid64 | 19.09 | 7.13 | 11.61 | 6.71 | 53.12 | 6.59 M | 1.47 M | 195,126 | 27,021 |
| W-illus | 4K | mask64 | 18.81 | 8.16 | 9.79 | 6.67 | 61.43 | 8.05 M | 0 | 195,126 | 27,020 |
| W-illus | 4K | analytic | 17.92 | 2.65 | 8.03 | 6.67 | 15.52 | 0 | 8.14 M | 195,126 | 27,028 |

At 8-px wide tiles W-illus 4K hybrid64: cmd 49.7 MB, data 52.5 MB, 1.52 M wide tiles, upload 12.7 ms
(S1 findings `:51`, `spike/s1:.../2f895c6/hot_W-illus_s2_hybrid64_t28.jsonl`). M2 Pro W-illus 4K
strip data: 16 / 56 / 64 / 259 MB for analytic / hybrid64 / mask64 / mask256 (S1 findings `:190-196`).
S1 W-illus: 10,057 paths, 199 k verbs, 4,890 gradient draws, 52 layers (`:73`); W-math: 2,337 paths,
172 k verbs (`:71`).

Text-heavy (C3 V2, `perf/workloads/glyph_tiling/README.md:33-44`, L4, 1080p hybrid64, CPU mirror resolve):
715 equations as whole paths: strips 8.1-8.8 ms; 7,143 equations whole: strips 34-35 ms; 7,143 as glyph
nodes refused (> 65,536 draws).

---

## 5. What C2 / I4 still want on top (not built)

Production scope is FD9's: solid fills (nonzero, even-odd), strokes expanded to fills, per-draw opacity,
one isolation group over a transparent base, source-over in sRGB-encoded values (`foundation.md:220`;
`display_list.h:1-5`; `overlay.cpp:108-109` refuses non-solid paints; `snapshot.fbs:179` has only
`SolidPaint`). Ops >= 4 and paint kinds != 0 are reserved for C2 (`strips.h:29-30`).

C2 (not dispatched; `specs/2026-12-05-phase1-studio-visual-core.md:279-295`) requires: curve offsetting,
booleans, fillets (flattening error <= 0.1 px); SVG import with gradients, clips, masks; compositor with
multi-stop gradients, clipped shading and rim bands, grain and halftone, blend modes, alpha and luma
mattes, blur, glow, drop and inner shadow, displacement; abutting edges meet A3's bar; "unchanged layers
are reused bit-identically"; raster image layers (place, transform, mask, mesh-warp, colour-managed, from
the blob store); themes; rigs (bones, IK, springs, bendy strokes, cage warp on vectors and images);
text family beyond C3's letters; W-illus margins repeated on production. Also inherited: the 65,536
paint-index ceiling is C2's (with C11) to widen or keep; Manim's linear gradient semantics (sheen
direction, sRGB-encoded interpolation) for `Axes.get_area` and multi-colour fills.

Root I4 Tier 0 advisory (`specs/2026-12-05-palladion-design.md:102`): CPU SIMD sparse strips; analytic
for previews; hybrid for masters; flattening <= 0.1 px; a clip of an unfiltered layer intersects per
sample, a filtered layer clips per pixel after its filter; blur and drop shadow to a stated tolerance
(decimated Gaussian; exact large-sigma costs ~260 ms per 4K frame); a Slang layer-and-effects compositor
(gradients, clipped shading bands, grain and halftone, mattes, blur, glow, displacement); sRGB-encoded
blending by default, linear light as a per-group option, OKLab opt-in for colour tweens.

**S1's prototype compositor** (`spike/s1:spikes/s1/proto/`; S1 findings `:82-118`): offscreen layer
targets (depth <= 2, pooled rgba8 + b4), blur and drop shadow (decimated Gaussian: box-down by F = 2^k,
Gaussian with sigma_g >= 2.5, bilinear up; `shaders/filter.slang`), clip (per sample for unfiltered
layers, per pixel after the filter for filtered ones), opacity, source-over into the parent; linear and
radial gradients (256-entry rgba8 ramps) and image paints (a layer's image re-read as a paint, with b4
when unfiltered); ops `CLIP_PUSH 4, CLIP_FILL 5, CLIP_MASK 6, CLIP_ALPHA 7, CLIP_POP 8`; 96-B paints;
root/layer output 8 B/px (rgba8 premul + b4 unorm8x4, `out_format 0`) (`spike/s1:spikes/s1/proto/src/format.h`).
**None of it reached production**: production keeps ops 1-3, solid paints (48 B), one group, and a 16 B/px
output. S1 parent impact 7 (unmeasured): isolated layers conflate at their own boundaries, so A3's bar
should apply within one isolation group (S1 findings `:483-487`).

---

## 6. Recorded limits and unbuilt optimisation candidates

From S1 section 7 (`ledgers/2026-12-05-p1-s1-findings.md:409-433`) and verdict (`:40-45`):
1. L4 bound by CPU strip build + PCIe upload on the main thread: 19 ms strips + 7 ms upload vs 9-10 ms
   GPU at 4K W-illus (64-px tiles). 75-80% of strip time is the per-row sweep; flattening 1.6 ms,
   assembly 5 ms. Analytic mode is barely cheaper (27.6 vs 30.2 ms M2 Pro), so the cost is the strip
   pipeline, not masks. vello_cpu rasterises + composites the same frame faster (tile-major, SIMD across
   4 rows). Candidates, **unmeasured**: a tile-major SIMD sweep; moving strip generation to the GPU; a
   command format that keeps 64-px tiles on the wire and lets the GPU split them (to serve both Apple and
   L4).
2. Apple bound by GPU resolve of offscreen layers (24.5 of 49 ms; layer rects ~5x frame area at 4K):
   tighter layer bounds; resolving unfiltered, unclipped, opaque-group layers directly into the parent.
   No gain estimated.
3. Filters: exact Gaussian 260 ms (M2 Pro GPU) -> decimated 16.7 ms (built in S1 only).
4. Encoder bounds e2e at 4K (NVENC 52-59 fps HEVC; VideoToolbox 44-81 fps).
5. Wide-tile trade: 8 px saves Apple GPU time (M1 Max W-illus 1080p resolve 17.6 -> 12.8 ms) but costs
   the L4 +6 ms strips and 7.5x command data (35 -> 25 fps).
6. Correctness cost: hybrid vs conflating analytic is 18% of 4K W-illus throughput on L4, 10% on M2 Pro.

From K5 (`ledgers/2026-12-05-p1-c1-k5-report.md:81-83`, `:117`, `:143-147`; restated in C11 inheritance,
`specs/...phase1...md:439`):
- Resolve is bound by writing Y5 (about 2x S1's GPU time; S1 wrote 8 B/px). (a) 12-byte records with `b_s`
  as unorm8 under an exact integer rule: est. L4 0.54 -> ~0.41 ms, mini 1.73 -> ~1.3 ms at 4K (~25%).
  (b) not storing untouched tiles, with an occupancy map the composite checks (>= 97.6% / 98.2% of
  W-math's 4x4 tiles untouched). Neither built.
- Clip curves to a guard band before flattening: a far curve crossing the frame emits up to ~8,000 mostly
  off-screen segments (0.15-2 ms).
- A finer analytic-exactness test (bounding a pixel's winding range across contours) could return text
  pixels to analytic coverage.
- Flattening 0.05 vs 0.1 px: +23-27% segments, <= ~0.1 ms/frame on W-math; to re-measure on curve-heavy
  illustration.
- Paint index 16 bits: > 65,536 visible draws refused (C3 V2).
- Per-step Tier 0 cost in the frame pipeline: 0.43-0.455 ms per overlay step (W-3d, mini) vs 0.18-0.22
  for S3's stand-in (`ledgers/2026-12-05-p1-c1-k6-report.md:198-228`); device half cast took 28% off
  Tier 0's pass on the mini (`:667-678`).
- The copy queue is never enabled by Tier 0 (K5 report `:135`).

---

## 7. Text

- **Screen text (overlay) has no special path.** A `Text`/`Equation` is typeset at build (K3); its
  outlines are one PathData resource in frame units (`cpp/ir/schema/package.fbs:862-873`), or, when the
  node declares `Glyph` children (C3 AD9), one PathData per typeset item with its own transform
  (`package.fbs:850-860`; `cpp/eval/include/palladion/eval/glyph_nodes.h:66-72`). The evaluator emits a
  resource path as `PathGeometry` by hash, and a trimmed/dashed/opped one inline every step
  (`cpp/eval/src/frame_snapshot.cpp:16-23`, `:209-228`).
- Tier 0 treats glyph outlines like any path: every frame it parses the PathData, flattens every glyph
  curve at 0.05 px, and sweeps it. There is **no glyph cache, atlas or reuse** in Tier 0 (none in
  `cpp/render/tier0/`). Glyphs of one whole-form Text are one draw (one paint); in glyph form each glyph
  is a draw, so 7,143 equations in glyph form exceed the paint index and are refused
  (`perf/workloads/glyph_tiling/README.md:46`). Two contours of one glyph in a pixel go to masks by the
  self-overlap rule (K5 report `:37-38`).
- **`PlanarInWorld` text** (`InWorldCard.draws`, `snapshot.fbs:207-213`) is drawn by Tier 1, not Tier 0,
  with Slug: per path, quadratic y-monotone curves and horizontal bands built on the CPU (cubics converted
  within 1/8192 of the path extent), cached by path hash across frames with eviction
  (`cpp/render/tier1/src/slug.h:1-66`; `tier1.cpp:872-917`); per fragment, analytic footprint coverage
  over at most 8 bands (`tier1.h:115-135`). Cards draw fills only, solid paints only (`tier1.cpp:893-896`);
  Slug's nonzero takes mean winding clamped to 1, so self-overlapping contours are mis-covered (`tier1.h:129-131`).
  FD15: Slug coverage against its CPU oracle, mean absolute error <= 0.01. Root I4 also allows "a
  footprint-matched Tier-0 texture" for in-world 2D (design `:105`), not built **[no code found]**.

---

## 8. Code/document disagreements found

- Wide-tile width: S1, C2 inheritance and FD16 call it per-backend (8 px Apple, 64 px L4); the frame
  pipeline never sets it, so production runs 64 everywhere (`frame.cpp:645-646`, `strips.h:107`).
- `strips.h:4` says "flattened within 0.05 px" (matches code); root I4 advisory and A3's clause still
  say 0.1 px as the bound (the bound is the ceiling; the code uses 0.05). Consistent, not a conflict.
- S1's resolve description ("Workgroup 256 threads resolving 8 wide tiles", core-WebGPU clean, one bind
  group) describes the 8-px build; production at 64 px resolves one wide tile per group with groupshared
  staging (`tier0_resolve_common.slang:17-19`, `:314-326`) and uses two bind groups for entity.

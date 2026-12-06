# S1 → S3 publication: Tier-0 resolve shader and a captured strip buffer

Phase 1 spec `docs/doperpowers/specs/2026-12-05-phase1-studio-visual-core.md`, child `S1`, parent pin
`dd4854d82787b666bc0f2539c40d64a09d3052a5`. This directory is what S3 consumes ("S1's 2D resolve over its
captured buffer"). It tracks S1's current leading mechanism and is refreshed in place when that changes;
the commit that last touched this directory is the one to cite.

**Current mechanism (S1 verdict): hybrid 64-sample sparse strips**, GPU fragment resolve. Per 4x4 tile,
per-sample masks (64 samples) are emitted only where edges of two or more draws (or a clip) meet; elsewhere an
edge pixel carries analytic area coverage plus its 4 MSAA-position bits (`ALPHA` commands). Same resolve shader,
same output contract (rgba + `b4`) as the 64-sample all-mask buffers, which also meet S1's correctness property
and stay published (`*-mask64.*`) for comparison. Wide tiles are 8 x 4 pixels; a 256-thread workgroup resolves 8
independent tiles (one per 32-thread slice). Each target is resolved by two dispatches of `resolve.slang`: the
single-fragment kernel (`-DMW=2 -DSIMPLE=1 -DWT=8`) over the wide tiles where no 4x4 tile holds edges of two
items (exact there), and the fragment kernel (`-DMW=2 -DKF=6 -DWT=8`) over the rest. Findings:
`docs/doperpowers/ledgers/2026-12-05-p1-s1-findings.md`.

Wide-tile width is a build-time define (`-DWT`, any of 8/16/32/64, recorded in the capture header). S1 found
it is a per-backend tuning value: 8 suits a GPU-bound Apple GPU; 64 suits the L4, where the CPU strip build
and the PCIe upload, not the GPU, set the throughput. These captures use 8.

Change in this refresh: `resolve.slang` now point-samples an analytic clip edge (`CLIP_ALPHA`) at the 4 MSAA
positions for `b4` (it used to scale `b4` by the clip's pixel coverage). Only hybrid/analytic buffers contain
`CLIP_ALPHA`; the `*-mask64` outputs are unchanged bit for bit.

## Files

| File | What |
|---|---|
| `resolve.slang`, `half.slang` | The resolve shader and its include (copies of `spikes/s1/proto/shaders/`); f16 packing is integer-only, so SPIR-V needs no Float16/Int16 capability. Core-WebGPU clean: one bind group, 6 storage buffers + 1 uniform, no subgroups, no 64-bit, no f16 arithmetic; `slangc -target wgsl` output of every variant validates with naga. |
| `W-math-f60-1080p-hybrid64.s1cap`, `F-mask-f2-1080p-hybrid64.s1cap` | **The winning mechanism's buffers** for the same two frames as below (hybrid, 64 samples). Their `b4` equals the mask64 captures' `b4` exactly; colour differs by sampling (analytic vs 64-sample coverage on single edges). |
| `W-math-f60-1080p-mask64.s1cap` | Captured strip buffer of `W-math` frame 60 (a real Manim CE scene: axes, a plotted line, MathTex), 1920x1080, root target only (no offscreen layers), resolved **as an overlay** (transparent background). |
| `F-mask-f2-1080p-mask64.s1cap` | Captured strip buffer of fixture `F-mask` frame 2: a rotated, scaled layer clipped by a curved path (clip applied per sample) holding abutting shapes and a gradient — the "transformed, masked layer" whose `b_s` the Screen composite needs. Root only, transparent background. |
| `*.expected.png` | Expected resolve output, RGBA8 (premultiplied, sRGB-encoded). Metal and the CPU mirror of the resolve agree within 1 code value. |
| `*.expected-b4.png` | Expected per-sample alpha: channel k = the layer's alpha at standard 4x MSAA sample k. |

The display lists are `spikes/s1/data/W-math.pdl` and `spikes/s1/data/F-mask.pdl`.

## The capture file (`.s1cap`, little-endian)

Reader/writer: `spikes/s1/proto/src/capture.h`; struct layouts: `spikes/s1/proto/src/format.h`.

1. Header, 96 bytes: `char[8] "S1CAP001"`, then u32: `version=2, width, height, mode (0 mask, 1 hybrid,
   2 analytic), samples, mw32 (u32 words per pixel mask = samples/32), msaa_bits (bit index of standard
   4x sample k in byte k), n_targets, n_order, cmds_words, data_words, n_paints, ramps_words,
   pool_words[3]`, then `f32 background[4]` (premultiplied), `u32 wide_w` (wide-tile width in pixels; 8 here),
   4 bytes zero.
2. `n_targets` x 96 bytes: `i32 x0, y0, x1, y1` (device-pixel rect, multiples of wide_w x 4), `u32 tiles_x,
   tiles_y, tile_base, out_offset, depth, filter`, `f32 sigma_px, dx_px, dy_px, shadow_rgb[3],
   shadow_a`, `u32 has_content, simple_base, n_simple, complex_base, n_complex`, 8 bytes zero. Target 0
   is the root (the frame). `simple_base`/`complex_base` index u32 lists inside `cmds` of wide-tile
   indices `ty * tiles_x + tx`.
3. `n_order` x u32: resolve order (children before parents; root last). This capture: `[0]`.
4. `cmds_words` x u32 → storage buffer binding 1. `data_words` x u32 → binding 2.
   `n_paints` x 96-byte `GpuPaint` → binding 3. `ramps_words` x u32 → binding 4.

## Running the resolve (per target: two dispatches; these captures have only the root)

- Pipelines: `resolve.slang` entry `resolve`, compiled with `-DWT=<wide_w>` (8): workgroup `(WT, 4, 64/WT)` =
  256 threads holding `64/WT` tiles; simple kernel `-DMW=2 -DSIMPLE=1 -DWT=8`, fragment kernel
  `-DMW=2 -DKF=6 -DWT=8`.
- Bindings (group 0): `0` uniform `GpuUniforms` (64 bytes, `spikes/s1/proto/src/format.h`); `1` cmds;
  `2` data; `3` paints; `4` ramps; `5` layer images (read-only; any 16-byte buffer when there are no
  layers); `6` output (read-write).
- Uniforms for target `t`: `tiles_x, tiles_y, px_x0 = x0, px_y0 = y0, tile_base, out_offset = 0 (root),
  out_format, msaa_bits (from the header), init_color = background from the header (0 here: overlay),
  frame_w, frame_h, list_base, list_n`.
- Dispatch 1: simple kernel with `list_base = simple_base, list_n = n_simple`; dispatch 2: fragment kernel
  with `list_base = complex_base, list_n = n_complex`; each over `groups = ceil(list_n / (64/WT))` as
  `(min(groups, 65535), ceil(groups / 65535), 1)` workgroups (skip a dispatch whose list is empty).
  `list_base = 0xFFFFFFFF` instead walks the whole grid, `(ceil(tiles_x / (64/WT)), tiles_y, 1)` (used for
  analytic-coverage buffers).
- Output per pixel (`lp = (y - y0) * tiles_x * wide_w + (x - x0)`):
  - `out_format = 0`: 2 words — `rgba8` premultiplied colour, then `b4` (unorm8 x 4).
  - `out_format = 1`: 3 words — `half4` premultiplied colour (2 words, `pack2x16float` order r|g<<16,
    b|a<<16), then `b4`.
- **What the output means for the `Screen` composite of root `I4`:** the colour is the layer's `o` and
  its alpha `a` (full 2D coverage), in sRGB-encoded values (overlays composite among themselves in
  sRGB-encoded values; decode to display-linear before meeting the scene). `b4[k]` is the layer's alpha
  `b_s` read exactly at standard 4x sample `k` = (0.375,0.125), (0.875,0.375), (0.125,0.625),
  (0.625,0.875) — these four positions are members of the 64-sample pattern, so `b_s` is exact, not
  nearest-sample.

Reference runner on Metal: `spikes/s1/proto/build/s1metal --capture-in W-math-f60-1080p-hybrid64.s1cap
--shaders spikes/s1/proto/build/sh-metal --verify --out /tmp/x` (build: `make -C spikes/s1/proto
build/s1metal` and `spikes/s1/proto/build_shaders.sh metal`). GPU time on the M1 Max: W-math ~0.4 ms,
F-mask ~0.5 ms. A Vulkan runner (`s1vk`, same CLI) is in `spikes/s1/proto/src/vk_main.cpp`.

# S1 → S3 publication: Tier-0 resolve shader and a captured strip buffer

Phase 1 spec `docs/doperpowers/specs/2026-12-05-phase1-studio-visual-core.md`, child `S1`, parent pin
`dd4854d82787b666bc0f2539c40d64a09d3052a5`. This directory is what S3 consumes ("S1's 2D resolve over its
captured buffer"). It tracks S1's current leading mechanism and is refreshed in place when that changes;
the commit that last touched this directory is the one to cite.

**Current mechanism:** per-sample-mask sparse strips, 64 samples per pixel, GPU fragment resolve with
`KF = 6` fragments per pixel (`resolve.slang` compiled with `-DMW=2 -DKF=6`). Status: provisional until
S1's verdict (findings: `docs/doperpowers/ledgers/2026-12-05-p1-s1-findings.md`).

## Files

| File | What |
|---|---|
| `resolve.slang` | The resolve shader (copy of `spikes/s1/proto/shaders/resolve.slang`). Core-WebGPU clean: one bind group, 6 storage buffers + 1 uniform, no subgroups, no 64-bit, no f16 arithmetic; `slangc -target wgsl` output validates with naga. |
| `smoke-1080p-mask64.s1cap` | One captured strip buffer: 1920x1080, 64-sample masks, a single root target (one dispatch). Content: 41 abutting white wedges, a mesh of 286 abutting coloured triangles, a rotated linear-gradient rectangle clipped by a rotated circle (a transformed, masked layer, clip applied per sample), a 50%-white square. |
| `smoke-1080p-mask64.expected.png` | Expected resolve output, RGBA8 (premultiplied, sRGB-encoded). Metal and the CPU reference resolve agree within 1 code value. |
| `smoke-1080p-mask64.expected-b4.png` | Expected per-sample alpha: channel k = the 2D layer's alpha at standard 4x MSAA sample k. |
| `smoke.pdl` | The display list the capture was built from (frame 1). |

## The capture file (`.s1cap`, little-endian)

Reader/writer: `spikes/s1/proto/src/capture.h`; struct layouts: `spikes/s1/proto/src/format.h`.

1. Header, 96 bytes: `char[8] "S1CAP001"`, then u32: `version=1, width, height, mode (0 mask, 1 hybrid,
   2 analytic), samples, mw32 (u32 words per pixel mask = samples/32), msaa_bits (bit index of standard
   4x sample k in byte k), n_targets, n_order, cmds_words, data_words, n_paints, ramps_words,
   pool_words[3]`, then `f32 background[4]` (premultiplied), 8 bytes zero.
2. `n_targets` x 80 bytes: `i32 x0, y0, x1, y1` (device-pixel rect, multiples of 64 x 4), `u32 tiles_x,
   tiles_y, tile_base, out_offset, depth, filter`, `f32 sigma_px, dx_px, dy_px, shadow_rgb[3],
   shadow_a`, `u32 has_content`, 8 bytes zero. Target 0 is the root (the frame).
3. `n_order` x u32: resolve order (children before parents; root last). This capture: `[0]`.
4. `cmds_words` x u32 → storage buffer binding 1. `data_words` x u32 → binding 2.
   `n_paints` x 96-byte `GpuPaint` → binding 3. `ramps_words` x u32 → binding 4.

## Running the resolve (one dispatch per target; this capture has only the root)

- Pipeline: `resolve.slang`, entry `resolve`, `-DMW=2 -DKF=6`, workgroup `64 x 4 x 1`.
- Bindings (group 0): `0` uniform `GpuUniforms` (64 bytes, below); `1` cmds; `2` data; `3` paints;
  `4` ramps; `5` layer images (read-only; bind any 16-byte buffer when the capture has no layers);
  `6` output (read-write).
- Uniforms for target `t`: `tiles_x, tiles_y, px_x0 = x0, px_y0 = y0, tile_base, out_offset = 0 (root),
  out_format, msaa_bits (from the header), init_color = background (root) or 0 (layers), frame_w, frame_h,
  0, 0`.
- Dispatch `(tiles_x, tiles_y, 1)` workgroups. Root here: `(30, 270, 1)`.
- Output per pixel (`lp = (y - y0) * tiles_x * 64 + (x - x0)`):
  - `out_format = 0`: 2 words — `rgba8` premultiplied colour, then `b4` (unorm8 x 4).
  - `out_format = 1`: 3 words — `half4` premultiplied colour (2 words, `pack2x16float` order r|g<<16,
    b|a<<16), then `b4`.
- **What the output means for the `Screen` composite of root `I4`:** the colour is the layer's `o` and
  its alpha `a` (full 2D coverage), in sRGB-encoded values (overlays composite among themselves in
  sRGB-encoded values; decode to display-linear before meeting the scene). `b4[k]` is the layer's alpha
  `b_s` read exactly at standard 4x sample `k` = (0.375,0.125), (0.875,0.375), (0.125,0.625),
  (0.625,0.875) — these four positions are members of the 64-sample pattern, so `b_s` is exact, not
  nearest-sample.

Reference runner on Metal: `spikes/s1/proto/build/s1metal --capture-in smoke-1080p-mask64.s1cap --shaders
spikes/s1/proto/build/sh-metal --verify --out /tmp/x` (build: `make -C spikes/s1/proto build/s1metal` and
`spikes/s1/proto/build_shaders.sh metal`). GPU time for this capture on the M1 Max: ~1.1 ms.

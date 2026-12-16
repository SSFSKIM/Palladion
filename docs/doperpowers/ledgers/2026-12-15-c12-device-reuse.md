# C12: device reuse and the cost of retaining a sequence

**Take tile sharing and both relighting modes to delivery tests. Keep the whole linear picture as a control, not a default.** These are private experiments following the [CPU edit study](2026-12-14-c12-edit-reuse.md). They neither select a storage schedule nor establish a speedup. Compare a first file plus its revision, charging publication on the first file, the resident products and any failed work. Keep the independent full redraw and verify the actual file. Count an unchanged encoded chunk or immediate repeat only once, not also as work saved by a picture hit.

## N4: observed on Vulkan and Metal

Local `d8f20726a`, NVIDIA L4, 615.71.10, Vulkan 1.4.351, validation on, untimed. Gate `20261215-152346-c12-s3-integ-d8f2072-59185` (relight and picture) and `20261215-153258-c12-s3-integ-d8f2072-70532` (factors). These use real graph submissions and a diagnostic sink, not an encoder.

* **Whole linear picture** (`n4-view3d-picture`, 320×180). For a colour hit the only work was the output conversion: no view preparation, no draws. Packed bytes and linear words matched drawing again at all nine positions. Changing only entity numbers preserved the picture key; a request for IDs used the retained colour but ran one fresh view for the current IDs. Publishing a cold colour alongside IDs would compute both the producer and an ID shadow, so this control keeps a cold ID request private. Both explicit eviction and changing the render epoch forced misses.
* **Mesh hits** (`n4-view3d-relight`). One held pose, four samples, translucent meshes only. Retain all contenders, their depth planes, sample masks, geometry and links. Recompute one half4 per hit, read the immutable links directly during both resolves and redo colour-dependent ordering. A camera edit republishes. Intensity, environment, direction plus an extra light, and ID remapping required zero draws instead of 993,444 triangles in 13 draws for the modified W-3D scene, or 128 triangles in 64 draws for a deep stack. A coincident winner switched on a hit.
* **Fixed direction** (`n4-view3d-factors`). For one directional light, replace world position and normal by RGB BRDF and cosine, stored separately as floats. The multiply order is still (BRDF × light RGB) × cosine. Changing light colour and environment hits; moving the light or camera misses. A red-to-blue edit alone reversed the coincident winner on a hit. The generated replay SPIR-V no longer contains the three normalizations, two square roots and power of the geometry replay. They moved to capture. Both variants matched fresh ordered samples, linear words, packed pixels, current picks and record counts; physical capacities were checked separately. No inference about secondary transport, shadow edits, stochastic samples or arbitrary materials.

Bytes at the initial view and its first edit. Frame charges are reservations including diagnostic readbacks; the retained payload is a different cost, excluding placement. These are not live memory peaks.

| 320×180 | Fresh frame | Replay frame, either mode | Retained geometry | Retained fixed direction |
|---|---:|---:|---:|---:|
| Dense meshes, 213,856 hits | 35,695,616 | 17,344,768 | 20,736,064 | 17,049,664 |
| Shuffled stack, 13,440 hits | 35,707,648 | 13,686,784 | 2,713,664 | 2,304,064 |

**Metal confirmation (2026-12-16).** Same pin, all three controls on the mini in `20261216-123357-c12-advisor-stream-d8f2072-27136`, Metal API and shader validation on, untimed. The colour-only picture hits at positions 2, 4 and 8 did no preparation or drawing. Position 3 reused colour and still issued two draws for current IDs. Relight and fixed-direction hits reproduced the fresh draw on that device, including both changes of winner (0→1 and 1→0 respectively). At the first edit the retained bytes matched the table; the Metal reservations differed:

| 320×180 | Fresh frame | Replay frame, either mode |
|---|---:|---:|
| Dense meshes | 33,074,176 | 16,558,336 |
| Shuffled stack | 33,086,208 | 12,900,352 |

These comparisons are within a backend. The moved-camera mesh had 214,344 hit records on Metal and 214,342 on Vulkan. On both, that edit missed. The earlier Metal control at `a503cc5ed` (`20261216-123207-c12-advisor-stream-a503cc5-12537`) used the old replay allocation: 33,073,408 frame bytes on the dense mesh, and the same 20,275,216 retained bytes on either scene. The new dense geometry capture costs 460,848 bytes more to retain but the replay no longer needs another full set of links. Charge both costs in the delivery comparison.

## Sparse picture history: count actual bytes before deciding what to evict

At `3707c1524`, build the CPU-only `pld-picture-history` target. Use the [same PDL sources and conversions as the finished-tile study](2026-12-14-c12-edit-reuse.md#n5--skip-work-before-flattening). Run `build/release/cpp/render/regions/pld-picture-history --compact <files...>`, then `--compact-4k`. Without a flag it compares three tile shapes at 1080p; `--flat` compares single-level directories. No GPU allocation, timing or video conversion.

For every position, render the Tier 0 Hybrid64 CPU mirror and composite over the list's opaque background, rounding the encoded values to RGBA8. Inline a solid tile as its opaque word. For a non-solid tile, keep the previous payload only if every word matches, otherwise store the new tile. An unchanged page of 8×8 tile references is reused too. Each frame has its own top-level table. Lookup takes a page and tile, never an earlier frame or a chain of deltas. Compare the reconstructed bytes immediately, then read all versions backwards against their BLAKE3 digests. On refusal roll back both pools and stop that layout. The table below counts all directories and tile bytes, not container overhead, working space, alignment or device allocation. It assumes one history per extent, an unlimited lifetime within the admitted prefix and a **256 MiB payload limit**. Each admitted packed picture was distinct.

| 4×4 tiles | Extent | Admitted | Distinct raw bytes in prefix | Stored bytes | Of which maps |
|---|---|---:|---:|---:|---:|
| W-math | 1080p | 120/120 | 995,328,000 | 6,238,656 | 2,765,056 |
| W-illus-flat, five moving groups | 1080p | 40/40 | 331,776,000 | 7,986,240 | 2,080,512 |
| W-illus-flat, parallax | 1080p | 60/60 | 497,664,000 | 161,470,464 | 26,064,512 |
| W-math | 4K | 120/120 | 3,981,312,000 | 16,441,472 | 8,769,792 |
| W-illus-flat, five moving groups | 4K | 40/40 | 1,327,104,000 | 20,140,416 | 6,681,344 |
| W-illus-flat, parallax | 4K | 39/60 | 1,293,926,400 | 262,845,568 | 53,304,192 |

The 4K math sequence fits in less than one 4K packed frame. Full parallax does not fit the history budget: bypass or evict rather than assume sparsity. The illustration lists are flattened (no isolation, clips, filters or gradients). This measures compression after a full render, not avoided drawing. A GPU path must pay for detecting differences, publishing immutable storage, retaining the pages a reader uses, and directly serving the output without reading pixels back through the CPU. This layout is only for sinks that want the same packed bytes. It cannot serve linear preview, fresh IDs or a different output transform.

## Can the device serve that representation after dropping the inputs?

**Yes for packed RGBA8 in small Vulkan and Metal controls; test the video conversion next.** At `c34bd9411`, validated untimed L4 run `20261216-132536-c12-s3-integ-c34bd94-48836`, driver 615.71.10, `n4-view3d-history`. The graph produced eight distinct 320×180 linear composites of two overlapping translucent squares, one moving across tile boundaries. The GPU rejected a deliberate one-tile overflow before publication. A fresh batch succeeded. After all eight source products expired, direct GPU lookups of positions 7,0,5,3,6,2,4,1,0 matched every packed word from the ordinary output path. Host pixels are comparison data only. The same job and pin on the mini, `20261216-141323-c12-advisor-stream-c34bd94-68474`, passed with Metal API and GPU validation, untimed. The counts below matched; the byte comparisons are against each device’s own fresh output.

* 789 new nonuniform 4×4 tiles, 767 reused, 160 directory pages. Two 16-byte headers, 480 four-byte roots, 160 × 256 page bytes and 789 × 64 tile bytes: **93,408 bytes used**.
* **190,368 bytes provisioned** for the bounded product (including spare tiles and pages), against 1,843,200 bytes for eight packed pictures. Neither figure includes placement, inputs or diagnostic readback. This is a batch, not an online eviction policy. It saves neither drawing nor the full-image comparison at capture. An upstream proof of unchanged regions could avoid both. A previously occupied tile becoming empty must explicitly replace its old value.

### Two rounding witnesses for a direct video sink

A byte-addressed reader replacing RGBA8Unorm must match the conversion it replaces, not an idealized real-valued matrix. CPU float32, contraction off, current limited-range `kVideoTags` rows from `cpp/media/src/convert.cpp`, dot accumulated left to right, then offset, then floor(code + 0.5):

* RGB8 (9,198,149) gives Y=148 for division by 255.f and 149 for multiplication by the rounded reciprocal. This changed 73 of the 16,777,216 possible colours.
* RGB8 in row order (45,116,103), (166,147,28), (165,180,171), (19,220,122), normalized by division: Cb=108 for sequential addition and 109 for (a+c)+(b+d), each followed by multiplication by 0.25 and the same matrix.

These distinguish arithmetic paths; they do not predict a native sampler's rounding. Compare each `shaders/media/convert.slang` destination against its own ordinary source and addition order. The 4×4 tiles align both with 2×2 chroma blocks and the buffer writer's 4×2 word blocks, so a direct reader need not reconstruct another tile for either.

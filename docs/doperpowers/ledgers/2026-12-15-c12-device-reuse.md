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

## Which bytes should a video-only edit retain?

**Compare a destination-specific NV12 base as well as the RGBA base.** A fixed 2D shot, with fixed opaque background, sample pattern, view and output settings, no IDs, no offset crop. Keep a single immutable base. A patch contains **all** changed 64×4 tiles in logical order, including the background after a clear. No earlier patch is an input. Neither route changes the arithmetic of `shaders/media/convert.slang` or reads old contents of an encoder surface.

* `f3f3ed87d`: the GPU makes a dense RGBA8Unorm texture once. For each edit it makes just a 64 × 4N RGBA8Unorm strip. A mask and prefix count per 32 logical tiles tell each 4×2 buffer or 2×2 plane cell which texture to read. No dense RGBA assembly. The buffer and the two planes retain their different chroma orders.
* `5ba54dafc` (diagnostic ordering fix `6cded5d63`): for the **buffer** only, convert the initial dense texture into a retained pitched NV12 product, copy to the destination and drop the RGBA source. On every request copy the immutable NV12 bytes in full. Then dispatch one 16×2 group per changed tile and overwrite only its complete words. The GPU reads the same sorted tile IDs as the materializer. No rank table, no unmodified RGB samples, and no conversion of clean pixels. A conversion for the other destination, a pitch change, a different transform or another device is not a hit.
* These are isolated GPU probes with **procedural final codes** including the rounding witnesses, not a run of the upstream overlay. The ordinary control evaluates the whole picture independently on the CPU and uploads that to the production converter on hardware. Both forms cover 516×34 (ragged edges, 544 pitch), 1080p (tight), and 4K (4096 pitch), including returns to base and reordered requests. A 1,595-tile 64-wide strip is a synthetic stress, not a measured 64-wide glyph edit.

Validated Mesa 25.3.6 software Vulkan, untimed: both forms of the ranked reader matched dense GPU conversion on 13 frames; scatter matched all three cold starts and 11 subsequent requests after the RGBA product expired, including pitch padding. Omitting patch selection, or copying the NV12 base without updating it, failed on the first 516×34 edit at buffer byte 6,848 (207 rather than 167). The CPU Vulkan driver lacks the old RHI's required four-sample capability, so these are dense **N2** comparisons, not evidence against production. The native job fails without the old converter, validation and the same adapter.

* On the software device, 61 changed tiles at 1080p use 62,464 strip bytes; the pitched NV12 base takes 3,110,400 bytes, the scatter recording reserves 3,208,448 including readback. At 4K with 1,595 changed tiles those numbers are 1,633,280, 13,271,040 and 15,341,824. The base is a separate charge. The other test simultaneously materializes both video layouts and their readbacks; its reservation is not a one-sink baseline.
* Reproduce on the corresponding private pin: build `pld_sparse_plan_test` and `pld-sparse-video` in release, run the former and pass `build/release/bin/pld-sparse-video` and an artifact directory to `cpp/gpu/testkit/run_battery.sh`, with `PALLADION_BATTERY_EXECUTORS=lavapipe LP_NUM_THREADS=1 GTEST_FILTER='SparseVideo.*'`. Use the booked `n4-sparse-video` gate on native devices.

### Conversion work model, not timing

For tight rows, A logical pixels and P pixels in complete changed tiles (including cold P=A), count the active source and destination bytes of the **buffer conversion and copy** only. The ranked arm reads 4A and writes 1.5A. Scatter copies 3A (read plus write) and converts 5.5P. On cold it pays for the initial conversion **and** the copy. For a padded allocation use twice its full pitched size in place of 3A. The arms both need the original 4P bytes written into RGBA, charged separately. Ignore test-only zero fills, readbacks and the second plane experiment. These are logical counts before any cache, not bus traffic. The ranked arm also has A/8 directory lookups per patched frame; scatter consumes one ID per group (32 lanes can request it). Neither includes the upstream proof, rasterization, synchronization, encoding or file publication.

Using width 64 rows of `transport.tsv` at `2c38c9eb6` (expand inclusive position ranges; P = 256 × resolved_tiles), hypothetical finished-colour conversion:

| Source positions | Common RGBA writes | Ranked conversion | NV12 copy + changed conversion |
|---|---:|---:|---:|
| 60 paint, 1080p | 11,979,776 | 684,288,000 | 389,720,192 |
| 10 six-glyph, 4K | 35,795,968 | 456,192,000 | 298,051,456 |
| 10 pan, 4K, forcing a new base every time | 331,776,000 | 456,192,000 | 705,024,000 |

Do not retain for the pan. Even with a warm base, the copy arm loses on this byte measure above 5/11 changed pixels for tight rows. A third option is to select clean preconverted words or convert a patch in a single dispatch. This saves the copy arm's 3P bytes of overwritten traffic, but restores full-frame rank lookup and dispatch. At 61 tiles and 1080p that's only 46,848 bytes saved versus 259,200 extra cell decisions. Test copy first. A slot ownership or hand-off constraint may make the copy ineligible; no encoder surface was imported in these checks.

### Native ranked reader and joined software trial, 2026-12-16

**Two different comparisons.** The ranked RGBA reader at `f3f3ed87d` passed against the production RHI converter on NVIDIA L4, Vulkan 1.4.351 driver 615.71.10, job `n4-sparse-video`, `20261216-142607-c12-s3-sparse-f3f3ed8-51152`. Validated and untimed, both layouts, all 13 procedural frames. On the mini, `20261216-165309-c12-advisor-stream-f3f3ed8-32437` at the same pin passed with both Metal API and GPU validation. Each comparison is against the fresh production converter on that same device, not against the other device. This is not the scatter variant or an encoder throughput measurement.

For the next question — can a real edit get all the way from changed drawing commands to a complete video buffer? — private `9274ff455` joins the planner and inputs of `308c633e4` to the NV12 copy + scatter trial. One Hybrid64 step over a fixed opaque linear background (0.032, 0.012, 0.08), no view or picks. Use the existing simple and complex resolves, the ordinary one-step `csComposite`, then a test-only code store to RGBA8Unorm and the generated word converter. A patch sizes the overlay, linear and packed textures to 64×4N, not the viewport. A base return just copies NV12. No device-to-host transfer serves as an intermediate. After the cold frame, the only persistent image on the device is the NV12 base; the CPU still pins its source strips.

Reproduce with the four PDLs in `cpp/render/overlay2d/tests/pq_y5/MVT.md`, release `pld-sparse-video` and `PQ_MVT_DIR=<input dir> bash cpp/media/tests/sparse/joined.sh lavapipe <artifacts>`. The script verifies all four digests. Two traces checked recording only; validated CPU Vulkan Mesa 25.3.6 executed the shaders. Against a complete fresh rebuild at each position, **62,208,000 of 62,208,000 NV12 bytes matched**. With the update dispatch removed, all six edits failed and both returns still passed. The counts below are differences from the initial frame, not errors against fresh.

| Extent and request | 64×4 tiles | NV12 bytes changed | Stream bytes | Frame reserved incl. readback |
|---|---:|---:|---:|---:|
| 1080p, initial 1198 | 8,100 | — | 554,152 | 79,197,952 |
| 1139 paint | 61 | 4,165 | 20,280 | 3,728,896 |
| Shift six draws | 76 | 3,338 | 20,584 | 3,867,648 |
| Move last offscreen | 24 | 1,607 | 640 | 3,368,192 |
| Return | 0 | 0 | 0 | 3,145,728 |
| 4K, initial 1198 | 32,400 | — | 1,355,264 | 316,014,592 |
| 1139 paint | 176 | 13,399 | 38,824 | 14,244,352 |
| Shift six draws | 252 | 7,216 | 39,896 | 14,966,272 |
| Move last offscreen | 92 | 5,322 | 2,272 | 13,433,856 |
| Return | 0 | 0 | 0 | 12,582,912 |

Every row also copies 3,110,400 or 12,441,600 bytes from a retained product of that size. The fresh diagnostic also allocates a separate NV12 product and copies it; it is not an optimized dense delivery baseline. Only the paint transition is authored. The shift and disappearance are deliberate edits. This checks sparse equivalence on one device, not production colour calibration, encoder interop, frame throughput or video files. Take this arm into a real sink comparison only where the sink permits a full copy and the pinned base survives; include the cost of the CPU proof and cold publication, and test a pan without forcing a cache miss on every shot.

## Lossless readback: change the unit crossing the device boundary

**Advance the compact readback path to a comparison with the real loop.** For a CPU-fed encoder we can send only a 64 × 4N strip of NV12 from the device, including both planes, rather than copying a whole NV12 base on device. This does **not** apply to a hardware encoder. The probes below are software Vulkan (Mesa 25.3.6 llvmpipe), validation enabled, pinned ffmpeg 9.1, untimed, and private. They write real files. They don't run the daemon, canonical key discovery or the production loop.

* `8f9fea882` (readback), on `9274ff455` plus the landed N2 readback holds (`11f4cfee5`). Use the same two MVT inputs per extent, fixed display transform and single-step workload as above. Make a tight NV12 product directly in a readback slot. In the segment hook take its hold, reject if unavailable, and wait for a successful final outcome before reading. A held base lives through both files, charged at 3,145,728 bytes for 1080p or 12,582,912 for 4K. The CPU also keeps the base strips. On each changed position the GPU applies the same resolve, composition, pack and conversion to the compact strip. Copy the base into the staging vector the encoder pipe needs anyway. Replace four luma and two interleaved chroma rows per tile there, clipping partial edges. The chroma starts after **all** 4N luma rows. Drop the patch hold before handing that vector to the pipe. Return to base: no GPU pass. The test checks that the frame budget returns to its starting use after release.
* `365320c9d` (chunked variant). Original = base, repaint, six-draw shift, last draw offscreen, base. Revision replaces the shift with the repaint, at position 2 only. This is a constructed edit, not a five-frame excerpt. Split 2+2+1 at both extents; start each chunk with its own FFV1 process. Reuse the first and last parts as files; rebuild the middle part (including its unchanged neighbour). This narrow control knows the inputs are the same immutable objects and settings, not a persistent cache key. Concatenate by stream copy. Check starting keyframes and the ordered SHA-256 hashes of all compressed video packets against the selected parts. Include the full remux, codec startup and part I/O in any future timing.

| Extent and file | Readback B | Staged to pipe B | Matroska B |
|---|---:|---:|---:|
| 1080p original, whole | 3,172,224 | 15,552,000 | 311,191 |
| 1080p revision, whole | 56,064 | 15,552,000 | 307,242 |
| 1080p original, chunks | 3,172,224 | 15,552,000 | 321,146 |
| 1080p revision, chunks | 32,640 | 6,220,800 | 317,173 |
| 4K original, whole | 12,641,280 | 62,208,000 | 672,107 |
| 4K revision, whole | 170,496 | 62,208,000 | 663,912 |
| 4K original, chunks | 12,641,280 | 62,208,000 | 693,561 |
| 4K revision, chunks | 102,912 | 24,883,200 | 685,247 |

Readback means logical bytes of newly completed slots on the candidate path, not physical transfers (this Vulkan implementation runs on the CPU) or repeated CPU reads of the held base. The first file includes the initial frame. At 4K the compact-only arm still writes 124,416,000 bytes into the pipe across the pair. Reuse cuts that to 87,091,200 but the two assembled files are about 3.2% larger, and the separately stored parts total another 964,622 bytes. These small chunks are diagnostic, not a proposed production duration. No wall time inference.

After closing each file, independently rebuild and render **every** position through the full dense path. Check the decoded NV12 bytes, rate (25 fps), timestamps (0,40,80,120,160 ms), dimensions, colour tags and frame count. All 155,520,000 decoded bytes per arm matched. A separate decoded per-frame SHA-256 pass found the same pictures across arms and exactly one changed position per revision. With only the base staged, frame 1 failed at NV12 byte 1,214,781 (1080p); reusing even the changed chunk failed on revision frame 2 at the same offset. Trace runs check graph flow only. The warm revision is not a claim about cache admission, eviction, back-pressure or concurrent jobs.

Reproduce separately at each pin: build release targets `pld_sparse_plan_test` and `pld-sparse-video`, run the plan test, then use the same `PQ_MVT_DIR` and `joined.sh lavapipe` command as above with a **new** output directory. Keep the software run separate from native validation. The fair speed test needs a dense direct readback control, an equal chunk policy on both arms, the same job boundaries and a workload whose edits defeat this shortcut.

### A corresponding old frame is useful, but who kept it?

The independent frozen-policy challenge at `1502e65c8` (development selection and edit SHA-256 `1900e2de34058aaa636bea2129772d4f3c604ea3b149ae2a57641347eb82a531`) retimed a fade against continuous motion. The benchmark lead reported exact pixels and separate key checks on 64 original/revised pairs and the same 64 revised positions played in order. At 1080p the edit needed 166,340 versus 324,000 64×4 cells after equal-key holds (48.7% less); charging each arm's 518,400 seed cells reduces that advantage to 18.7%. Ordered playback needed 494,550 versus 510,300 (3.1% less): 60 rebases. Don't extrapolate from local edits to playback. These are cells, not time. Keeping 64 full prior positions simultaneously would cost 199,065,600 bytes as tight NV12 or 2,123,366,400 as Y5 before CPU recipes. The challenge doesn't require or measure such a cache.

**Test the previous lossless part as the source, not an unbounded set of raw images.** In the MVT file probe at `b7f779a0c` the revised job starts after releasing the initial readback hold, dropping the base strips and observing the device frame budget return. The original scene inputs, fixed settings and per-position BLAKE3 digests of the bytes staged to FFV1 remain. Decode only the old two-frame middle part. Verify both frames against their original digests in order before using either. For this local geometry change the old and new display lists suffice to select the overlapping draws; no old mask recipe is needed. Convert changed tiles over the corresponding decoded position, not over a neighbouring or globally pinned picture. The unchanged neighbour in the re-encoded part goes directly from the decoded source to pipe staging. This is not a general repaint mechanism: the old planner needs a recipe for a pure paint change. No reuse from a lossy file.

| Revision | Old part on disk | Decoded NV12 | Changed tiles | New readback | Pipe |
|---|---:|---:|---:|---:|---:|
| 1080p | 129,018 | 6,220,800 | 76 | 29,184 | 6,220,800 |
| 4K | 278,157 | 24,883,200 | 252 | 96,768 | 24,883,200 |

Same build and run recipe as above. Both traces, CPU tests and validated software Vulkan passed. The four output files reproduced the whole-file arm's ordered decoded frame digests, with only position 2 differing between versions. Wrong-position and modified input controls failed the digest check; omitting the actual update failed at decoded position 2. The old part is decoded in full here, bounded by this fixture's two-frame cuts. A longer part needs either an explicit decoded-byte cap or streaming. The extra decoder startup, read, hash, raw host storage and staging may lose to a warm pin or a fresh draw. This arm tests feasibility after releasing the base, not a cross-process resume or a speed win.

### Real package revision: what if the edited span starts after the history fills?

**Keep the lossless part as an option. Do not retain the first frames blindly.** The `illustration` package pair changes APPROACH_LIFT from 35 to 105. Both packages come from the C11 development workflow (`9525dc009:perf/c11/pq_incremental/`, stage the original and the edit). The hashes in `09ec82681:cpp/media/tests/sparse/flight.sh` identify the exact inputs. That private pin uses the real evaluator, one shutter step, actual scene background and production overlay expansion, Hybrid64 and the test-only finish described above. It builds both key streams; only positions 181–269 differ. For a patch, re-expand both display lists and mark old and new support as in `40eb83a29`, including for a pure paint change if the old recipe is gone. Never interpret an absent incidence table as zero affected cells.

At 1920×1080, 60 fps, positions 174–191, cut every six frames. The three revisions use the **same** closed parts, remux rule and immediate equal-key hold rule. One shared cold delivery collects input digests and tries retaining NV12 cells for the history comparison. That capture is not free: scan the entire staged frame, compare each 64×4 cell with the previous position, keep a direct 32-bit reference to the payload if identical or append 384 bytes otherwise. The fixed cap includes every position's index; a failed append makes no partial frame visible. Reject a missing source and draw again. In the alternative arm decode only affected parts, checking every old frame against the digest of its original encoder input. No old strips or device holds survive delivery.

| Source | Newly read back (B) | Decoded from old parts (B) | Encoder input (B) | Final file (B) |
|---|---:|---:|---:|---:|
| Cold original | 55,987,200 | 0 | 55,987,200 | 4,108,601 |
| Revision, fresh | 37,324,800 | 0 | 37,324,800 | 4,108,228 |
| Revision, 16 MiB history | 34,214,400 | 0 | 37,324,800 | 4,108,228 |
| Revision, old FFV1 parts | 1,565,568 | 37,324,800 | 37,324,800 | 4,108,228 |

The 16 MiB history stored 174–180 only (15,096,864 bytes of index and published payload). Its single useful picture was the **unchanged neighbour**. The two original parts occupied 2,753,856 bytes. Decoding them enabled eleven local patches and one copy; it still cost a full decode of twelve pictures, 199,203 row probes and 36,076 local flattened segments plus hashing and staging. The 16 MiB cap does not cover pipe queues, encoder memory, diagnostics, scene data or transient scratch. These are work counts from a shared seed, not separately timed jobs.

Verified the four files on validated software Vulkan. For each version, after delivery, render every position independently and compare its SHA-256 to the hash of the decoded NV12 frame in order. Check colour tags, count, dimensions, rate, millisecond PTS, closed-part keyframes and ordered compressed packet hashes through the remux. Reusing even the changed parts failed at clip position 7 (source position 181). No hardware or speed claim. Reproduce with release `pld-sparse-video`, put both packages in `PQ_MVT_DIR`, and run `bash cpp/media/tests/sparse/flight.sh lavapipe "$fresh_out"` inside the pinned Linux environment. Both trace classes exercise graph calls only; in particular, a trace allocates no historical pixel data and cannot measure exhaustion.

**Whole Flight shot, same pin and environment**, set `PQ_FULL_FLIGHT=1`. Six seconds, 360 positions and 60 parts. The initial 74 adjacent holds left 286 renders and 889,574,400 new readback bytes. FFV1 still accepted 1,119,744,000 bytes. Initial mux 80,832,063 bytes, plus 80,867,773 bytes in separately retained parts. All revision files measured 80,865,495 bytes and remuxed the complete stream. Every revision needed the same 15 affected parts (90 positions; the neighbour at 180 and 89 changes), so **all three piped 279,936,000 bytes**.

| Revision | Full draws | Local draws | Readback B | Old raw NV12 decoded B |
|---|---:|---:|---:|---:|
| Fresh within changed parts | 90 | 0 | 279,936,000 | 0 |
| First 256 MiB, redraw on miss | 90 | 0 | 279,936,000 | 0 |
| Checked old FFV1 parts | 0 | 89 | 13,871,232 | 279,936,000 |

The book retained positions 0–161 (268,271,232 B including the full directory); append 163 failed, leaving **zero** hits in the affected span. This rejects first-fit prefix retention here, not every history policy. The decoder used 20,405,863 compressed bytes, at most six pictures per complete old part, with 1,578,618 row probes, 429,892 local segments and 36,123 tiles of new readback. The 95.0% reduction in new readback on the revision alone becomes **22.75% across both deliveries**. No speed verdict: CPU encode and decode, key discovery, scene expansion, proof, staging, process startup and full remux remain. Test a single encoder per contiguous span and a fair whole-stream redraw before choosing a chunk length.

After all checks passed, a second streaming `ffmpeg -fps_mode passthrough -pix_fmt nv12 -f framehash -hash sha256` audit of all four files found 286 distinct frames per file; all three revisions matched in order. Exactly 89 decoded pictures differed, positions 181–269 inclusive. At 181 the digest changed from `c32cd0bea4dd1e74b5fefa14dfdb1718efe568aac04b117537ae57561a369bb7` to `1c6e30fd74e57a5ea4febbefd6260fc2094a6cf4428b49652c2b1588cab7937e`.

Follow-up `7b3f65d24` embeds a non-vacuity check: a locally patched position must differ visibly in the dense references, not merely the key. The review also caught a regression in the earlier pinned-recipe activity refusal. Reproduced on zero alpha and restored that refusal when a recipe is present. The old-part arm never uses a recipe. CPU plan and overlay tests, overlay traces, validated software Vulkan raw Y5, both MVT extents and the 18-position Flight comparison passed on that follow-up. The whole-shot numbers are from `09ec82681`, not a repeat on the follow-up.

### Retain support, not the original film's pixels

**Advance to a matched delivery comparison for lossless revisions.** Do not replace accelerated redraw until then. The material problem with the full-list decoder is that for an 11-position Flight edit we expand 24,387 old draws and 24,387 new ones merely to select 363. The cold writer already saw each original list. Keep conservative support per draw plus the frame key and offsets (4 bytes per draw, 40 per position), link equal adjacent holds, and use the previous lossless output as the source of clean pixels. Re-evaluate both snapshots, verify both keys and recompute only changed and overlapping draw paths in the new list. The support does not certify a hit without the old picture. A failed proof means draw fresh. Do not use a lossy decode as that picture.

Private comparator `4184b897e`, reproduction in `cpp/media/tests/sparse/SCREEN.md`. The two headers are byte copies from `c33f1adb8`. One FFV1 encoder per contiguous span (`533dad438`) writes independent six-frame parts. Keep new segment directories private: the segment muxer interprets percent escapes in the directory as well as the basename; the screen now refuses such directories. Capture and edit hashes are counted separately. Same closed cuts, colour conversion, hold and remux rules across all arms. All original and edited **whole timeline** ordered key manifests match C11. The **file** tests are three 18-frame excerpts, one per input, all at 1080p. This is still software Vulkan under validation, not a timing, native delivery or long-form study.

| C11 package, source positions, Hz | Seed support B / boxes | Seed readback B | Revision dense readback B | Revision patch readback B | New changed + overlapping draws / comparisons | Old part files B |
|---|---:|---:|---:|---:|---:|---:|
| recap, 666–683, 30 | 8,888 / 2,042 | 31,104,000 | 24,883,200 | 32,256 | 234 + 0 / 1,288 | 828,646 |
| physics, 168–185, 30 | 3,272 / 638 | 55,987,200 | 37,324,800 | 906,624 | 42 + 133 / 253 | 1,444,668 |
| illustration, 174–191, 60 | 160,344 / 39,906 | 55,987,200 | 37,324,800 | 1,565,568 | 264 + 99 / 24,387 | 2,753,856 |

Per seed 4 MiB reserved for support. The cold pass includes bounds over 96,619 / 349,394 / 2,233,280 path points plus 10 / 18 / 18 frame rehashes. Edits include 14 / 14 / 22 support rehashes, 174,380 / 65,732 / 2,898,280 old snapshot bytes regenerated, 8,922 / 20,188 / 169,364 row probes and 4,706 / 118,322 / 36,076 local flattened segments. Support and two-list decoding wrote identical numbers of tiles. Independently summing the producer's per-position CSV (`0744f0a613db8c02254efbfd09f0c0fa53f30047a9e4b0dfc8f24a29da31b6e5`) gives 84, 2,361 and 4,077 tiles respectively, matching every readback total at 384 bytes per tile.

Every revision reuses one part and stages 37,324,800 bytes for the two remaining parts. Each old-source arm also **decodes 37,324,800 bytes**, including on recap with four adjacent holds in the rewrite. No fallback in these excerpts. All twelve files matched the post-delivery fresh NV12 frame hashes, count, PTS, colour tags and remux packet checks. The labels alone do not predict cost: these first seven physics edits have local support even though ordered physics playback usually requires a full draw. The next discriminating comparison needs the cases where source decode, proof or restart is a loss and has to price the whole first job as well as the edit.

### One-step arithmetic exported to a separate caller

Private `3c4eecc39` on the reviewed producer `911273d4a`. The standalone motion push and use order remain unchanged. An output module splices a 64-byte block at an 8-byte boundary, carries six consecutive templates (tables, Y10 components 0/1/2/4, Y5, with absent uses preserved) and calls the no-contraction pointwise function at full-frame coordinates. Only one shutter step; no ID shortcut. An independent two-pixel caller, not the loop's fused sink, compares every RGBA32F word at 65×33 for each combination of input presence across Reinhard, AgX and ACES 2.1. Replacing the no-view lookup with black fails all six no-view cases. A stale binary without the new witness now fails the wrapper check.

Release: five CPU and trace suites. ASan/UBSan: composite and contraction-reference suites. Validated software Vulkan: three motion cases. **NVIDIA L4** Vulkan 1.4.351, driver 615.71.10, run `20261216-160252-c12-s3-export-3c4eecc-92999`: all three motion and all three view3d pixel cases passed, including opening picks and the default-contraction control. This exercises arithmetic and binding, not an elapsed comparison or proof that fusion was selected in production. Metal evidence is separate.

### Keep RGBA in the comparison with daemon readback

The media library accepts either layout for FFV1, but at `99f6094ef` the
daemon explicitly chooses RGBA8 for the readback sink
(`cpp/daemon/jobs/src/jobs.cpp:830`). So the earlier NV12 experiment
cannot be timed against it as if they delivered the same product. For
the RGBA case, copy the actual finished RGBA8Unorm texture into a readback
hold, no YUV conversion. FFV1 level 3 stores BGRA; pass primaries and
transfer, not a YUV matrix or chroma location. Reconstruct four rows of
64 four-byte pixels per replacement, including alpha. Verify ordered
hashes on the decoded RGBA bytes. Same test-only finish, software Vulkan
and job limitations as the NV12 screen. No legacy renderer identity claim.

Private `c587bf5cc`, same three excerpts, same old-support producer
`c33f1adb8`, set `PQ_RGBA=1` for the commands in SCREEN.md. For each
revision two parts (12 positions) pass through one encoder. Even when
only six positions need patches, **99,532,800 bytes are still piped**.
Each old-source arm also decodes that many raw bytes. No wall-time claim.

| Clip | Dense revision readback B | Patched revision readback B | Old parts B | Revision file B |
|---|---:|---:|---:|---:|
| recap | 66,355,200 | 86,016 | 1,244,216 | 1,864,224 |
| physics | 99,532,800 | 2,417,664 | 1,672,791 | 2,508,692 |
| illustration | 99,532,800 | 4,174,848 | 4,774,230 | 7,129,250 |

Twelve files passed, plus four in the unchanged illustration NV12 control.
Ragged RGBA staging also checks all channels with non-constant alpha on CPU;
these real films have opaque output.

**Ordered resynchronization stress, not a random sample.** Private
`6d13f4688`, set `PQ_SCREEN=physics-order PQ_RGBA=1`. The 18 positions
612–629 were picked because 17 previously exhausted the change budget;
position 616 needed 4,090 cells. The new support code at `f48b0849e`
matches an exact ordered subsequence around insertions and deletions
with up to eight positions of lookahead. No optional all-selected
optimization in this trial. All 18 frames change; all 18 admitted,
including 502 cells at 616. Each tile count matched the independent CPU
replay. 10,016 cells read back **10,256,384 bytes**, vs 149,299,200 dense.
The old two-full-list planner still read back 145,192,960 bytes. All
three revisions remuxed a 2,472,744-byte file and all four files matched
fresh after decode. The support arm also paid for:

* 7,584 bytes used of a 4 MiB arena, 1,716 original boxes over 369,220
  points, 18 seed hashes;
* 304,436 old snapshot bytes regenerated, 36 edit hash checks, 1,742
  comparisons, 1,716 box reads, 29,553 row probes and 150,044 bytes
  of gathered sub-snapshots; 124 changed and 399 overlapping draws
  expanded. 299,543 local segments against 413,341 dense in the CPU
  replay. Route and cost CSV SHA-256: `befb577c691976849a192cb0e119921bfd16ad0c2fae8cca2dc0bdc232973816`
  and `516ae94817d73b3f06ac4fba92d4924f82d5b949b37922063290edd5bffae113`.
* Both old-source arms read 2,508,582 bytes of original FFV1 parts,
  decoded 149,299,200 raw bytes and passed 149,299,200 bytes to the
  encoder. No unchanged cut, adjacent hold or reduced frame count
  explains the difference in new readback.

**Avoid paying for gaps between required parts.** A separate reader
probe `97ee94074:cpp/media/tests/sparse/selected.py` feeds ffconcat
only compatible closed parts in requested order. For each of the five
seeds above, requests (0,2), (2,0,2), (1) and empty emitted 12, 18, 6
and 0 frames. One ffmpeg child per nonempty request, no child for empty;
one raw picture in the reader, not a bound on the codec's internals.
Only selected part links were present in the decoder's directory. Every
hash matched the corresponding original position including on backward
and repeated reads. Treat the private decoder's clock as rebased: map
the logical positions explicitly. This is not integrated in the C++
fixture. Charge demux opens, codec resets and seeking per part separately
from process starts. A matched comparison needs independent cold jobs on
the same production loop through process close and remux, not a time
comparison between this serial diagnostic and a parallel hardware sink.

### Share stationary transparency, not the resolved opening

The CPU study at `e9b084939:cpp/render/view3d/tests/shutter/README.md`
found 17.8% active pixels but 83.5% active triangle/tile references at
4K on the fixed-camera Movers test. A full opening followed by a sparse
shutter pass bills some geometry twice. An independent experiment at
`bb4edbfbc` instead used precomputed synthetic spans, a static sorted
prefix, and per-step movers. NVIDIA L4 validated the 13 submissions
including short allocation and retry; the 320×180 Movers input reserved
19,111,936 bytes either way, 44 vs 49 passes. This is not the actual
raster, lighting, glyphs or product graph.

**Actual view producer trial.** Keep opaque raster fresh (including the
stationary meshes). A separate graph data product captures the fixed
transparent draws and fixed card batch, *including hidden samples*,
before any opaque tests. The view imports head/count words by copy and
prepends its movers. Tagged links distinguish the two read-only node
pools; no whole-pool copies. Both shallow and deep resolution reject
retained samples against the current opaque depth and draw tie before
folding. The original draw and sub-element numbers survive. Opening IDs
come from the first merged view. Compare every prepared step, not just
endpoints; include lighting, camera, card depth planes and glyph maps.
Only for today's fixed four-sample, local direct-light path. No proof
for global shadow queries, changing sample locations or temporal history.

Private `b891c133a`, validated software Vulkan (Mesa 25.3.6), W3d Movers position 17 at
320×180, all nine cards, no overlay, AgX, eight explicit steps. Both
schedules compare the whole linear output bitwise, packed bytes and
opening picks against fresh within the executor. For a separate fit
comparison each arm sizes its links from its own prior high-water mark
on this very frame. These are optimistic **link** sizes, not a forecast;
the other pools still use the same generous control sizes.

| One successful picture | Fresh | Shared |
|---|---:|---:|
| Triangles submitted including glyphs | 7,948,224 | 3,365,044 |
| Draws submitted | 112 | 70 |
| View stream uploads, bytes | 515,964 | 211,312 |
| Granted 32-byte links | 1,393,721 | 104,183 + 600,383 |
| Peak links provisioned, fitted | 174,386 | 104,183 + 75,268 |
| Tail tickets | 67,754 | 69,997 |
| Stored frame reservation, fitted, bytes | 58,121,728 | 58,443,776 |
| Recycled frame reservation, fitted, bytes | 22,640,128 | 22,962,176 |

The eight copies of heads and counts move 3,686,400 bytes of payload
instead of clearing scratch, and static visibility is re-tested at each
step. The extra 322,048 bytes of fitted reservation are small only at
this extent; reserving the same oversized pool twice instead raises
recycled reservation from 46,550,784 to 76,201,984 bytes. Neither a
timing result nor a production setting. Test closing a file before
selecting this over plain redraw.

**Adversarial checks.** The first capture used requested rather than
granted per-pixel counts. A deliberately short capture would enqueue
tails without heads in all eight consumers; their own bump headers
couldn't suppress those dispatches. Only successful allocations seed
the counts now. The capture's guarded bump still reports full demand.
One-record capture pools retried at 104,183 links for Movers and
10,290 for the small tie test on this executor. Each retry issued the
entire capture and eight steps again before exposing colour or IDs. A
separate fixed stack of 4,097 hidden layers couldn't be consumed without
exceeding the raw walk limit, even though no layer reaches the ordinary
list. Discard the whole trial and draw fresh once, never truncate. Both
the terminal signal and the fresh result were required. This fallback is
in the private test driver only. A production route would also need
admission and retry policy for other limits and no cross-job publication
of the scratch edge.

The 14×14 analytical checks put a moving white layer in front at opening
only, and a green wall between coplanar red and blue layers by draw order.
The wall moves at just step 3, exposing the earlier draw(s). One and 48
rear layers exercise different tail routes and the small dispatch grid.
The CPU eligibility test separately rejects changes to lighting, glyph
maps, card depth planes and meshes at a middle step. Trace controls inject
pool demands, not pixels. The view uploader skips unneeded card payload:
N3's four-byte placeholder for a zero-size slot cannot hold that batch.

### Preserve the producer's costs across N3's units change

The pressure witness `9c94d3747` is a test-only commit on `911273d4a`.
The three producer changes replayed cleanly on N3's `da77c874d`; without
conversion that build refused the old integer terms. With the same
witness and `bfc0572e3` the ordered outputs below matched exactly across
the old and new builds. Use only the latter cost patch on the producer
if N3's typed prices are present. It retains provisional costs; it is
not a calibration. In particular the page-work count stays in ps and
its price becomes 1,000 fs per ps, never a second factor on the count.

* 2,538 sites from View3dRecord.PriceWitness (36 configurations: 320,
  1920 and 3840 wide, default/1/8 ms bound, granted/requested, both
  trace classes), SHA-256 of lines beginning with `price:` including
  newlines: `18e9d095ce1362f83bbccf7bc4081f3b5fcc07dac103817ddaa9258476c100c4`.
* 3,892 sites from ViewControlTrace.EveryCapturedStepReachesItsOwnUpload
  (both classes, eight steps, views, overlay upload, composition and
  capture): `627326b3b4c5f8db311690abb26fd7d25376f8204803b62fbd45d21ecf14db05`.

Both include implementation, pass, repetition, chunk bounds and the
site's estimate. Six release view3d suites passed at the new pin. No
real duration, native device or final integration head inferred.

A separate private trial at `ab7bd6103` applies the three producer
commits, cost conversion and four export commits directly over
`da77c874d`, without the price witness. Eleven release CPU and trace
suites passed, plus the three motion cases on validated software Vulkan.
This checks the combined patches, not a landing or a new native test.

### Standalone one-step composite: can the trace separate fixed and pixel price?

Yes for the synthetic recovery protocol, not a timing. Private `15fb192fa`
on N3's `da77c874d`. Build `pld-motion-check` and select
`CompositeRecovery.OneStepOfEachClass`. Supply actual fixture producers
and the ordinary composite, no capture pass and no fused sink. Record
dispatch counts and the isolated node bracket beside the empty pair on
both trace classes. Discard every trace timestamp. The test constructs
synthetic recovery points with only the recorded columns; it neither
writes a device artifact nor changes a price.

* Tiny growing cases alone (32×8 per chunk with K=1/2/4/8) could not
  separate the two terms: a 250 ps/pixel synthetic truth fitted to zero.
  Add 320×180 split whole and in two, all input-presence masks, with and
  without IDs and three transforms; 1080p and 4K one-step shapes; dense
  every-pixel edges with four correlated samples and a partial overlay at
  all three sizes, AgX and ACES 2.1. Each shape follows the graph's own
  dispatch bound, not a hand-cut copy of the kernel.
* Two passes, 136 runs and 222 composite dispatches per class, exactly
  one dispatch per chunk. Relative objective, fixed 4 μs with 250 and
  2,250 ps/texel: exact recovery including 10% margin. With ±2% pass scale,
  ±1% point noise and ±1 ns empty-bracket offset over 16 seeds, both
  final terms stayed between 1.123 and 1.168 times truth (required 1–1.25).
* A separate validated software Vulkan check uses the dense scene at
  65×33; full and seven-row bands agree for all three transforms. Under
  Reinhard the analytical check sees no green from the covered sample,
  and a varying red signal behind the overlay. The unchanged fixture
  initially failed at pixel zero, returning ID 0 rather than 43.

An actual calibration needs measured hardware distributions, separate
validation, N3's shared awake/preflight protocol on Apple and the complete
refittable record. No proof that one set of coefficients will fit all
content, and no extrapolation to multi-step, compact, or fused passes.

### One-step composite export: a second caller, not a fused sink

At `3c4eecc39` the standalone pipeline keeps its original push layout.
An independent output module invokes the same single-step arithmetic
with the exported 64-byte input block. At 65×33, all four combinations
of 3D and overlay present/absent, asymmetric nonblack background and
three transforms (AgX, ACES 2.1, Reinhard), compare every byte of the
linear result against standalone **on the same device**. This is not
an encoder, a new resolve order or evidence for the cost of fusion.

Validated, untimed: mini `20261216-180321-c12-advisor-stream-3c4eecc-66741`
at the exact pin. All three n4-motion cases on Metal and KosmicKrisp;
Metal API and shader validation on. The three n4-view3d-pixels cases
also passed on Metal: legacy overlay after an overlay-free frame,
fixed-camera Movers with cards and deep colour with opening pick.
The same six cases passed at this pin on the L4, driver 615.71.10,
Vulkan 1.4.351, `20261216-160252-c12-s3-export-3c4eecc-92999`.

### Native checks for stationary transparency

Mini `20261216-181407-c12-advisor-stream-b891c13-4225`, exact
`b891c133a`, Metal API and GPU validation enabled, untimed. The
4,097-hidden-layer case rejected the paired attempt, then matched
the fresh result. The tie controls, short-capture retry, stored
and recycled schedules passed. Fitted Movers rows on this device:

| Fresh → shared | Metal |
|---|---:|
| Links | 1,393,716 → 104,182 + 600,387 |
| Peak per-step links | 174,386 → 75,269 |
| Tail tickets | 67,755 → 69,998 |
| Stream bytes | 515,964 → 211,312 |
| Stored reservation, bytes | 58,309,120 → 58,631,168 |
| Recycled reservation, bytes | 22,182,400 → 22,504,448 |

The extra 322,048 reservation bytes in either schedule and the extra
tail tickets count against the saved work. A new shading rule that
depends on the visible lanes after opaque rejection would also need
to account for those lanes changing between steps. A fresh fallback
must use the same shading semantics as a successful attempt.

**Native L4 follow-up for stationary transparency.** Coordinator's
validated `n4-view3d-static` run at `b891c133a`:
`20261216-183031-c12-s3-expr-b891c13-154825`, driver 615.71.10,
Vulkan 1.4.351, exit 0. The hidden stack refused the paired attempt
and matched the exact fresh fallback. The eight UINT64_MAX demand
reports in this control are intentional, one for each truncated
view. They are refusal markers, not sizes. For the fitted Movers
rows the L4 granted 1,393,723 links fresh vs 104,183 fixed and
600,386 per-step links summed, with a per-step peak of 174,387 vs
75,269. Stored reservation 63,613,952 → 63,936,000 bytes; recycled
24,025,088 → 24,347,136. Validation only. This is a separate private
experiment; it is not part of the N4 producer landing.

### From immutable frame description to both decoded files

Private `24e70bcb4`, using incremental
producer `6bf4d6202`. Same physics-order input packages and settings
as above. Every position in 612–629 changes. Each run delivers its
own original and revision as three closed six-frame parts per file,
one encoder per span. The seed captures digests of its actual tight
encoder inputs. Its opened scene expires before the revision. The
revision opens only the edited scene, verifies all six old pictures
in each part before using any of them and uses the current Worker
description, not two full snapshots. Its book checks the original
description key, view and 3D content; a changed background therefore
cannot inherit the previous one. The fixture requires every proof to
succeed, not a fallback. There is no pick reuse. After both files close,
reopen each original or edited package independently through the legacy
evaluator and densely redraw every frame. Match each decoded frame
SHA-256 in order, count, PTS, tags and remuxed packet hashes.

Validated software Vulkan (Mesa 25.3.6); two trace classes also passed
the RGBA graph and accounting checks without pixels. Same per-frame
dirty counts as the independent CPU replay. Total 10,016 headers
directly, down from 145,800 **before** packing in the previous
full-grid builder (not a further reduction in final readback).
299,543 segments and 150,044 bytes of gathered subsets remain. Seed
book uses 63,720 bytes of 4 MiB, plus 288 bytes of backgrounds and
576 bytes each of keys and staged hashes. No new claim on total memory.

| Layout | Seed readback | Edit readback | Edit decoded | Pipe per file | Old parts on disk |
|---|---:|---:|---:|---:|---:|
| RGBA8 | 149,299,200 | 10,256,384 | 149,299,200 | 149,299,200 | 2,508,582 |
| NV12 | 55,987,200 | 3,846,144 | 55,987,200 | 55,987,200 | 2,082,725 |

New readback fell 93.1% on the revision compared with dense, but
every cut was decoded and re-encoded. The scene proof alone cannot
save that work. Keep the cold cost and both file closes in any
matched time comparison. No production latency or device bandwidth
inference. The raw decoded SHA-256 differed from the explicit
staging-layout digest in both formats, so keep both.

The first import at `81b121ca5` inadvertently changed the existing
planner's decision for transparent draws with a pinned recipe and
for paint-only changes without a recipe. Keep those controls intact;
`24e70bcb4` isolates the new sources by namespace, behind a private
build option. The CPU and both trace checks for the first case and
the sparse plan suite including the second pass again. Both layout
pairs still matched the earlier full decoded staging hashes. See
`cpp/media/tests/sparse/{SCREEN,RECEIPT}.md` at the new pin for
reproduction and the distinction from C11's proposed native job.

### One-step recovery through the shared queue protocol

Private `85583480c` on the merged N3 calibration study `996e13188`.
The earlier fixture submitted the measured graph alone on both trace
classes. On the Apple class require the real KeepAwake filler and the
measured submission to be pending together, with a separate answered
hand-over pair before the empty pair. On Vulkan keep one submission
and no hand-over. Both must return exactly the empty and composite runs
and fit under the commit ceiling. Without the filler the first Apple
point (32×8, K=1) observed one submission instead of two.

The release trace sweep passed all 136 runs and 222 composite dispatches
per class; the noisy synthetic ratios stayed in 1.123–1.168. No trace
duration enters the fit. This does not perform the 50-execution hardware
preflight or supply measured, sealed calibration rows.

### Check a longer cut and a short final part

`cb512f9e1`, same Worker test with `PQ_WORKER_CUT=12`. The 18
positions now close as 12 + 6, rather than three six-frame parts.
Validated software Vulkan passed both layouts, both versions. All
four staged-layout SHA-256s matched the six-frame control. In this
fixture all parts change. Opening two old parts instead of three
reduced their compressed bytes from 2,508,582 to 2,498,404 (RGBA)
and 2,082,725 to 2,074,502 (NV12). No fewer raw bytes decoded,
patched or piped. The largest raw buffer **payload** doubles to
99,532,800 or 37,324,800 bytes respectively; capacity, staging,
encoder queues and decoder memory are additional. A streaming
reader is preferable to retaining entire parts just to amortize
decoder startup. No cut chosen by this correctness check.

### One sequential decoder through the actual patch and encoder

At `f0dae9e45`, open the seed parts from the previous 12 + 6
comparison via one ffconcat list. All positions change here. Read
one entire tight picture directly into the encoder input vector,
checking its BLAKE3 against the corresponding staged original **before**
applying any changes. Do not remux the revision until the decoder
has reached exact EOF and both children exit cleanly. Earlier
`97ee94074` only checked reordered and noncontiguous part lists
in a separate Python process, not through this C++ consumer.

The previous implementation failed the new bound (two starts and
99,532,800 bytes held by the RGBA reader). Validated software Vulkan
now records one decoder start per edit, reader payload 8,294,400 bytes
RGBA or 3,110,400 NV12, and the same four tight-stream hashes as both
previous cut policies. Peak here excludes all queued encoder inputs,
kernel pipes and codec internals. No reduction in raw bytes processed
or evidence that FFV1 is the right choice for an accelerated master.

### Sort only the covered samples of short tails

Private `37bc1f5c2` over the stationary-capture control `b891c133a`.
Run `ViewSoftware.ShareStatic` on validated software Vulkan at 320×180.
On Movers f17, 69,771 of the 69,997 paired tickets had 9–32 links.
None in that bucket covered all four samples on every link. Keep the
other buckets and the unpaired control unchanged. During the serial
link walk count each coverage bit independently in a packed byte.
Scatter into four separate permutations. Eight lanes per sample
compare only up to its own padded extent; the group synchronizes
through the largest. Check visibility before deduplicating, as before.

The serial control `0f7781485` failed all three strict work reductions
in both storage modes. Using the same list lengths and mask populations,
per-dispatch counters summed over the eight views give the following
algorithmic counts (not hardware counters or timings):

| 9–32 links only | Serial | Compact |
|---|---:|---:|
| Fold visits before the opaque test | 4,268,720 | 1,094,958 |
| Compare-exchange slots, including padding | 36,464,960 | 3,223,304 |
| Group barriers excluding instrumentation | 3,790,828 | 489,810 |

Both storage modes matched fresh linear bits, packed pixels and opening
IDs, including refitting and the short-capture retry. Checked tiebreaks,
disocclusion and full-coverage controls around 8/9, 16/17 and 32/33,
plus the existing 4097-hidden-link discard and fresh fallback. Trace
passed. Independent review found no material issue. No native run.
Dense lists save **no** compare slots. The new kernel adds prefix and
scatter work and raises group storage from 768 to 1,676 bytes. The
diagnostic adds eight atomics per ticket and 32 bytes per view per
report copy; strip it before considering timing. Compare on fresh
raster as well before deciding whether to couple this to reuse.

### Reuse compressed slices even when every picture changes

**Advance a spatial lossless comparison, not a default.** At private
`752c8def5`, the same 18 physics-order positions, all changed. Use
`cpp/media/tests/sparse/SCREEN.md` there for the two required stages.
The verified seed is FFV1 v3, 10×10 slices, CRCs, keyframes every six.
For each six-frame part, replace all pictures of any slice touched by
the Worker's original 64×4-cell proof. This keeps entropy history on
the same side of the join until a keyframe. 17, 18 and 17 slices
selected respectively; common 18-slice input layout for one encoder.
Keep all other compressed slices including their headers and checksums.

On validated software Vulkan the edited scene renders those **whole**
slices directly. Stack the 192×108 slices vertically, then encode the
result with stock ffmpeg after placing them back on black. The decoder
probe at the prior pin needed 149,299,200 raw RGBA bytes; the edited
job here consumes no prior raw pictures. The verifier still decodes
everything. The first old-only join failed the decoded check at 0.
With the replacements, both layouts passed: all packets unchanged
across remux, tags, size, PTS and count checked, decoded hashes equal
to the independent legacy dense redraw at every position, including
when each of the three parts was decoded independently. Review clean.

| Bytes | RGBA8 | NV12 |
|---|---:|---:|
| Seed file | 2,601,535 | 2,224,068 |
| Full-frame edit input at the previous pin | 149,299,200 | 55,987,200 |
| Actual new readback and atlas file, each | 26,873,856 | 10,077,696 |
| Black-padded replacement file | 762,082 | 628,405 |
| Copied packet payload | 1,972,334 | 1,744,101 |
| Replaced packet payload | 598,523 | 467,558 |
| Verified edit file | 2,571,671 | 2,212,481 |

Trade: the edit's raw encoder input falls 82%, **but** new readback
grows from 10,016 to 26,244 cells. The witness already gathered
150,044 bytes; a second describe pass expands another 301,588 bytes
of current snapshots and builds 413,341 segments instead of 299,543.
This proof stages the atlas in a file, reads the compressed seed
multiple times and holds whole packet streams. Stock ffmpeg still
encodes a full-size picture including the black padding. The small
intermediate muxer is specific to these trusted one-track test files.
No inference about latency or delivery outside this comparison.

Separate oracle-crop screen, same verified RGBA input: 2×2 touches
every quadrant, **no** reuse. 6×6 needs 41,472,000 raw bytes; 10×10
needs 26,873,856. Full edited re-encodes at these grids are 2,476,542,
2,503,949 and 2,571,706 bytes respectively (ordinary segmented edit
2,472,744). Joined payloads equal all 18 re-encoded packets at each
grid. The comparison needs the same grid on both arms and the full
cold job; the control with no spatial reuse must remain competitive.

### Measurement boundary for the spatial arm

A future spatial-6 comparison needs a **separate** receipt, not
`lossless.py`'s full-frame pipe invariant loosened for all policies.
Keep stock redraw and selected-6 at normal settings for the product
decision. Also match grid, CRC, keyframes and threads across controls
to isolate reuse. Each arm gets its own seed, edit, process lifetime
and output root; report cold, edit and paired total through drained,
closed publication. Charge selection, re-expansion, staging, rereads,
verification required for publication, padding, codec work, failed
attempts and remux. After all takes, check both decoded files and
independent parts against fresh.

In the fixture, out of 1,800 slice-positions, 1,488 payloads were
retained, 312 replaced, 324 passed as raw atlas and **1,800** entered
the padded codec. Record these separately alongside actual new
readback, raw source decode, compressed I/O including rereads,
retained and new packet bytes, file sizes and peak workspace.
Use the four-quadrant loss with matched controls and an all-slices
edit at the fixed 10×10 grid, charging any fallback.

### Does short-tail compaction need stationary capture?

No. On #490's unmodified fresh raster, substitute just the short-tail
module in a private test registry. Separate the uninstrumented kernel
from the diagnostic shader with its eight additional report words.
The original graph allocation and stream byte count are checked for
the plain kernel. Measure only the small 320×180 diagnostic, not
hardware cycles. 1,548 bytes of group memory after recycling each
gathered link slot for its original lane's draw ID.

| Eight fresh views | 9–32 tickets | Fold visits (serial → compact) | Compare slots (serial → compact) | Group barriers (serial → compact) |
|---|---:|---:|---:|---:|
| f17, fixed camera | 67,528 | 4,156,872 → 1,066,779 | 35,712,640 → 3,162,830 | 3,682,084 → 476,244 |
| f51, moving camera | 64,312 | 4,501,940 → 1,160,050 | 40,176,000 → 3,736,320 | 3,699,356 → 484,453 |
| f83, fixed camera | 53,080 | 3,947,128 → 1,034,858 | 34,945,920 → 3,524,147 | 3,109,100 → 415,332 |

The serial f83 overflowed the previous test provision of 512 medium
tickets (already 864 at step zero). Use 1,024 in every comparison arm,
not a larger production floor. All three shots have identical work
counts with granted links/stored views or requested links/recycled
views. No fully covered stack in this bucket on any of them.

At `51bbf97e6`, validated software Vulkan, `ViewSoftware.FreshShortTail`
and `ViewSoftware.ShortTailBounds`, release trace and independent review
passed. Plain and instrumented match the original linear words, RGBA
and picks. On the 32-layer quarter-pixel strip only sample zero hits:
all 14 opening picks are entity 27 and slots fall 13,440 → 3,360.
On full coverage all 182 short tickets at 17, 31 and 32 layers issue
174,720 pair slots in either kernel. The boundary controls use stored
views: they have a single distinct pose, not the eight needed by the
recycled-view test harness. No speed claim. Advance the uninstrumented
fresh kernel **independently** of stationary reuse if matched native
whole-frame timing is available; keep serial as the control.

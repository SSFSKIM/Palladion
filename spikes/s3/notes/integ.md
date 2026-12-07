# S3 follow-up — `integ`: do the native capabilities compose?

Late workstream of the follow-up round. Each capability won on its own on the L4: derived barriers + frames in flight +
a copy queue (`rhi-caps.md`), the compute-resolve A-buffer `abufpix+cs+nc` (`gen-transp.md`), zero-copy encode
(`enc-l4.md`). This branch runs them together. Branch `spike/s3-integ`, from `spike/s3` at `b8c3897`.

Machine for every number: the L4 (NVIDIA L4, Ubuntu 22.04, driver 580.196.07, Vulkan 1.4.312). The Mac (M1 Max) was
used only for the compile and Metal correctness checks the brief requires; no Metal timings here.

## 0. Verdicts

- **They compose.** `abufpix+cs+nc` runs under `--sync derived`, through the pipelined path (`--inflight`, with and
  without `--copy-queue`) and through the pipelined path with the zero-copy encode hook, with zero validation errors and
  frames (and HEVC bitstreams) bit-identical to the non-pipelined path.
- **What it took** (no `rhi.h` change): the variant's two passes had to declare their bind groups; the Vulkan derivation
  had to learn storage-texture bindings (a write in `GENERAL`, the layout `createTexture` already puts them in); the Metal
  derivation had to count storage textures as writes (one flag); with a copy queue each frame slot needs its own
  compute-resolve bind group, because `+cs` writes the slot's entity target as a storage texture through a group, not
  an attachment; and the encode hook had to be recorded by `submitFrame` instead of `renderFrame`.
- **Does not compose:** `--async-compute` with `+cs+nc` (refused: the async composite overlap assumes the 3D resolve
  runs in its own submission, and the fused resolve puts it in the transparency submission; not reworked). The copy
  queue and zero-copy encode do not stack: with the hook nothing is read back, so there is nothing for the copy queue to
  move (refused with a message).
- **The composed stack reaches** (median of 3 rounds, steady-state fps): 1080p 1 step **240.6** with the staging pool
  (201.0 without) against 116.7 first round and 192.9 for `abufpix` pipelined; 4K 1 step **67.1** (59.9 without the
  pool) against 29.5 and 54.0. End to end with zero-copy HEVC: section 5.
- **Two CPU-side costs, not the GPU, bounded the pipelined path once the GPU got faster** (section 4): one staging
  allocation per `writeBuffer` in the Vulkan backend (a GSP round trip each on the L4), and, at 4K, the harness's fresh
  33 MB frame output page-faulted in on every frame. Without fixing them the `+cs+nc` gain vanished in the pipelined path
  (first measurement: 186 fps for both techniques).

## 1. What was built

| Change | Where | Default behaviour |
|---|---|---|
| `abuf cs resolve` and `abuf fused resolve` declare their bind groups | `renderer/renderer.cpp` | unchanged (`--sync full` ignores declarations) |
| `BindingType::StorageTexture` in the Vulkan derivation: write use in `GENERAL` | `rhi/vulkan/rhi_vk.cpp` `useGroups` | derived only |
| Metal: storage-texture bindings counted as writes | `rhi/metal/rhi_mtl4.mm` | derived/fences only |
| per-slot compute-resolve group with the slot's entity target (copy queue) | `renderer/inflight.cpp`, `transp_native.cpp` `csTargetsGroup` | pipelined only |
| band uniform written only when its row changes | `renderer/transp_native.cpp` `csBandGroup` | `+cs` only; frames unchanged |
| staging pool for `writeBuffer` (`S3_VK_STAGING_POOL=1`) | `rhi/vulkan/rhi_vk.cpp` | off |
| encode hook in `submitFrame`, `finishFrame` reads no pixels with it; `Renderer::lastSubmitted()` | `renderer/inflight.cpp`, `renderer.h` | hook users only |
| `s3enc --technique <spec>`, `--render-sync full|derived`, `--inflight F`; NV12 pass declares its group | `encode/linux/s3enc.cpp` | unchanged without the flags |
| one `FrameOutput` per run (`S3_FRESH_OUTPUT=1` restores one per frame) | `app/main.cpp` | frames unchanged; faster at 4K |
| guard: modifiers with `--sync derived`/`--inflight` only for `abufpix+cs+nc[+g]`, never with `--async-compute` | `app/main.cpp` | other combinations still refused |

## 2. Correctness (L4, validation + synchronization validation on)

- `s3 fixtures --technique abufpix+cs+nc --sync derived`: 6/6 pass, errors=0 (`f12` 0 pixels off by >1 code, entities
  exact, depth complexity 12 = reference). `--technique peel,abufpix,abufpix+cs+nc --sync derived`: 18/18, errors=0.
- W-3d frame 60, `abufpix+cs+nc --sync derived`, five separate runs: `e7486ef3b1d6594f` every time, errors=0 (entity
  `8763f1998ffa9d88`).
- Negative controls. `S3_SYNC_DROP=1` (no barrier recorded): 17 validation errors (layout mismatches, two
  `READ_AFTER_WRITE` hazards), RENDER FAILED. Targeted: a build with only the new storage-texture use removed renders
  frame 60 correctly with errors=0 in a one-frame run, but over frames 58–60 validation reports the storage images in the
  wrong layout at submission (errors 1, 2) and frames 58–59 hash wrong. So the new line is load-bearing, and validation
  sees its absence from the second frame on (one frame alone does not show it: the first use finds the image where
  `createTexture` left it).
- Pipelined, frames 56–60 against `renderFrame` (`--sync full` and `--sync derived` give the same hashes): `--inflight 3`
  and `--inflight 3 --copy-queue` five runs each, plus `--inflight 2 --copy-queue` and `--inflight 1`: all MATCH, errors=0.
  The first copy-queue run had wrong entity hashes (constant `0f7752776a1bc383`: the per-slot entity target was never
  written, since `+cs` writes the shared one through its bind group): that is what the per-slot group fixed. 8 steps,
  frames 58–60, `--inflight 3 --copy-queue --repeat 2`: identical to `renderFrame`. Re-run after every later change
  (band upload, staging pool on), all MATCH.
- First round untouched: `peel` frame 60 `0f57b00892eca1f5`, `abufpix` `e7486ef3b1d6594f` (default options), `abufpix`
  pipelined + copy queue frames 58–60 as before.
- Zero-copy encode (`s3enc --path zc-nv12 --source w3d --technique abufpix+cs+nc`, 48 frames, validation on):
  `--verify` passes (decoded 48/48, PSNR-Y 53.6 dB, no order failures); errors=0 for `--render-sync derived`,
  `--inflight 3` (three runs) and `--inflight 2`. HEVC bitstreams are byte-identical between the reference run, a second
  reference run, derived 1-in-flight, all three 3-in-flight runs and the 2-in-flight run, so the pipelined path hands
  NVENC exactly the reference frames (NVENC is deterministic here: two reference runs are identical). `abufpix` and
  `abufpix+cs+nc` streams are identical too (same pixels).
- Known, not mine: with GPU timing **on**, `--inflight` reports `vkGetQueryPoolResults` "query not reset" for plain
  `abufpix` as well (rhi-caps' pipelined path; a slot's timestamp range is read before every index in it was written).
  All pipelined runs here use `--no-gpu-timing`, as rhi-caps' do.

Mac (M1 Max, `MTL_DEBUG_LAYER=1`): `s3 fixtures --technique peel,abuf,abufpix+cs+nc+g,tilec` 24/24, errors=0; `peel` frame
60 `f6858730efc99f74`; `abufpix+cs+nc+g` frames 58–60 identical under `full`, `derived`, `derived --inflight 3` with and
without `--copy-queue` (frame 60 `7b4b6f29616e0cbe`, the Metal A-buffer value). Shader build: metal 73/75, the two
failures are the Vulkan-only interlock shaders, as on the base branch.

## 3. Throughput (L4, `--no-validation`, under `flock ~/locks/measure` with `probes/idle.sh`)

rhi-caps protocol: `tools/rhi_timing.sh`, THROUGHPUT line (steady-state frames handed out per second, first repeat
discarded), median of 3 rounds [min–max]; 1080p and 4K 1 step `--frames 0:12:10 --repeat 4` (35 timed frames per round),
8 steps `--frames 0:24:5 --repeat 2` (23). "First round" = `--sync full` with per-phase GPU timing, one frame in flight;
"1 in flight" = `--sync derived --no-gpu-timing --inflight 1`; "pipelined" = `--sync derived --no-gpu-timing --inflight 3
--copy-queue`. "Pool" = `S3_VK_STAGING_POOL=1`. GPU time per frame (first-round mode): `abufpix` 4.87 / 32.60 / 17.86 ms,
`abufpix+cs+nc` 4.22 / 27.34 / 15.06 ms (1080p 1 step / 8 steps / 4K).

| Configuration | 1080p 1 step | 1080p 8 steps | 4K 1 step |
|---|---|---|---|
| `abufpix` first round | 116.7 [116.6–116.9] | 19.8 [19.5–20.0] | 29.5 [29.4–33.1] |
| `abufpix` pipelined | 192.9 [188.5–193.2] | 26.1 [25.8–26.5] | 54.0 [53.8–54.0] |
| `abufpix+cs+nc` first-round mode | 127.3 [126.8–127.5] | 22.1 [22.0–22.4] | 32.1 [32.0–32.1] |
| `abufpix+cs+nc` 1 in flight | 132.0 [131.8–132.5] | 23.2 [22.9–23.5] | 32.4 [32.4–32.5] |
| **`abufpix+cs+nc` pipelined** | **201.0** [199.8–203.1] | **30.4** [30.1–30.9] | **59.9** [59.9–60.4] |
| with pool: `abufpix` first round | 146.0 [143.2–147.3] | 25.2 [25.2–25.5] | 31.0 [30.9–31.3] |
| with pool: `abufpix` pipelined | 203.3 [202.4–206.7] | 27.3 [27.0–27.6] | 56.6 [56.6–57.1] |
| with pool: `abufpix+cs+nc` 1 in flight | 170.4 [170.3–171.7] | 30.9 [30.7–31.6] | 34.5 [34.4–39.6] |
| **with pool: `abufpix+cs+nc` pipelined** | **240.6** [239.3–243.3] | **31.9** [31.6–32.3] | **67.1** [66.6–68.0] |

- Composed stack against the first round: 1080p +72% (+106% with the pool), 8 steps +54% (+61%), 4K +103% (+127%).
  Against `abufpix` pipelined (rhi-caps' best): +4% / +16% / +11% without the pool, +18% / +17% / +18% with it.
- With the pool the composed 1080p interval is 4.15 ms against 4.22 ms of GPU work: the stack is GPU-bound there.
  At 8 steps pipelining adds little once the pool is in (30.9 → 31.9): the GPU is busy for 27 ms of a 31 ms frame.
- The 4K rows are from a second campaign after the frame-output fix (section 4); the first campaign's 4K pipelined
  rows (21 fps for every pipelined configuration, below the first round) were the harness, not the renderer.
  The 1080p and 8-step rows are from the first campaign; a one-round recheck after the fix gave the same picture
  (`abufpix+cs+nc` pipelined 214.8 / 242.7 with the pool, `abufpix` pipelined 191.1 / 205.9).
- Not every number above is GPU-bound: the 1-in-flight and first-round rows are CPU + GPU serial, so they move with the
  CPU costs of section 4 (the pool alone takes `abufpix` first round from 117 to 146).

## 4. What bounded the pipelined path (and was fixed behind options)

1. **One staging allocation per upload.** `VkDeviceImpl::writeBuffer` creates a host-visible buffer, allocates and maps
   memory, copies, and frees it once the submission completes. A frame uploads 3 buffers (step uniforms, draw records,
   overlay items) and `+cs` added a fourth (the band's first row, rewritten every frame with the same value). `perf`
   on the pipelined `+cs+nc` run: 30% of the process in a kernel spinlock under `rpcRmApiControl_GSP` →
   `kbusSendSysmembar` → `memdescFree` / `dmaFreeMapping` (the driver's GSP round trip per free); the process was 95% busy,
   1.3 s of 1.8 s in the kernel; the GPU 80% utilised, intervals bursty (1.2–13 ms). Fixes: the band uniform is written
   only when it changes (renderer, always on: `+cs+nc` pipelined 186 → 199–204 fps on one queue, 177 → 205 with the copy queue), and `S3_VK_STAGING_POOL=1` keeps staging
   buffers and reuses them after their submission completes (205 → 245). The interface needs nothing new: "uploads
   ordered before the next submit" is the contract; a staging ring is the backend's business. Production should have the
   ring always on; it stays an option here so rhi-caps' numbers stay reproducible.
2. **A fresh 33 MB frame output per frame at 4K.** `s3 render` built a new `FrameOutput` per frame; at 4K its RGBA
   vector (33.2 MB) is above glibc's largest dynamic mmap threshold (32 MiB), so every frame mmaps, page-faults (~16k
   faults per frame, `perf stat`: 606k faults in 36 frames) and unmaps it: ~45 ms of kernel time per frame on this VM.
   It hit the pipelined path every time and the `renderFrame` path only sometimes (the same configuration measured 30 and
   15 fps in different runs). Fixed in the harness (`app/main.cpp`, one output per run). 1080p outputs (8 MB) stay under
   the threshold, so 1080p numbers are unaffected. Production hands frames to an encoder, so this is a harness cost only.
3. Tried and dropped: copying storage textures from `GENERAL` instead of transitioning to `TRANSFER_SRC` (suspected
   copy-queue cost): no change, reverted.

The L4 also runs into its 72 W power cap under pipelined load (`nvidia-smi`: throttle reason "SW power cap", SM clock
1.71–2.03 GHz instead of 2.04 GHz), so GPU time measured one frame at a time slightly understates the pipelined frame.

## 5. End to end with zero-copy encode

`s3enc --path zc-nv12 --source w3d`, enc-l4 protocol (`--frames 120 --repeat 3 --distinct 24`, first repeat
discarded, under the lock, `--no-validation`), 3 rounds each, median [min–max] of the per-round fps; enc-l4's reference
is `abufpix` with its renderer at one frame in flight and GPU timing on: 139.4 (HEVC) / 140.1 (AV1).

| Renderer configuration | 1080p HEVC | 1080p AV1 | 4K HEVC | CPU ms/frame (1080p HEVC) |
|---|---|---|---|---|
| `abufpix`, one in flight (enc-l4's configuration, rerun) | 141.3 [139.4–142.5] | 139.7 [139.2–141.3] | 51.3 [51.1–51.9] | 2.47 |
| `abufpix+cs+nc`, one in flight | 157.3 [156.2–159.2] | 155.8 [154.7–157.5] | | 2.44 |
| `abufpix`, derived, 3 in flight | 175.4 [174.1–178.0] | 176.0 [176.0–178.0] | | 3.56 |
| **`abufpix+cs+nc`, derived, 3 in flight** | **202.1** [201.3–204.7] | **203.0** [202.4–205.4] | **64.8** [64.5–65.2] | 3.69 |
| with pool: `abufpix`, derived, 3 in flight | 190.9 [190.3–194.4] | 192.7 [191.6–194.6] | | 0.56 |
| **with pool: `abufpix+cs+nc`, derived, 3 in flight** | **223.2** [222.0–225.5] | **224.9** [223.9–227.6] | **66.6** [66.3–67.0] | 0.53 |

- The composed stack end to end: **202 fps HEVC / 203 AV1** at 1080p (+45% over enc-l4's 139.4 / 140.1), **223 / 225**
  with the staging pool (+60%); 4K HEVC 64.8 / 66.6 against enc-l4's 46.9 (51.3 in today's rerun).
- The GPU is the bound in every pipelined row (NVML `gpu_util` 98–100%, against 63–66% at one in flight); NVENC is at
  13–18% utilisation. The encode costs the renderer about 7% (240.6 → 223.2 fps with the pool: the NV12 pass and the
  encoder's reads of the frame share the GPU and memory).
- The pool also takes the CPU per frame from 3.7 ms to 0.5 ms: almost all of the pipelined path's CPU time was staging
  allocations.
- Small change: `--inflight` drives `Renderer::submitFrame`/`finishFrame` with the hook (no `--copy-queue`: nothing is read
  back), and the loop pushes the frame's final serial to the encoder thread, which waits for it on the exported timeline
  as before. 4K AV1 was not run.

## 6. Interface verdicts (rhi.h as it stands)

1. **Pass-level bind-group declarations as the only synchronisation input: carried unchanged.** The composed stack
   needed renderer fixes (two passes had not declared their groups) and backend fixes (storage textures in both
   derivations), no interface change. One caveat for the interface text: a storage texture written through a bind group
   is a write the derivation must see; `BindGroupLayoutEntry::type == StorageTexture` is what tells it, so the rule "a
   storage binding is a write" belongs in the interface's synchronisation contract.
2. **Submission that never blocks (serial + wait/notify, timestamp ranges): carried unchanged.** The pipelined path
   needed only renderer work (per-slot resources a technique writes through bind groups). What limited it was an
   implementation cost behind `writeBuffer` (section 4), not its contract.
3. **Encoder hand-off (kBufExport, exportMemory, exportTimeline, handOff/takeBack): carried unchanged**, with several
   frames in flight and derived synchronisation: the encoder waits on the exported timeline value of the frame's final
   submission, and bitstreams are byte-identical to the one-in-flight path. The renderer had to expose the serial of the
   frame's final submission (`Renderer::lastSubmitted`), which is renderer API, not RHI.

`rhi.h` edits: none.

## 7. Commands

```
# L4: build (shaders, s3, s3enc), then from ~/s3-integ
S3_L4_DIR=s3-integ spikes/s3/tools/l4.sh "bash src/encode/linux/setup.sh"
./build/s3 fixtures --technique abufpix+cs+nc --sync derived --shader-dir out
./build/s3 render --technique abufpix+cs+nc --sync derived --shader-dir out --list ~/s3/w3d.bin --frames 60:1:1
./build/s3 render --technique abufpix+cs+nc --sync derived --no-gpu-timing --inflight 3 --copy-queue --shader-dir out --list ~/s3/w3d.bin --frames 56:5:1
S3_SYNC_DROP=1 ./build/s3 render ...   # negative control
# timed (one block; S3_VK_STAGING_POOL=1 for the pool rows)
LOCK="flock $HOME/locks/measure src/probes/idle.sh" src/tools/rhi_timing.sh ./build/s3 vulkan out ~/s3/w3d.bin runs/t1.jsonl abufpix,abufpix+cs+nc \
  "--sync full|--sync derived --no-gpu-timing --inflight 1|--sync derived --no-gpu-timing --inflight 3 --copy-queue" --frames 0:12:10 --repeat 4 --no-hash
python3 src/tools/rhi_thr.py <log>
# encode
./build/encode/linux/s3enc --path zc-nv12 --codec hevc --qp 22 --source w3d --size 1920x1080 --frames 120 --repeat 3 --distinct 24 \
  --shader-dir out --list ~/s3/w3d.bin --no-validation --technique abufpix+cs+nc --render-sync derived --inflight 3
```

The campaign scripts used are in `~/s3-integ/{time.sh,t4k.sh,enc.sh}` on the L4 and copied with the raw logs to
`~/.local/share/palladion-s3/integ/` on the Mac.

## 8. Not verified / caveats

- Metal: correctness only (compile, debug layer, bit-identical frames); no Metal timing of the composed stack.
- `--async-compute` with `+cs+nc`: refused, not reworked. Other modifiers under derived/pipelined: still refused.
- Synchronization validation does not check cross-queue waits (rhi-caps' finding); the copy-queue path rests on the
  bit-identical frames, five runs.
- An A-buffer overflow with the encode hook in flight fails the run (the frame is already with the encoder); no W-3d frame
  overflowed at the default budget (bands 1, retries 0 in every run).
- Packages installed on the L4: `linux-tools-5.15.0-202-generic`, `linux-tools-common` (perf). nv-codec-headers fetched by
  `encode/linux/setup.sh` into `~/s3-integ/third`.

# Spike B: the frame harness (pgl-frames)

What it is for: measure how fast today's 2D frame goes when the layer under it is the GPU layer
(`include/palladion/gpu/gpu.h`) and frames are produced as an offline renderer can produce them, each
execution-model change apart, with frames bit-identical to production's. Sources: `frame/frame2d.{h,cpp}` (the 2D
path on the layer), `frame/prod2d.{h,cpp}` (the production reference), `tools/pgl_frames.cpp` (the harness),
`frame/identity.py` (identity runs), `frame/timed.sh` (the timed matrix), `frame/harness.cmake` (targets).

## Build and run

GPU work runs on the mini (Metal) or the L4 (Vulkan) only; never on the MacBook.

```
tools/on l4 'cmake --preset release && cmake --build --preset release --target pgl-frames pld-tier0-gpu'
tools/on l4 'tools/gate blobs run ci/blobs/k5.json "build/release/bin/pgl-frames --pdl \$PALLADION_GATE_BLOBS/W-math.pdl --scale 1"'
```

W-math is a gate blob: `tools/gate blobs run ci/blobs/k5.json '<cmd>'` links it at `$PALLADION_GATE_BLOBS/W-math.pdl`
from the host's own blob store (`~/.local/share/palladion/blobs`, where earlier gate runs put it). Packages: the
knock-out spike's built packages on each host (`~/c1/spike-gpu-layer-ko/spikes/gpulayer/knockouts/out/pkg/`, read
only), or `python3 examples/<dir>/scene.py --build --out <dir>` with a `palladiond` of its own
`PALLADION_RUNTIME_DIR`. Nothing printed names an input path; inputs are named by file stem.

## Paths

| `--path` | What runs |
|---|---|
| `layer` (default) | `frame2d`: N workers, each producing whole frames (display list, strips with a `StripBuilder` on its own pool of P threads, pack, record), B frames per list recorded phase by phase, one submitting thread |
| `prod` | `prod2d`: `GpuResolve` (frame slots), production's `composite_2d_one` with a bind group per frame into an RGBA8 target per slot, read back as `FrameRenderer::read` does (copy, submit, wait); one recording thread, `--depth` frames in flight, the oldest finished and read when the slots are full: today's render loop for a 2D frame |
| `renderer` | `FrameRenderer` itself on a package (`render` then `read`), the preview preset at `--size` |

The chain shown on packages: `renderer` == `prod` == `layer`, per frame, by BLAKE3 of the tight RGBA8 rows.

## Inputs

- `--pdl FILE [--scale S]`: W-math (`perf::pdl::read`'s parser), 1080p at scale 1, 4K at scale 2. Background: the
  PDL's sRGB background decoded to display-linear and rounded to a half by production's
  `Tier1Pass::background_linear` (on a `ViewSection` built for it), the same floats for every path.
- `--package FILE [--size WxH]`: `PackageFrames::open`; each frame's `snapshot(frame, 1)`, `tier0::overlay_lists`,
  background from `Tier1Pass::background_linear`. Frames with Tier-1 content are left out and counted
  (`tier1_frames_left_out`); a frame whose overlay has more than one step stops the run.
- Tier-0 mode and the view id: the `preview` preset's (`hybrid64`; the view id only enters the composite's uniforms).
  Wide tiles: `--wide` (default 64, production's default).
- `--frames LIST` (`a,b-c`), `--repeat R` (the list R times; every repeat of a frame must hash the same:
  `repeat_mismatches`), `--shuffle SEED` (Fisher-Yates over `mt19937_64`: the same order on every host).

## Switches (layer path)

| Switch | Values | Meaning |
|---|---|---|
| `--threads N` | 0 = cores | worker threads; each frame is produced by one worker |
| `--pool P` | 0 = cores / N | the worker's strip-build pool (`ThreadPool`); `strips_cpu_exact` is true only at P = 1 (the pool's other threads are not clocked) |
| `--pack B` | 1.. | frames per command list, recorded phase by phase (every frame's uploads, paint products, resolves, composites, conversions, copies), so each derived barrier is paid once per list |
| `--depth D` | 2 | lists in flight per worker; slots per worker = B x D |
| `--lists-per-submit L` | 0 = all waiting | how many finished lists the submitter takes into one `Device::submit` |
| `--serialize` | off | lists do not overlap on the GPU (today's behaviour). The interface has no "after everything before" primitive, so it is emulated: every list's first pass reads a token region, and a one-thread pass at the list's end writes it while declaring every resource the list wrote, so the derivation orders it after the whole list and the next list's join orders that list after it |
| `--wait frame\|none` | none | `frame`: the producing worker waits for its list's submission and reads the frames back (today's `finish`/`read`); `none`: completion by serial, a delivery thread waits, reads, then hands the slots back |
| `--upload direct\|copy` | direct | `direct`: words and paints written straight into Stream memory (one CPU copy); `copy`: today's two CPU copies (pack into vectors, copy into Stream) and a GPU copy into a FrameLocal Scratch region |
| `--binding root\|groups` | root | `groups`: `legacy::Binder` running production's own modules (`tier0_resolve`, `composite_2d_one`: their SPIR-V, MSL and group layouts), groups made per dispatch; unfused texture-target RGBA8 only |
| `--fused` | off | one pass, no Y5 (`fused2d`); a frame with an empty overlay takes the composite |
| `--target texture\|buffer\|buffer-readback` | texture | an rgba8unorm storage texture copied to Readback rows of 256-byte pitch; RGBA8 codes one word a pixel in Scratch then copied; or written straight into Readback (zero-copy on unified memory) |
| `--output rgba8\|nv12` | rgba8 | `nv12`: the fusion chain (below) |
| `--nv12-table` | off | fused NV12: texels from the device's measured unorm round trip instead of `code / 255.0` |
| `--package-paint form=F every=K` | form 0 | paints whose index % K == 0 take kind 0x80 (the test paint Grain, fixed parameters); form 1: the package kernel `paint_product` writes a frame-sized RGBA16Float product before the resolve, which reads it; form 2: the resolve specialised over the paint, its parameters in memory |
| `--no-contract` | off | every kernel's `_nc` variant (contraction pinned off) |
| `--sync` | derived | `oracle`, `drop-pass`, `drop-join`, `retire-reads` (`gpu::SyncMode`) |
| `--delivery none\|copy\|hash` | hash | `copy`: memcpy of the tight frame out of Readback memory (what a render job's consumer pays); `hash`: BLAKE3 (identity; not a timing) |
| `--hashes FILE`, `--dump DIR` | | per-frame hashes (`frame<TAB>hash`); each frame's tight bytes as `DIR/<frame>.raw` |
| `--ring-mb`, `--mem-gb` | 64, 8 | the Stream ring per worker; the frame-memory budget a run may take (it refuses beyond it, naming the estimate) |
| `--pipeline-times` | | `createComputePipeline` wall time for resolve, resolve_p2, fused2d, fused2d_p2, paint_product, composite2d, fused_nv12, convert_nv12, each in a fresh device (no pipeline cache), first and again |
| `--reuse-stats` | | no device: `pgl_reuse.cpp`'s geometry and paint keys over the input's display lists (a package's paths named by their content), with the key's soundness checked against the strips |
| `--label L` | | a row label in the JSON line |

Combinations that do not exist are refused with the reason (`frame2d.cpp`, `unsupported`).

## Output

One JSON line per run: the configuration; `frames`, `wall_ms`, `fps`, `wall_ms_per_frame`; `cpu_ms_per_frame` by stage
(thread CPU clocks: `eval` display list or snapshot, `strips`, `pack`, `record`, `submit` (the submitting thread),
`delivery`, `wait`), `wait_wall_ms_per_frame` (time blocked on the GPU), `process_cpu_ms_per_frame` (getrusage) and
`cpu_unattributed_ms_per_frame` (the process's CPU no stage clocked: the strip pools' other threads, device threads);
`gpu_busy_ms_per_frame` (the union of the submissions' `gpuTime` intervals) and `gpu_sum_ms_per_frame` (their sum);
the derivation's `memo_hits`/`memo_misses` and `sync_counters`; `errors`; `load`; `uptime_token`
(`PGL_UPTIME_TOKEN`). The `prod` path's `record` is `GpuResolve::record` (pack, upload, record) plus the composite's
recording and the submit; its `delivery` is finish and read (blocking, as today).

## The fusion chain (design 4.12)

`--output nv12`: unfused = resolve to Y5, composite into an rgba8unorm texture (sampled), production's conversion
(`shaders/media/convert.slang`'s `csBuffer`, ported by `port_shaders.py` with only the binding replaced:
`convert_nv12.slang`) into NV12 (pitch = width) in Readback memory. Fused = `fused_nv12.slang`: production's resolve,
each pixel's store making Y5's colour words with `f2h` (Y5's binary16 rounding, the elided product's storage
rounding) and running the composite's `closeRun`/`writeFinal` on them, the texel the conversion would read kept in
group memory; after `resolveTile` returns every thread meets the group barrier and one thread per 4x2 block runs
`csBuffer`'s body verbatim (`cvt_funcs.slang`). The texel is `code / 255.0`, or with `--nv12-table` the device's own
unorm-to-float value for the code (measured once from a texture), which makes the fused texels the unfused ones by
construction.

## Execution plan vs memoisation

The plan a run records is a function of the switches, the frame's shape (an empty overlay takes the composite, never
the resolve) and the device, never of which frames share a list or what was rendered before: `--pack` and
`--threads` change only how many frames a list holds and which thread records them, not which kernels a frame runs.
Nothing is reused across frames (no reuse switch exists; `--reuse-stats` only counts).

## Identity runs

`frame/identity.py --bin build/release/bin/pgl-frames --out <scratch> --pdl <W-math> --scales 1,2` (and `--package`
files with `--size`): the reference chain, a pairwise-covering matrix of the layer switches against the reference
(every pair of switch values together in at least one run, plus today's shape and the all-on shape; not the full
product), the mutations (`drop-pass`, `drop-join`) at a stressing configuration, fused vs unfused (RGBA8, NV12; as
emitted and `--no-contract`; NV12 with the table), and the package-paint forms. One JSON line per check.

## Timed matrix

`tools/measure spikes/gpulayer/frame/timed.sh <W-math> <out> [--rows A,B,C,D,P] [--scales 1,2] [--dry]`: rows A
(production baseline, `pld-tier0-gpu replay` for hybrid64 width 64, today's shape on the layer, each change on its
own, all on, fused, NV12 unfused and fused), B (package paints), C (`--no-contract`), D (thread sweep; on Linux the
host-memory Stream rows), P (pipeline creation times). Run only in a window the dispatcher gives.

## Untimed findings (identity runs, 2026-12-11)

- The chain holds on both backends: `FrameRenderer` == reference == layer (today's shape and all-on fused) on every
  2D frame of the packages run (foundation_seams 1228 frames, vertex_form 522 on both; circle_area 331 on the L4),
  and layer == reference on every W-math frame at 1080p and 4K over 12 matrix configs per size and backend (on the
  mini fitted to memory: depth 1 at pack 4 and over, at most 10 threads). The matrix is a pairwise-covering set over
  the switches, not their full product.
- Fused == unfused bit for bit on W-math at both sizes on Metal (M2 Pro) and Vulkan (L4), RGBA8 and NV12, as emitted
  and with contraction pinned off; the device's unorm round trip equals the CPU's `code / 255.0f` on both, so the
  NV12 table changes nothing there.
- Frame memory on the mini: one worker with 64 slots at 4K (about 12.7 GB of Y5, targets and readbacks) failed its
  submission (`MTL4CommandQueueErrorDomain` error 1), reported by the device as a failed submission (`wait` threw;
  the run stopped with the message), not a crash. Metal commits memory at first use, so a slot budget that fits at
  creation can fail at submission: `--mem-gb` and `timed.sh` keep runs well under the machine's memory.
- Incident, the mini, 2026-12-11: on Metal a dropped barrier gave a hang, not wrong pixels. `identity.py`'s mutation
  rows ran `pgl-frames --sync drop-pass` on W-math at 1080p (10 workers, one frame per list, unfused resolve then
  composite then texture copy, copy uploads, shuffled, completion by serial). With the in-list barriers dropped the GPU
  made no progress; the Metal backend's watchdog fired, "submission 14 is outstanding with no progress observed for
  20.3 s (completed through 13, outcomes through 13, last submitted 33; bound 20 s): aborting (crash-only)", and in
  the next run (the same with the fused resolve) "submission 40 is outstanding with no progress observed for 20.2 s
  (completed through 39, outcomes through 39, last submitted 59; bound 20 s): aborting (crash-only)". The first
  aborted process (from about 06:32Z) stayed in the exiting state (`ps` state `?E`, parent launchd) through SIGTERM
  and SIGKILL, still so at 06:50Z, presumably while its command buffer stayed on the GPU; escalated to the
  coordinator (a reboot is not the spike's to make). Since then `pgl-frames` refuses `--sync drop-pass` and
  `drop-join` on Metal without `--allow-hang`, `identity.py` runs no mutation on Metal without `--allow-hang`, and no
  script run in a timed window has a mutation row. On Vulkan (the L4) the same mutations completed: drop-pass gave
  one wrong frame render in 360, drop-join none.
- Mutations on real frames are weak evidence: `drop-pass` changed one frame render in 360 at 1080p on the L4 (a
  repeat whose hash differed, pack 1, 28 workers) and nothing at 4K or on the mini; phase-by-phase packs put a
  frame's composite many resolves after its resolve, hiding the race. `drop-join` changes nothing by construction:
  these lists touch only FrameLocal memory (dead after `acquire`) and Stream memory, so there is nothing to join
  (with `--serialize` the token's join orders lists, it carries no data). The proof of joins is the graph test
  (`tests/graph_test.cpp`) on both GPUs.

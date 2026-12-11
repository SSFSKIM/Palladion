# Spike B: knock-out runs of today's `encode` job

These are the first measurement the critic asked for, taken on today's code before anyone trusts
a prototype's numbers. They run the daemon's real `encode` job on real scenes
(`examples/SUPPORTED`), with one part of the pipeline knocked out at a time:

- the **render ceiling**: the encoder gets nothing;
- the **CPU ceiling**: the GPU does nothing, and the CPU cost is reported per stage in
  core-milliseconds;
- the **GPU ceiling**: one frame's GPU work is repeated with no CPU frame work.

Spike D owns the encoder's own knock-out and the K-process proxy.

Branch `spike/gpu-layer-ko`, local only. Its base is `69f15f36f`, the spike's base. On the encode
path that base differs from `main` at `e53eb2021` only in `cpp/daemon/jobs/src/jobs.cpp`: a 10-line
change to how the render manifest classes each frame (K6.i), which the encode job does not reach.
Every change is guarded by environment variables that are off by default, and nothing here
merges to `main`.

## Switches (read once, when `palladiond` starts)

`cpp/rhi/include/palladion/rhi/spike_ko.h` (header-only) holds every switch and the stage clocks.
At start, the daemon prints its setting to its log:
`palladiond[pid]: spike knock-out <ko>, stage clocks <on|off>, strip workers <n>`.

| Variable | Values | Effect |
|---|---|---|
| `PALLADION_SPIKE_KO` | `none` (default), `null`, `nodispatch`, `replay` | the knock-out (below) |
| `PALLADION_SPIKE_STAGES` | `1` | stage clocks on (per-thread CPU and wall time around each stage) |
| `PALLADION_SPIKE_STATS` | a file | the encode job appends one JSON line to it per job |
| `PALLADION_SPIKE_WORKERS` | `N` | the strip builder's thread count for renderers this daemon makes, the caller included (`1`: the job's thread alone) |

## What each knock-out changes

**`null` — the render ceiling.** Everything runs as today: evaluation, snapshot, keys, cache
lookup, Tier 0 strips, recording, submission, the frame's GPU work, and the colour conversion
into the hardware encoder's own surface. Then the surface goes back instead of to the encoder:
- VideoToolbox (`cpp/media/src/vt_sink.mm`):
  - `VtSink::deliver`, which runs when `notifyCompleted` sees the conversion's submission
    complete, releases the `CVPixelBuffer` to the session's pool instead of calling
    `VTCompressionSessionEncodeFrame`, and counts the frame as returned.
  - The session and its pool are made as today; no muxer is started.
- NVENC (`cpp/media/src/nvenc_sink.cpp`):
  - `NvencSink::submitted` queues no `encode`: no CUDA wait, no `nvEncEncodePicture`. The
    exported buffer is taken back when its slot comes round (`settle` on the conversion's
    serial, as today).
  - The session is opened and the buffers exported and registered as today; no muxer is
    started and no end-of-stream is sent.
- The job (`cpp/daemon/jobs/src/jobs.cpp`, `encode_job`) publishes an empty file in place of
  the stream.
- Skipped: the encoder, the muxer (`ffmpeg`), and the encoder's back-pressure on the recording
  thread.

**`nodispatch` — the CPU ceiling.** This is `null`, and in addition no dispatch or draw reaches a
command stream:
- `VkRPass::draw`, `VkRPass::drawIndexed`, `VkCPass::dispatch` (`device_vk.cpp`) and the Metal
  `MtlRPass::draw`, `MtlRPass::drawIndexed`, `MtlCPass::dispatch` (`device_mtl.mm`) return after
  the RHI's own checks (`rules.draw` / `rules.dispatch`), before `vkCmd*` or
  `drawPrimitives` / `dispatchThreadgroups`.
- In the Metal `tile` pass (`cpp/render/tier1/src/tile_mtl.mm`, `MtlTilePass::record`), the
  native mesh draws, card draws and `dispatchThreadsPerTile` are skipped.
- Kept:
  - every CPU stage;
  - every pass begun and ended, with its barriers, bindings and bind groups (including a
    render pass's load and store actions: clears, and the tile pass's MSAA depth resolve);
  - uploads, copies and `clearBuffer`;
  - every submission made and completed, and `finish`'s wait and Tier 1's counter readback.
    The counters read zero, so no frame is re-recorded for a pool overflow.
- The GPU therefore still does a little work: uploads, clears, copies and render-pass
  load/store.

**`replay` — the GPU ceiling.** This is `null`. The job's first frame is rendered as today; every
later frame then records that frame's GPU work again with no CPU frame work:
- `render_frames` (`cpp/render/delegate/src/delegate.cpp`) calls `RenderDelegate::replay` →
  `FrameRenderer::replay` (`cpp/render/frame/src/frame.cpp`). It skips evaluation, keys, cache
  lookup and the reuse of equal frames: every frame goes to the GPU.
- `FrameRenderer::submit`'s second half (slot acquire, beginCommands, pre-pass, Tier 0's
  uploads and pass, uniforms, 3D steps, composites, submit) became `Impl::record_submit`. The
  refactor does not change what `submit` does. `replay` calls the helper with what the last
  `submit` kept:
  - the Tier-0 strips (`Impl::strips`, which only `submit` rewrites);
  - the Tier-1 `Prepared`, now held by a `shared_ptr`, so every slot in flight shares the
    source frame's;
  - the background and view id.
- It runs with today's frames in flight (3 slots). Each replay uploads the strips and Tier-1
  records again, records the pre-pass again (as a re-record after a pool overflow does), and
  creates its bind groups. The sink's conversion is recorded and submitted per frame as today.
- Skipped: snapshot validation, Tier-1 `prepare`, overlay lists, the strip build, and
  everything before `submit`.
- What the replay still costs the CPU is recording: 0.15–0.75 ms a frame (`proc_cpu` in the
  replay rows). That is far below the GPU time per frame, so the rate is the GPU's.
- Checked: `run.py SCENE --check-replay` reads back the conversion's NV12 (the `nv12` sink)
  for one frame from today's code, and for that frame followed by 10 replays. On Metal (the
  mini) and Vulkan (the L4), for all four scenes, all 11 frames are bit-identical to the
  frame from today's code.

**Stage clocks** (`PALLADION_SPIKE_STAGES=1`):
- Each stage is timed with `spike::StageTimer` on the thread that runs it:
  `clock_gettime(CLOCK_THREAD_CPUTIME_ID)` for CPU and `steady_clock` for wall time.
- The stages are `eval`, `key`, `cache` (delegate), then `validate`, `tier1_prepare`,
  `tier0_lists`, `tier0_strips`, `tier0_check`, `acquire`, `record`, `submit` (frame), then
  `finish` and `deliver` (delegate), then `sink_finish` (job).
- `pool` is the strip builder's worker threads, measured in `ThreadPool::loop`: CPU from
  before each wait to the check-out (which includes the wake), wall time from the wake. The
  calling thread's share is inside `tier0_strips`.
- The process's CPU per frame comes from `getrusage(RUSAGE_SELF)` around the frame loop, in
  every row, with or without clocks. It covers every thread: the job thread, strip workers,
  the device's notification thread, VideoToolbox's threads and the socket loop.
- `unstaged_cpu_ms_per_frame` is the process CPU less the timed stages. It was 0.08–0.9 ms a
  frame in every run.
- The clocks cost a few microseconds a frame. They are on only in the rows that report stages.

## How to run

```sh
# on the mini or the L4, inside tools/env, from the checkout:
cmake --build --preset release --target palladion palladiond
python3 spikes/gpulayer/knockouts/run.py SCENE [--preset master-1080p|master-4k|preview] [--size WxH] \
    [--rows baseline,null,nodispatch,replay[,nodispatch1]] [--runs N] [--replay-frame F|first|mid] \
    [--stages ROWS|all|none] [--check-replay]
spikes/gpulayer/knockouts/batch.sh    # KO_SCENES, KO_PRESETS, KO_RUNS, KO_ROWS (commas)
```

**The package.** `run.py` builds the scene's package once per host into
`spikes/gpulayer/knockouts/out/pkg/SCENE/`, using the scene's own script through a daemon of its
own, which it stops by pid.

**Each row runs in its own daemon:**
- The daemon gets its own runtime directory: `.ko/<row>` in the checkout, kept short for the
  socket path. It is started with `palladion daemon start` and stopped by its pid, never with
  `palladion daemon stop`.
- A row is one warm-up encode of 48 frames spread over the scene (pipelines, pools and pool
  surfaces made), then `--runs` encodes of the whole scene.
- Every encode uses the hardware sink and `palladion encode`. The frame cache is on and points
  at an empty directory, so every lookup misses and nothing is written.

**The replay row's frame.** Its job lists one frame first and every other frame after it, so it
keeps the scene's frame count. That frame is the scene's middle frame by default, because a
scene's first frame is often near-empty. `--replay-frame first` gives frame 0.

**The rows:**
- `baseline`: today's code with the real encoder.
- `null`, `nodispatch`, `replay`: the knock-outs above.
- `nodispatch1`: `nodispatch` with `PALLADION_SPIKE_WORKERS=1`. It measures one frame's CPU on
  one core.

**Output.** One JSON line per row, also appended to `out/rows.jsonl`:
- `fps`: the median measured run, with each run's figure in `runs_fps`;
- `ms_per_frame`;
- `proc_cpu_ms_per_frame` (user and system), and `cores_busy` (process CPU over the loop's wall
  time);
- with clocks on, `stage_ms_per_frame`: `{stage: {cpu, wall, n}}`, divided by every frame of the
  job, where `n` is the stage's count;
- `frames`, `rendered`, `reused`, `first_frame`;
- the load average before and after, the commit the checkout was synced from, the L4's boot id
  (`uptime_token`), and the daemon's own line naming its knock-out.

## Untimed sanity results (2026-12-11, 1 measured run, shared hosts under load: not figures)

Every row ran on both hosts, on every scene tried, at 1080p and 4K, with zero backend errors.
The mini is an Apple M2 Pro (Metal, VideoToolbox), at a load average of 5–18. The L4 is an
NVIDIA L4 (Vulkan, NVENC) with 28 vCPUs, at a load average of 2–13, with other lanes' GPU work
beside it.

Frames per second, and process CPU in core-ms per frame:

| scene, preset | host | baseline | null | nodispatch | replay | nodispatch1 |
|---|---|---|---|---|---|---|
| vertex_form 1080p | mini | 177 / 4.9 | 1085 / 3.3 | 1193 / 3.3 | 1594 / 0.20 | 515 / 2.0 |
| vertex_form 1080p | L4 | 668 / 8.1 | 340 / 9.0 (*) | 654 / 8.2 | 2758 / 0.26 | 312 / 3.3 |
| vertex_form 4K | mini | 52 / 16.3 | 452 / 6.0 | 950 / 5.6 | 431 / 0.25 | 298 / 3.4 |
| vertex_form 4K | L4 | 219 / 13.9 | 502 / 12.3 | 512 / 13.1 | 647 / 0.37 | 107 / 9.4 |
| expr_surface 1080p | mini | 193 / 7.5 | 530 / 4.0 | 1405 / 3.4 | 534 / 0.36 | 472 / 2.2 |
| expr_surface 1080p | L4 | 491 / 7.0 | 604 / 7.2 | 621 / 7.6 | 888 / 0.74 | 133 / 6.3 (**) |
| expr_surface 4K | mini | 52 / 13.5 | 129 / 10.6 | 768 / 6.1 | 118 / 0.48 | 255 / 4.1 |
| expr_surface 4K | L4 | 232 / 11.8 | 254 / 11.9 | 509 / 11.6 | 256 / 0.60 | 166 / 6.1 |
| foundation_seams 1080p | mini | 196 / 2.5 | 2791 / 0.9 | 3979 / 0.9 | 1625 / 0.18 | 1752 / 0.6 |
| foundation_seams 1080p | L4 | 650 / 2.5 | 2389 / 2.0 | 2530 / 2.0 | 4099 / 0.15 | 1103 / 0.89 |
| foundation_seams 4K | mini | 52 / 4.7 | 838 / 1.7 | 2944 / 1.4 | 421 / 0.25 | 1112 / 0.92 |
| foundation_seams 4K | L4 | 448 / 3.3 | 1803 / 3.0 | 2088 / 3.1 | 734 / 0.23 | 698 / 1.4 |

(*) One run, with other lanes on the GPU: `null` came out below `baseline`, which a knock-out
cannot do on a quiet machine. A three-run recheck gave `baseline` 360, 375 and 634 fps and `null`
715, 700 and 730. The L4's baseline swings with the other lanes on its GPU and encoder (another
lane held the L4 for an NVENC test meanwhile).
(**) That run was slow in every stage (record 0.44 ms against 0.08 ms in the row before it):
contention.

The replay row replays the middle frame, so its rate is that one frame's. On vertex_form at 4K
on the mini it came out below `null` (431 against 452), which an average over every frame can
do when the middle frame is heavier than the mean.

Stages in the `nodispatch` rows, CPU ms per frame. The calling thread's strip-build share is in
`tier0_strips`; `pool` is the workers.

| scene, preset | host | eval | key | tier0_lists | tier0_strips | pool | record | submit | deliver | process |
|---|---|---|---|---|---|---|---|---|---|---|
| vertex_form 1080p | mini | 0.049 | 0.027 | 0.087 | 0.512 | 2.389 | 0.025 | 0.004 | 0.028 | 3.32 |
| vertex_form 1080p | L4 | 0.081 | 0.021 | 0.124 | 0.509 | 6.486 | 0.042 | 0.013 | 0.019 | 8.20 |
| vertex_form 4K | mini | 0.051 | 0.027 | 0.090 | 0.676 | 4.362 | 0.054 | 0.004 | 0.034 | 5.59 |
| vertex_form 4K | L4 | 0.085 | 0.021 | 0.130 | 0.815 | 10.873 | 0.086 | 0.013 | 0.020 | 13.12 |
| expr_surface 1080p | mini | 0.009 | 0.007 | 0.027 | 0.433 | 2.598 | 0.054 | 0.006 | 0.023 | 3.39 |
| expr_surface 4K | L4 | 0.018 | 0.007 | 0.037 | 0.640 | 10.101 | 0.120 | 0.016 | 0.018 | 11.65 |

The same stages on one core (`nodispatch1`), where `tier0_strips` is the whole strip build:

| scene, preset | host | eval | key | tier0_lists | tier0_strips | record | process |
|---|---|---|---|---|---|---|---|
| vertex_form 1080p | mini | 0.047 | 0.028 | 0.083 | 1.723 | 0.022 | 2.02 |
| vertex_form 1080p | L4 | 0.078 | 0.021 | 0.107 | 2.736 | 0.038 | 3.28 |
| vertex_form 4K | mini | 0.049 | 0.028 | 0.085 | 3.089 | 0.053 | 3.43 |
| expr_surface 1080p | mini | 0.009 | 0.007 | 0.026 | 2.001 | 0.044 | 2.24 |
| expr_surface 4K | L4 | 0.023 | 0.009 | 0.034 | 5.522 | 0.152 | 6.14 |

### What the sanity runs already show (to be confirmed by the timed batch)

- **The strip build is the frame's CPU, and evaluation is not.** On one core the strip build is
  83–90% of the frame:
  - vertex_form: 1.7 ms of 2.0 (mini 1080p), 2.7 of 3.3 (L4 1080p);
  - expr_surface: 2.0 of 2.2 (mini 1080p) for about 3 overlay draws a frame. The strip build
    has a large per-frame cost that does not scale with the draws.
  - Evaluation, the snapshot and both keys take 0.02–0.13 ms a frame on these scenes.
  - Recording, submission and the sink's hand-off take under 0.2 ms.
- **The strip pool spends more CPU than it saves.**
  - Mini 1080p: the pool spends 2.4–2.6 core-ms against a 1.7–2.0 ms build on one core, and
    cuts the build's wall time from 1.7 to 0.6 ms.
  - L4 (28 threads): it spends 6.3–10.9 core-ms against a 2.7–5.5 ms build on one core.
  - So one frame on many cores costs 1.5–2.4 times the CPU of one frame on one core.
  - At nodispatch1's cost, ignoring memory bandwidth and the GPU, the CPU could feed about 5,000
    frames a second on the mini's 10 cores (2.0 core-ms a frame). On the L4's 28 vCPUs it could
    feed about 8,500 at 1080p (3.3 core-ms). Today's single job thread manages 1,193 and 654
    (nodispatch).
- **Where the ceilings fall today:**
  - **Mini:** the encoder binds the finished file: baseline 177 fps at 1080p and 52 at 4K,
    against renders of 530–2,800 fps at 1080p and 129–452 at 4K. Rendering is CPU-bound at
    1080p (null is about nodispatch on 2D) and GPU-bound at 4K and on 3D (null is about replay).
  - **L4:** 2D at 1080p is bound by the CPU: baseline 668, nodispatch 654, while the GPU could
    take 2,758 (replay). At 4K the GPU and the CPU are close (512–647).
- **Held frames skip the strip build and the GPU, so reuse already pays.** foundation_seams
  reuses 1,353 of its 1,696 frames: a held frame pays evaluation and keys, and is converted and
  handed to the sink again.
  - Its CPU per frame (0.9 core-ms on the mini at 1080p) is about a quarter of vertex_form's.
  - On the mini its null and nodispatch rates (2,791 and 3,979 fps at 1080p) are above the rate
    of replaying one of its rendered frames (1,625).
  - Its finished file is still bound by the encoder, which encodes every held frame: 196 fps at
    1080p and 52 at 4K on the mini.

## Timed batch (scheduled by the spike's lead; not run by this lane)

The batch: `batch.sh`'s defaults, 3 scenes × 2 presets × 5 rows, 3 measured runs per row.
- Scenes: vertex_form, expr_surface, foundation_seams.
- Presets: master-1080p, master-4k.
- Rows: baseline, null, nodispatch, replay, nodispatch1; stage clocks in the two nodispatch rows.

| host | command | estimate | hold |
|---|---|---|---|
| mini | `tools/gate hold mac --timed --timeout 20 -- 'tools/measure spikes/gpulayer/knockouts/batch.sh'` | about 6 min of runs plus the 90 s settle, so about 8 min, plus any foreign-job wait `--timed` applies (up to 45 min). The untimed 1-run sanity took 66 s and 71 s for the same matrix. | `--timeout 20` |
| L4 | `tools/l4 token`; `tools/l4 hold --for 15m --reason "spike B knock-outs timed"`; `tools/on l4 'tools/measure spikes/gpulayer/knockouts/batch.sh'`; `tools/l4 token`; `tools/l4 release <id>` | about 4–5 min of runs. The untimed 1-run sanity took 69 s and 68 s. | `--for 15m` |

Staged on both hosts:
- `build/release/bin/{palladion,palladiond}` from this branch;
- `spikes/gpulayer/knockouts/out/pkg/` for vertex_form, expr_surface, foundation_seams and
  circle_area.

`tools/on` re-syncs the checkout. A change to a C++ file needs a rebuild first:
`cmake --build --preset release --target palladion palladiond`.

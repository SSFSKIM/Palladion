# Paired Classroom raw throughput (on demand only)

The question is how many whole moving frames each renderer delivers into
CPU memory on the same hardware. This is **not** a codec, disk or cold-start
measurement. The full validation route in [README](README.md) checks actual
movies. Its synchronous legacy pixel fetch is not a throughput baseline.

Use a booked, otherwise idle native host and a release build containing
#633, #626, the loop's context and #637. The optional regions arm also
needs #636 and its graph prerequisite. No daemon. From the project root in
`tools/env` after building the same three executable targets:

```sh
python3 -u cpp/render/source/tests/rate.py build/classroom-rate
# On a build with #636, include the third renderer in the same experiment:
python3 -u cpp/render/source/tests/rate.py build/classroom-rate-regions --regions
# One size, or one step count, alone. Neither option changes what a case measures:
python3 -u cpp/render/source/tests/rate.py build/classroom-rate-1080 --regions --sizes 1080 --steps 1 8
# The loop's own cost as a job gets longer. Linux and lavapipe, no GPU, no booking:
python3 -u cpp/render/source/tests/rate.py build/classroom-long --long
```

The output directory must not exist. The same built Classroom package,
camera move, 30 fps grid and preview 4× AgX to sRGB are used at 1920×1080
and 3840×2160, each at one shutter step (what every built-in preset uses)
and at eight (motion blur, the stress case). There is no fallback to a smaller
resolution, shutter or queue if a configuration runs out of memory.
Each sample launches one arm in a fresh process. Six warm frames, 96–101, or
twice the window if that is more, are disjoint from the 96 measured frames 102–197. The latter span includes
neither stationary hold. No frame-cache hits or repeat shortcuts.

## Clock boundaries

- Before the clock: process launch, opening/verifying the package, device,
  registry, pipelines, output buffers and the rendered warm frames, which load
  their meshes; one that a measured frame is the first to draw loads inside.
  The loop recreates the source for each
  job but reuses the scene workers, device, engine and capacity learning.
  The legacy delegate stays alive between warm-up and measurement. Neither
  renderer gets a prebuilt list of measured render commands or snapshots.
- Inside: dispatch through last ordered delivery and sink drain, including
  evaluation, snapshots or frame descriptions, preparation, scheduling,
  actual rendering, retries and readback. Each raw callback reads 512 words of the frame
  where it lies and copies only the last 16 frames, to check them. Copying them all takes
  one thread 1.7 ms at 1080p and 6.5 ms at 4K on the L4, which caps any renderer near 600
  and 150 frames a second; `--copy` does it, for a consumer that keeps the frames.
- Legacy uses the daemon's default FrameOptions and preset tuning. Report
  slots and Tier 0 pool size (including the caller, resolving automatic
  to hardware concurrency), not a limit on all CPU threads. K7's raw sink
  rotates four buffers and copies the final texture on a separately
  submitted RHI encoder. The loop uses its raw sink: the output shader itself writes the readback
  hold, consumed on the stream thread. An arm's name ends in its settings,
  POOLxWINDOW: pool threads, and frames of the job worked on at once. The
  first run was 3x3, today's three slots. A pool wider than the window has
  little to do when frames are light, so the default is every CPU with a
  window of 4 and 16, and at eight steps also 3x3 and a window of 8. At 4K,
  where a frame is charged 1.4 GB or more, the widest is 7. A third
  number is the ms of estimated GPU work the loop lets a video have on the
  queue, 4 unless given, so that an edit never waits long. The last arm lifts
  that limit to show what it costs. A fourth is how many frames may wait behind
  the running one whatever their estimates, 1 unless given: with 0, a frame
  estimated at over half the limit leaves the GPU idle until the next is
  submitted. The first run had 0. `16x16x4x0 16x16 16x16x10000` compares the
  three. `--settings` replaces all of this. With
  `--regions`, plain is drawn once for its pixels and not timed;
  at 4K and eight steps it is left out.
  Plain uses stored views. The
  regions arm requests recyclable views and the swept fold's active
  tiles; the graph can decline restriction, e.g. on dense motion. Each
  log counts preflight local and single-run folds. With zero local folds
  this arm tests recycling and fold storage, not smaller view rectangles.
- Outside: hashing, result I/O, teardown, FFmpeg and decode. No encoder
  runs in this comparison. A separate validation-on invocation of **each**
  arm at each size provides its own ordered RGBA8 digest. A changed byte,
  missing frame, incomplete run or device error rejects the measurement;
  legacy-vs-loop arithmetic differences are not a same-arm stability test.
  Before timing, the regions reference must also match plain exactly:
  restricting work is not a change of arithmetic.
  Both use the smaller fold, so this says nothing about the fold itself:
  `RegionsGpu` compares that with the general one.

## What the frames were made of

Every loop reference (untimed, validation on) and every profile reports the
fewest and most `units` a frame took, the views each output unit recycled and
why any were declined, the passes that added its views up (`fold_passes`), the verdicts on `needed`, the live attempts at each
submission (peak and mean), and the most charged to the frame budget and to the
product store as submissions were made. Those two are samples: a charge that
came and went between submissions is not in them. The reference also renders one frame by itself first:
`one_frame_bytes` is that frame's charge. These come from the engine's test
hooks, which a rate run does not install, and frames in flight depend on
timing, so read those from the profile. The legacy renderer has no such
counters: its frames in flight are its `slots`.

`device_peak_bytes` is the same measure for every arm: the whole device's
peak during the reference, sampled from outside, over what it held before.
It needs `nvidia-smi`, a single GPU and a machine nothing else uses; without
the first two it is null.

At eight steps the regions arm is refused before any timing unless every
frame recycles all its views, or adds several up in each pass, which has to
hold those at once. Without either it measures the fold alone.

## Which thread

Every run on Linux, timed ones included, reports each thread's CPU time over
the measured stream, read from the kernel before and after it. In
`cpu_by_thread`, in ms per delivered frame:

- `busiest`: the most any one thread spent. The stages overlap in time, so
  it is this and not their sum that caps the rate: under 0.33 ms for 3,000
  frames a second.
- `scheduler`, `pool` (all of it) and `pool_busiest`, `stream`, and
  `gpu_layer_busiest`, which is the completion thread unless something is wrong.
  The driver's own unnamed threads are counted there too.
- `copy_ms_per_frame`: the copy into this program's memory, on the stream's
  thread or, in today's renderer, on the job's. Both renderers pay it and it is
  in the rate, but it is left out of `busiest` and of `stream`: at 25 GB/s for
  1080p at 3,000 frames a second, no loop could stay under the figure with it.

Time a thread waits for a lock is not CPU time and is not here.
`driver_allocations_per_frame` and its companions count the process's calls into
the Vulkan driver for memory, by a definition of the two calls that stands in
front of the loader's. In a warm loop they should be near zero.

## The card's clocks

An idle card slows down, and an arm that leaves gaps lets it idle. Around every timed
sample and profile, of today's renderer too, `nvidia-smi` is read every 100 ms, and
`clocks` gives the P-state, core and memory clock over the measured stream alone: lowest,
median, and the most the card allows, with the power drawn and NVML's reasons for a lower clock. Nothing holds them, since nothing does for a user. If an
arm's are below the most, its fps is not its work's alone: repeat it with the clocks held.

After each case one line an arm says first whether the loop did what it should (`units` a
frame, one frame's charge, the budget they share, allocations), then its speed, then what may have held it back.
`estimated/one frame` is the GPU time the loop expects of a unit, by which it fills the
queue, beside the median frame's measured time.

## Which node

At the end of a case plain runs once more with the graph's own timestamps around each
node, and `nodes` gives the median frame's GPU ms: the views, the composite and the output
encoding apart. At one step the last two are one node, `loop.fused.*`. Beside each, `rules`
(`node_estimates`) is what the graph's rules estimate for it: the sum over its passes of their
declared costs, by which the graph cuts work up. A pass that declares none adds nothing. It runs in
program order, so the sum is not a production frame. A recycled view cannot be timed this way, so
regions is not, nor 4K at eight steps, where plain does not fit.
The clocks of each of these runs are in `node_clocks`: compare two only if they agree. Both arms
fold the steps with the same 32-byte record a pixel, but regions may skip tiles where nothing moves,
so its composite at eight steps can cost less than plain's.
Today's renderer gives its own passes: `step3d` contains the ones listed after it but `composite`.
Its copy out is not among them.

## The long job

A cost that grows with the length of a job cannot show in 96 frames. `--long`
renders 3,000 distinct frames at 64×36 and eight steps, of the same camera move
stretched to fit and the scene's three smallest meshes, and compares the CPU time
of the engine's own threads over the first and the last 500. The driver's
threads and the main thread are left out. It runs twice: `plain` has a product store of
about six frames, as 1080p has on a 24 GB device, and `kept` one that never
fills. It fails if either arm's last 500 cost more than 1.25 times its first. Compare the two ends, not
the milliseconds, across machines.

## Interpretation

Whole-job fps includes fill and drain. First delivery is time to CPU
RGBA8, not time to submit. Steady fps is the slope between delivery
timestamps without the first third of the frames and the last sixth: a wide window delivers its
first frames in a burst. A long video runs at the steady rate; a short one gains from an early first frame. Wall and process CPU
are reported separately: process time sums all threads and can exceed
elapsed time. Pair ratios by block, never the two best runs. The
order of the arms is balanced: over the blocks each takes every place, and follows
every other, equally often. Report spread;
a noisy comparison is not evidence of a few-percent change.

GPU timestamps can perturb the work. Collect a separate, untimed-for-rate
**profile** replay per arm with the same byte check. N2 uses the union of
submission GPU intervals; legacy uses the frame renderer's recording brackets
and the readback-copy brackets. These are device time covered by brackets,
not shader utilization or CPU time subtracted from elapsed time. `gpu_gap_ns` is the
time from one loop frame's last interval to the next one's first, negative
where they overlap. A missing
bracket (including an unmeasured legacy retry) cannot count as zero.
Report uncovered wall time and the profile's own elapsed time. A mostly
covered queue suggests GPU pressure. Gaps can be CPU preparation, host
waits, scheduling, or driver latency: do not call them CPU compute without
corroboration. The diagnostic calls ≥90% coverage mostly GPU-bracketed
and <70% substantial gaps; it withholds that interpretation when the
profile rate differs from the arm's median by more than 5%.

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
Each sample launches one arm in a fresh process. Warm frames 96–101 are
disjoint from the 96 measured frames 102–197. The latter span includes
neither stationary hold. No frame-cache hits or repeat shortcuts.

## Clock boundaries

- Before the clock: process launch, opening/verifying the package, device,
  registry, pipelines, output buffers, the loop program's fixed mesh preload
  and six rendered warm frames. The loop recreates the source for each
  job but reuses the scene workers, device, engine and capacity learning.
  The legacy delegate stays alive between warm-up and measurement. Neither
  renderer gets a prebuilt list of measured render commands or snapshots.
- Inside: dispatch through last ordered delivery and sink drain, including
  evaluation, snapshots or frame descriptions, preparation, scheduling,
  actual rendering, retries and readback. Each raw callback copies tightly
  packed RGBA8 once to a separate slot in an already allocated host buffer
  (~3.19 GB for 96 frames at 4K). That common memory cost is deliberate.
- Legacy uses the daemon's default FrameOptions and preset tuning. Report
  slots and Tier 0 pool size (including the caller, resolving automatic
  to hardware concurrency), not a limit on all CPU threads. K7's raw sink
  rotates four buffers and copies the final texture on a separately
  submitted RHI encoder. The loop uses three pool threads, a window of
  three and its raw sink: the output shader itself writes the readback
  hold, consumed on the stream thread. Plain uses stored views. The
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

## What the frames were made of

Every loop reference (untimed, validation on) and every profile reports the
fewest and most `units` a frame took, the views each output unit recycled and
why any were declined, the verdicts on `needed`, the live attempts at each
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
frame recycles all its views. Without that it measures the fold alone.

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
timestamps after trimming eight frames at each end. Wall and process CPU
are reported separately: process time sums all threads and can exceed
elapsed time. Pair ratios by block, never the two best runs. Alternate
the order, and for three arms balance the six permutations. Report spread;
a noisy comparison is not evidence of a few-percent change.

GPU timestamps can perturb the work. Collect a separate, untimed-for-rate
**profile** replay per arm with the same byte check. N2 uses the union of
submission GPU intervals; legacy uses the frame renderer's recording brackets
and the readback-copy brackets. These are device time covered by brackets,
not shader utilization or CPU time subtracted from elapsed time. A missing
bracket (including an unmeasured legacy retry) cannot count as zero.
Report uncovered wall time and the profile's own elapsed time. A mostly
covered queue suggests GPU pressure. Gaps can be CPU preparation, host
waits, scheduling, or driver latency: do not call them CPU compute without
corroboration. The diagnostic calls ≥90% coverage mostly GPU-bracketed
and <70% substantial gaps; it withholds that interpretation when the
profile rate differs from the arm's median by more than 5%.

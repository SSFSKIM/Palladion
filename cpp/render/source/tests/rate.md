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
```

The output directory must not exist. The same built Classroom package,
camera move, 30 fps grid, preview 4× AgX to sRGB and eight shutter steps
are used at 1920×1080 and 3840×2160. There is no fallback to a smaller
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

# Whole 2D videos into memory (on demand only)

How fast does today's renderer deliver a whole 2D video as raw RGBA8, and what limits
it? This is not the speed of a finished file: Python, start-up and the encoder are
outside it, and C11's `perf/c11/pilot.py` measures those. The new core joins as a
second arm once its overlay node is on `main`.

The shots are C11's, whole: `linearity_native` (maths with long holds), `recap_native`
(mostly text), `projectile_native` (busy) and `illustration`. One shutter step, as in
every shipped preset. No daemon and no frame cache during a render.

```sh
cmake --build --preset release --target pld-source-legacy palladion palladiond pld-ir \
  ${PALLADION_BUILD_LOAD:+-- -l "$PALLADION_BUILD_LOAD"}
# Correctness alone, on a native GPU:
python3 -u cpp/render/source/tests/video.py build/video-check --verify-only
# A booked, otherwise idle native host, at 1080p and 4K:
python3 -u cpp/render/source/tests/video.py build/video
```

Today's renderer refuses lavapipe, which has no 4x integer colour targets, so there is no
check without a GPU. The output directory must not exist. `--frames N` cuts every shot short and marks the
report `"whole": false`; use it to check the program, not to quote a rate.

## Rows

- **`draw`** draws every frame.
- **`reuse`** applies the renderer's own rule: a frame equal to the one before it is not
  drawn, and the earlier picture is copied out again.

Both deliver every frame. `drawn` and `delivered` are always reported apart, because a
video of long holds otherwise measures the rule and not the renderer.

`by_kind` splits the time between deliveries by the frame that ended each interval:
`new`, `held` (equal to the frame before) or `repeat` (equal to an older frame, which
today's renderer draws again). Frames overlap in the pipeline, so this shows where the
stream advanced slowly. It is not what one frame would cost alone. The wait for the
first frame is start-up and is in no kind.

## What makes a sample valid

A validated run of each row comes first. The two rows must give the same bytes for every
frame, and `reuse` must draw exactly as many frames as the package's frame keys have runs.
A timed run keeps only the last 16 frames, since a whole video would take up to 100 GB at
4K. It must match its own row's validated run in those frames, in 512 words sampled from
every frame, and in its draw count. Damage that misses both the samples and the last 16
frames would pass a timed run, but not the validated one.

## Reading the numbers

- Each shot is first warmed up on its own first six frames, in the same process.
- Driver allocations and frees are counted after that, over the whole process, by a
  definition of the two Vulkan calls that stands in front of the loader's (Linux only).
- Medians come with their range over six blocks. The leading shot rotates and the row
  order alternates.
- GPU time, the split between drawing and copying, and time per thread come from a
  separate profile run. `ran` is on a CPU, `queued` is ready but waiting for one, and the
  rest is blocked. A thread that ended during the run is in `unlisted_cpu`.
- `pressure` is [rate.md](rate.md)'s reading, and withholds an answer if profiling changed
  the rate by more than 5%.

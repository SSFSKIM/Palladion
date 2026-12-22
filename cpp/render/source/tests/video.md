# Whole 2D videos into memory (on demand only)

How fast does today's renderer deliver a whole 2D video as raw RGBA8, and what limits
it? This is not the speed of a finished file: Python, start-up and the encoder are
outside it, and `movie.py` below measures those. The new core joins as a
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
tools/measure --quiet-gpu python3 -u cpp/render/source/tests/video.py build/video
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
- In a profile only the first 32 copies of each still stretch are timed, and the rest are
  counted at the timed copies' mean; `copies_timed` says how many were. The device keeps
  timestamps for 256 submissions, so timing every copy of a long stretch would push out
  those of the frames drawn behind it.
- `pressure` is [rate.md](rate.md)'s reading, and withholds an answer if profiling changed
  the rate by more than 5%.

# The finished file

`movie.py` times the same four videos from starting Python to a closed HEVC file, through
the daemon and the hardware encoder. **This is the speed of a video.** Linux only, and it
needs `nvidia-smi`. C11's own code stages, checks and splits each file.

```sh
tools/measure --quiet-gpu python3 -u cpp/render/source/tests/movie.py build/movie
```

- Every file starts cold: a new daemon, an empty cache directory and the frame cache off.
  Pipelines, fonts and start-up are inside the clock. The system's and the driver's own
  caches are not cleared.
- `master-1080p` and `master-4k` are what ships. `preview` at 1080p is there because the
  raw rows draw that preset. Compare raw with `preview`, not with `master`.
- `encode_job_fps` counts only the daemon's encode job and overstates the video's speed.
- A validated file comes first and fixes the decoded pixels, frame keys and draw count.
  Every later file must match it. Files are decoded outside the clock and then deleted.
- CPU time is read from the private daemon once each file is closed, in every run. It
  includes start-up and the build. `stages` splits the wall time.
- One extra run of each row samples `nvidia-smi` ten times a second. Its GPU and encoder
  percentages say how often an engine was busy, not how fully. Each reading looks back up
  to a second, so a short video's figure is rough, and `null` means too short to read.
  Check `profile_to_timed` first: far from 1 means the sampling changed the run.

What limits a file: a busy encoder with a raw rate well above it is the encoder. A busy
GPU is the GPU. Neither busy, with one daemon thread on a CPU for most of the wall time,
is that thread.

## Where the CPU time goes

```sh
python3 -u cpp/render/source/tests/movie.py build/movie-stacks --stacks
```

Untimed. It makes each video once at `master-1080p`, as above, while `stacks.c` looks at
every thread of the daemon and the scene process 250 times a second, waiting or not.
`stacks.py` sorts what it saw into stages. Only the release build's own function names are
used, so the binary is the one that is timed. Linux only.

The encode job runs a video's frames on one thread, one stage after another, and other
threads help inside some stages. For each stage, per drawn frame:

- **wall**: how long the job's thread was in it. These add up to the loop's time.
- **CPU**: how long all threads together were seen running in it.
- **waits**: the part of `wall` in which the job's thread was seen blocked.
- **CPUs**: CPU over wall. Near 1 means that nothing helped the job's thread.

Every figure counts samples, so only averages over many frames mean anything. The threads'
own CPU clocks check the total, and the report prints the ratio: far from 1 means that the
samples missed or invented work. The period is random between 2 and 6 ms: with a fixed one,
a test program's short bursts fell into step with the samples and 95% of its work was missed;
with a random one its 6.4 s were seen as 6.0 to 6.7. "wait for a drawn frame" is the wait for the GPU
to finish a frame. Work a driver does in threads of its own is under `not named`, and
`unnamed` in `stacks.json` lists it. `client_startup_ms` times Python's imports, once more
with numpy's thread pool off.

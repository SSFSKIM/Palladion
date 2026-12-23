# Whole 2D videos into memory (on demand only)

How fast do today's renderer and the new core deliver a whole 2D video as raw RGBA8, and
what limits them? This is not the speed of a finished file: Python, start-up and the encoder are
outside it, and `movie.py` below measures those.

The shots are C11's, whole: `linearity_native` (maths with long holds), `recap_native`
(mostly text), `projectile_native` (busy) and `illustration`. One shutter step, as in
every shipped preset. No daemon and no frame cache during a render.

```sh
cmake --build --preset release --target pld-source-legacy pld-source-2d pld-n5-exact palladion palladiond pld-ir \
  ${PALLADION_BUILD_LOAD:+-- -l "$PALLADION_BUILD_LOAD"}
# Correctness alone, on a native GPU:
python3 -u cpp/render/source/tests/video.py build/video-check --verify-only
# A booked, otherwise idle native host, at 1080p and 4K:
tools/measure --quiet-gpu python3 -u cpp/render/source/tests/video.py build/video
```

Today's renderer refuses lavapipe, which has no 4x integer colour targets, so without a
GPU only the new core can be checked: `--cpu`, with a small `--size`, runs its rows alone.
Its rates mean nothing, but its own threads' CPU time (not `gpu layer`, where lavapipe
draws) says what the loop costs on that machine. The output directory must not exist. `--frames N` cuts every shot short and marks the
report `"whole": false`; use it to check the program, not to quote a rate.

## Rows

- **`draw`** draws every frame.
- **`reuse`** applies the renderer's own rule: a frame equal to the one before it is not
  drawn, and the earlier picture is copied out again.
- **`core-POOLxWINDOW`** is the new core: its scene, loop and 2D nodes, with that many pool
  threads and frames in flight (`--settings`, as in [rate.md](rate.md)). Here it is asked
  for every frame. A held frame's overlay is still in the product store, so it is
  composited and written out again but not prepared or drawn. `drawn` is therefore every
  frame, and `overlay_builds` in the validated run says how many were prepared. The warm-up
  leaves nothing behind: its products carry other keys.
- **`runs-POOLxWINDOW`** is the new core as the daemon runs it: a frame with the key of the
  one before it is not drawn, composited or written out, and the earlier picture is delivered
  again (`--runs`). Compare it with `reuse`: both draw the same number of frames. The program
  makes the keys before any clock starts, as the daemon has them from its chunk plan. Results from
  before 2026-12-23 joined only what the scene can prove: linearity then drew 1,446 frames, not 1,266.
- **`coverage-POOLxWINDOW`** and **`coverage-runs-POOLxWINDOW`** are `core` and `runs` with
  N5's 2D function in place of today's: the overlay node's group `coverage2d`, whose frames say
  who draws the coverage (`LightSteps` in `cpp/render/coverage2d`'s `frame_data.h`): the GPU
  here, as `front` does. Results from before 2026-12-23 had the frames of fewer than 12,000
  path points drawn on the CPU. `--functions tier0 coverage2d` runs both
  functions with the same settings; without the option only today's runs.
- **`front-POOLxWINDOW`** and **`front-runs-POOLxWINDOW`** (`--functions coverage2d.front`) are
  N5's with the coverage drawn on the GPU wherever it can be.
- **`records-POOLxWINDOW`** and **`records-runs-POOLxWINDOW`** (`--functions coverage2d.records`)
  are N5's with the coverage always drawn on the CPU. The three give the same pixels.

All deliver every frame's bytes into memory the CPU reads. A timed run reads 512 words of
each there and copies only the last 16, because copying them all takes one thread 1.6 ms a
frame at 1080p on the L4, which no renderer could pass at 600 frames a second. `--copy` does
copy them all, as a consumer that keeps the frames must. `drawn` and
`delivered` are always reported apart, because a video of long holds otherwise measures the
rule and not the renderer.

`by_kind` splits the time between deliveries by the frame that ended each interval:
`new`, `held` (equal to the frame before) or `repeat` (equal to an older frame, which
today's renderer draws again). Frames overlap in the pipeline, so this shows where the
stream advanced slowly. It is not what one frame would cost alone. The wait for the
first frame is start-up and is in no kind.

## What makes a sample valid

A validated run of each row comes first. `draw` and `reuse` must give the same bytes for every
frame, and `reuse` must draw exactly as many frames as the package's frame keys have runs.
A timed run keeps only the last 16 frames, since a whole video would take up to 100 GB at
4K. It must match its own row's validated run in those frames, in 512 words sampled from
every frame, and in its draw count. Damage that misses both the samples and the last 16
frames would pass a timed run, but not the validated one.

The new core's validated run is compared with `draw` pixel by pixel while both render: today's
program writes its frames into a pipe. `difference` has the frames and pixels that differ,
the largest channel difference, and how many pixels differ by at least 2, 5, 15 and 17. It is a
report and fails nothing: the new 2D nodes need not match today's bytes. The rows of one
2D function must match each other's bytes, whatever their settings.

`coverage` is compared in the same way with `core`, which differs from it in the overlay
alone, or with `draw` if `core` is not run. There the largest difference may be 14 codes,
the worst registered for N5's function
([section 13](../../../../docs/doperpowers/specs/2026-12-11-below-package-design.md)), which
was registered on three workloads' frames.

A pixel over the bound doesn't say which of the two is wrong. `named` lists them (at most 64,
with N5's colour and then the other's), and `exact` has the same pixels finely sampled: the
frame drawn on the CPU by N5's reference executor at four times the size, averaged
(`pld-n5-exact`). N5 must be within 14 codes of that, and there may not be more than 64. The
reference uses N5's outlines, so an error in an outline shows in both: explain a new named
pixel from its geometry. A run compares every video of a size before it fails, and times none
of that size then.

## Reading the numbers

- Each shot is first warmed up on its own first six frames, in the same process.
- Driver allocations and frees are counted after that, over the whole process, by a
  definition of the two Vulkan calls that stands in front of the loader's (Linux only).
- Medians come with their range over six blocks. The leading shot rotates and the row
  order is balanced.
- `cpu_by_thread` is in every run, timed ones included: the busiest thread's CPU time per
  delivered frame, with the copy into the program's memory taken out and given beside it
  ([rate.md](rate.md#which-thread)). Under 0.33 ms is what 3,000 frames a second needs.
- GPU time, the split between drawing and copying, and `threads` by name come from a
  separate profile run. `ran` is on a CPU, `queued` is ready but waiting for one, and the
  rest is blocked. A thread that ended during the run is in `unlisted_cpu`.
- In a profile only the first 32 copies of each still stretch are timed, and the rest are
  counted at the timed copies' mean; `copies_timed` says how many were. The device keeps
  timestamps for 256 submissions, so timing every copy of a long stretch would push out
  those of the frames drawn behind it.
- `loop_cpu_by_kind`, from the profile, is what a new, a held and a repeated frame cost the
  scheduler, the pool and the stream's thread (without the copy): their clocks, read at every delivery and
  split like `by_kind`. The frames in flight blur each change of kind by a window, so read it
  from a small window or a video of long holds. `loop_cpu_by_quarter` is the same over each
  quarter of the video, where a cost that grows with the job's length shows.
- `nodes` (left out by `--no-passes`) is one more run of `draw` and of the new core's first row, with each renderer's own
  timestamps around its passes or nodes: GPU ms for a new, a held and a repeated frame (medians) and over every delivered
  frame (mean). `rules, new` is what the graph's rules estimate for the node in a new frame
  ([rate.md](rate.md#which-node)). It runs in program order, so its nodes add up to more than a production frame.
  A node that publishes its product, the overlay here, is `published product`.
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
GPU is the GPU. Neither busy, with one daemon thread on a CPU for most of the wall time
(`busiest_ran_ns`, not `ran_ns`, which adds up every thread of that name), is that thread.

## The new core's file

The new core is not in the daemon yet, so `movie.py` cannot run it. `encoded.py` compares the
two renderers' own programs instead: a warm process, `preview` frames, and each renderer's own
NVENC sink at the same settings. Linux only.

```sh
cmake --build --preset release --target pld-source-legacy pld-source-2d palladion palladiond pld-ir \
  ${PALLADION_BUILD_LOAD:+-- -l "$PALLADION_BUILD_LOAD"}
python3 -u cpp/render/source/tests/encoded.py build/encoded-check --verify-only --size 1920x1080 --frames 120
tools/measure --quiet-gpu python3 -u cpp/render/source/tests/encoded.py build/encoded
```

- `reuse` is today's renderer as it ships: a held frame is not drawn, but it is encoded again.
  `--draw` adds a row that draws every frame.
- `core-POOLxWINDOW` is the new core. It draws and encodes a held frame once, and its later frames are
  repeat pictures that the writer makes (`media/hevc_repeats.h`), so its file is smaller than today's and not
  equal to it. `--frames-too` adds `...-each`, which draws and encodes every frame and should equal
  today's file byte for byte wherever the two renderers' pixels agree.
- `--functions tier0 coverage2d` draws the overlay with today's node (rows `core-...`), N5's
  (`coverage-...`) or both. It is today's alone by default. `coverage2d.front` and `coverage2d.records`
  add N5's with one member taking every frame it can (`front-...`, `records-...`).
- `--cold` adds `...-cold`: the renderer is warm and CUDA is open, as in a daemon, but the video opens an
  encoder of its own inside the clock, while its first frames are made. `opening_*` says where that time
  went, and `opening_wait_ms` is how long the first finished frame waited for it.
- `--two` adds `...-two`: two sessions, each on a segment with half of the pictures to draw, into one file.
  Each is one encoder engine at 1080p. At 4K one session already uses both of the L4's engines.
  `--cold-two` opens both inside the clock, as `--cold` does.
- `--strips` adds `...-strips`: at 4K the sink encodes only the strips of a picture whose rows changed, by the
  source's lists of rows, in the parts of the film where that costs less than whole pictures
  (`docs/doperpowers/plans/2026-12-22-c12-n4-strips.md`). `in_strips` of the `coded` pictures were made of
  `strips` strips, and `equal` ones were not encoded, since no row of them had changed. `--cold-strips` opens those
  sessions inside the clock too.
- `fps` runs from the first frame asked for to the closed file, and for `...-cold` from opening the
  encoder. `fps_to_file` adds the opening where it came first: compare today's with the cold row's for one
  video, and `fps` for a run of videos, over which the new core keeps its session open.
  `fps_with_session` also adds closing the encoder after the file was finished. Up to and
  including `encoded-f10e48556`, runs counted today's closing inside its `fps`, a few percent too low.
- A validated file of each row comes first. It must hold every picture and carry the same stream
  properties as today's, and no decoded picture may be further than 35 dB from today's. Every
  timed file must equal its row's validated file byte for byte, and is then deleted.
- `submit_ms_per_frame` and `submit_cpu_ms_per_frame` are the new core's stream thread handing
  pictures to the encoder. `most_queued` near 16 says the encoder set the pace.
